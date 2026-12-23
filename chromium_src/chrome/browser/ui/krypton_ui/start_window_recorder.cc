// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/start_window_recorder.h"

#include <windows.h>

#include <dwmapi.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>

#include "base/functional/bind.h"
#include "base/location.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/no_destructor.h"
#include "base/scoped_observation.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/win/windows_version.h"
#include "cc/paint/skia_paint_canvas.h"
#include "chrome/app/krypton_launch/start_window_client.h"
#include "chrome/app/krypton_launch/start_window_record.h"
#include "chrome/browser/lifetime/browser_shutdown.h"
#include "chrome/browser/prefs/session_startup_pref.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/search/search.h"
#include "chrome/browser/ui/krypton_ui/browser_adapter.h"
#include "chrome/browser/ui/krypton_ui/layout_prefs.h"
#include "chrome/browser/ui/krypton_ui/native_backdrop.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/common/webui_url_constants.h"
#include "components/helium_services/pref_names.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/web_contents.h"
#include "krypton_ui/abi.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"
#include "ui/views/win/hwnd_util.h"

namespace krypton_ui {
namespace {

using krypton_launch::Bounds;
using krypton_launch::StartWindowRecord;

// Startup keeps changing the window for a moment after it shows.
constexpr base::TimeDelta kFirstSave = base::Seconds(3);
constexpr base::TimeDelta kSettled = base::Seconds(1);

constexpr float kWindowRadiusDips = 8;  // Windows 11's rounded corners.

// Registry work in order, off the UI thread. Shutdown waits for the last save.
base::SequencedTaskRunner& Storage() {
  static const base::NoDestructor<scoped_refptr<base::SequencedTaskRunner>>
      runner(base::ThreadPool::CreateSequencedTaskRunner(
          {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
           base::TaskShutdownBehavior::BLOCK_SHUTDOWN}));
  return **runner;
}

// What the registry holds, as far as this process knows.
std::optional<StartWindowRecord>& LastSaved() {
  static std::optional<StartWindowRecord> record;
  return record;
}

void Save(const StartWindowRecord& record) {
  if (LastSaved() == record) {
    return;
  }
  LastSaved() = record;
  Storage().PostTask(FROM_HERE,
                     base::BindOnce(&krypton_launch::WriteRecord, record));
}

Bounds ToBounds(const RECT& rect) {
  return {static_cast<int32_t>(rect.left), static_cast<int32_t>(rect.top),
          static_cast<int32_t>(rect.right), static_cast<int32_t>(rect.bottom)};
}

// Snapped windows have square corners.
bool IsArranged(HWND window) {
  using IsWindowArrangedFn = BOOL(WINAPI*)(HWND);
  static const auto is_arranged = reinterpret_cast<IsWindowArrangedFn>(
      ::GetProcAddress(::GetModuleHandleW(L"user32.dll"), "IsWindowArranged"));
  return is_arranged && is_arranged(window);
}

uint32_t Argb(SkColor color) {
  return SkColorSetA(color, SK_AlphaOPAQUE);
}

// The frame's colours at its corners, from the background BrowserView already
// paints. Native materials show the desktop through the frame, so only their
// base colour is known.
std::array<uint32_t, 4> FrameColors(BrowserView& view) {
  // Set by BrowserAdapter, which `view` has here.
  const auto* backdrop =
      static_cast<const NativeBackdrop*>(view.GetBackground());
  std::array<uint32_t, 4> colors;
  if (!backdrop || backdrop->native_material_active() ||
      backdrop->transparent()) {
    const SkColor base = backdrop ? backdrop->base() : SK_ColorBLACK;
    const bool dark = color_utils::IsDark(SkColorSetA(base, SK_AlphaOPAQUE));
    colors.fill(Argb(color_utils::GetResultingPaintColor(
        base, dark ? SkColorSetRGB(0x20, 0x20, 0x20)
                   : SkColorSetRGB(0xF3, 0xF3, 0xF3))));
    return colors;
  }
  constexpr int kSamples = 32;
  constexpr int kLast = kSamples - 1;
  SkBitmap bitmap;
  bitmap.allocN32Pixels(kSamples, kSamples);
  bitmap.eraseColor(SK_ColorBLACK);
  cc::SkiaPaintCanvas paint_canvas(bitmap);
  gfx::Canvas canvas(&paint_canvas, 1.0f);
  canvas.sk_canvas()->scale(static_cast<float>(kSamples) / view.width(),
                            static_cast<float>(kSamples) / view.height());
  backdrop->Paint(&canvas, &view);
  colors = {Argb(bitmap.getColor(0, 0)), Argb(bitmap.getColor(kLast, 0)),
            Argb(bitmap.getColor(0, kLast)),
            Argb(bitmap.getColor(kLast, kLast))};
  return colors;
}

// The active page's own background, when the next launch will show that page.
uint32_t PageColor(BrowserView& view) {
  auto* contents = view.GetActiveWebContents();
  if (!contents || SessionStartupPref::GetStartupPref(view.GetProfile()).type !=
                       SessionStartupPref::LAST) {
    return 0;
  }
  const GURL& url = contents->GetLastCommittedURL();
  if (url.is_empty() || search::IsNTPURL(url) ||
      url == GURL(chrome::kChromeUINewTabURL)) {
    return 0;  // New tab pages show the frame's theme.
  }
  const auto color = contents->GetBackgroundColor();
  return color && SkColorGetA(*color) == SK_AlphaOPAQUE ? *color : 0;
}

class WindowRecorder final : public views::WidgetObserver {
 public:
  explicit WindowRecorder(BrowserView& view) : view_(&view) {
    widget_observation_.Observe(view.GetWidget());
    active_ = this;
  }
  ~WindowRecorder() override {
    if (active_ == this) {
      active_ = nullptr;
    }
  }
  WindowRecorder(const WindowRecorder&) = delete;
  WindowRecorder& operator=(const WindowRecorder&) = delete;

 private:
  // Waits for changes to stop, and for the first few seconds to pass.
  void SaveSoon() {
    const base::TimeDelta startup =
        shown_ + kFirstSave - base::TimeTicks::Now();
    timer_.Start(FROM_HERE, std::max(kSettled, startup), this,
                 &WindowRecorder::SaveNow);
  }

  void SaveNow() {
    timer_.Stop();
    // A widget reports itself hidden once more while it is destroyed, after
    // `view_` has let go of it.
    if (!view_->browser_widget()) {
      return;
    }
    // The next launch restores the window that was used last.
    if (active_ != this || !krypton_launch::MayRecordWindows()) {
      return;
    }
    // Quitting closes that window first and then activates the others in turn.
    static bool saved_while_quitting = false;
    const bool quitting = browser_shutdown::IsTryingToQuit();
    if (quitting && saved_while_quitting) {
      return;
    }
    if (const auto record = Capture()) {
      Save(*record);
      saved_while_quitting = quitting;
    }
  }

  // The window as it is now, or nothing when it isn't in a state worth showing
  // at the next launch.
  [[nodiscard]] std::optional<StartWindowRecord> Capture() {
    auto* adapter = view_->krypton_ui();
    auto* widget = view_->GetWidget();
    if (!adapter || !adapter->ready() || !adapter->browser_initialized() ||
        !adapter->presented() || !widget || view_->IsMinimized() ||
        view_->IsFullscreen() || view_->size().IsEmpty()) {
      return std::nullopt;
    }
    const auto& prefs = *view_->GetProfile()->GetPrefs();
    if (!prefs.GetBoolean(prefs::kHeliumDidOnboarding)) {
      return std::nullopt;  // Still showing the welcome page.
    }
    const HWND window = views::HWNDForWidget(widget);
    StartWindowRecord record;
    if (!window || !VisibleBounds(window, record.frame)) {
      return std::nullopt;
    }
    MONITORINFO monitor{.cbSize = sizeof(monitor)};
    if (!::GetMonitorInfoW(
            ::MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor)) {
      return std::nullopt;
    }
    record.monitor = ToBounds(monitor.rcMonitor);
    record.work_area = ToBounds(monitor.rcWork);
    record.dpi = ::GetDpiForWindow(window);
    record.maximized = ::IsZoomed(window);
    record.reduce_motion =
        prefs.GetInteger(kReduceMotionPref) == KR_REDUCE_MOTION_ALWAYS;
    record.profile = krypton_launch::HashProfileDirectory(
        view_->GetProfile()->GetPath().BaseName().value());

    // The module reports the page area in client DIPs.
    const auto& geometry = adapter->session().geometry();
    const float scale =
        static_cast<float>(record.dpi) / USER_DEFAULT_SCREEN_DPI;
    const auto pixels = [scale](float dips) {
      return static_cast<int32_t>(std::lround(dips * scale));
    };
    POINT client{};
    ::ClientToScreen(window, &client);
    const KrRect page = geometry.content();
    const int32_t left = client.x - record.frame.left + pixels(page.x);
    const int32_t top = client.y - record.frame.top + pixels(page.y);
    // A frame's invisible border can reach a pixel past its visible bounds.
    record.card = {std::max(left, 0), std::max(top, 0),
                   std::min(left + pixels(page.width), record.frame.width()),
                   std::min(top + pixels(page.height), record.frame.height())};
    record.card_top_radius = pixels(geometry.corner_radius());
    record.card_bottom_radius = pixels(geometry.bottom_radius());
    const bool rounded = base::win::GetVersion() >= base::win::Version::WIN11 &&
                         !record.maximized && !IsArranged(window);
    record.window_radius = rounded ? pixels(kWindowRadiusDips) : 0;
    record.frame_colors = FrameColors(*view_);
    record.page_color = PageColor(*view_);
    return record;
  }

  // What the user sees of the window, without its invisible resize borders.
  // Closing hides the window before anything else, and then only its full
  // bounds are known, so the borders come from the last time it was visible.
  [[nodiscard]] bool VisibleBounds(HWND window, Bounds& bounds) {
    RECT full{};
    if (!::GetWindowRect(window, &full)) {
      return false;
    }
    const bool maximized = ::IsZoomed(window);
    const UINT dpi = ::GetDpiForWindow(window);
    if (::IsWindowVisible(window)) {
      RECT visible{};
      if (FAILED(::DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS,
                                         &visible, sizeof(visible)))) {
        return false;
      }
      borders_ = Borders{visible.left - full.left,
                         visible.top - full.top,
                         full.right - visible.right,
                         full.bottom - visible.bottom,
                         maximized,
                         dpi};
    } else if (!borders_ || borders_->maximized != maximized ||
               borders_->dpi != dpi) {
      return false;
    }
    bounds = {static_cast<int32_t>(full.left + borders_->left),
              static_cast<int32_t>(full.top + borders_->top),
              static_cast<int32_t>(full.right - borders_->right),
              static_cast<int32_t>(full.bottom - borders_->bottom)};
    return true;
  }

  // views::WidgetObserver:
  void OnWidgetVisibilityChanged(views::Widget*, bool visible) override {
    if (visible) {
      if (shown_.is_null()) {
        shown_ = base::TimeTicks::Now();
      }
      SaveSoon();
      return;
    }
    // The browser hides a closing window while its tabs still exist.
    SaveNow();
  }
  void OnWidgetActivationChanged(views::Widget*, bool active) override {
    if (active) {
      active_ = this;
      if (!timer_.IsRunning()) {
        SaveSoon();
      }
    }
  }
  void OnWidgetBoundsChanged(views::Widget*, const gfx::Rect&) override {
    SaveSoon();
  }
  void OnWidgetDestroying(views::Widget*) override { delete this; }

  struct Borders {
    LONG left;
    LONG top;
    LONG right;
    LONG bottom;
    bool maximized;
    UINT dpi;
  };

  // The most recently active window that this file watches.
  static WindowRecorder* active_;

  const raw_ptr<BrowserView> view_;  // Outlives its widget.
  base::TimeTicks shown_;
  std::optional<Borders> borders_;
  base::OneShotTimer timer_;
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      widget_observation_{this};
};

WindowRecorder* WindowRecorder::active_ = nullptr;

}  // namespace

void RecordStartWindow(BrowserView& view) {
  const auto* profile = view.GetProfile();
  if (view.GetWidget() && profile->IsRegularProfile() &&
      !profile->IsOffTheRecord() && krypton_launch::IsOrdinaryLaunch()) {
    new WindowRecorder(view);  // Deletes itself with the widget.
  }
}

void ForgetStartWindowPage() {
  if (!krypton_launch::IsOrdinaryLaunch()) {
    return;
  }
  if (auto& record = LastSaved()) {
    record->page_color = 0;
  }
  Storage().PostTask(FROM_HERE, base::BindOnce([] {
                       auto record = krypton_launch::ReadRecord();
                       if (record && record->page_color) {
                         record->page_color = 0;
                         krypton_launch::WriteRecord(*record);
                       }
                     }));
}

}  // namespace krypton_ui
