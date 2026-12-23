// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/start_window_handoff.h"

#include <windows.h>

#include <dwmapi.h>

#include <array>
#include <cstdint>
#include <memory>
#include <string_view>
#include <utility>

#include "base/functional/bind.h"
#include "base/location.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/scoped_observation.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "chrome/app/krypton_launch/launch_markers.h"
#include "chrome/app/krypton_launch/start_window_client.h"
#include "chrome/browser/search/search.h"
#include "chrome/browser/ui/krypton_ui/browser_adapter.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/contents_container_view.h"
#include "chrome/browser/ui/views/frame/contents_web_view.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "chrome/common/webui_url_constants.h"
#include "components/viz/common/frame_timing_details.h"
#include "content/public/browser/render_widget_host_view.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "third_party/skia/include/core/SkRegion.h"
#include "ui/compositor/compositor.h"
#include "ui/compositor/layer.h"
#include "ui/compositor/layer_solid_color.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"
#include "ui/views/win/hwnd_util.h"

namespace krypton_ui {
namespace {

// The window's state is polled only while it replaces the start window.
constexpr base::TimeDelta kWatchControls = base::Milliseconds(16);
// Afterwards this only keeps the page's placeholder colour in place.
constexpr base::TimeDelta kWatchPage = base::Milliseconds(100);
// The interface's windows need a moment between showing and drawing.
constexpr base::TimeDelta kSettle = base::Milliseconds(32);
constexpr base::TimeDelta kPageSettle = base::Milliseconds(32);
// The controls count as ready after this even if they can't be recognized, so
// a mistake costs a late fade and never a covered window.
constexpr base::TimeDelta kAssumeControls = base::Seconds(3);
constexpr base::TimeDelta kLimit = base::Seconds(10);

// Interface areas at least this thick, in DIPs, must be covered by its
// windows. Thinner ones are the frame's own margins, which Chromium paints.
constexpr float kMinimumControls = 28;
constexpr double kCoveredShare = 0.6;

int64_t Area(const SkRegion& region) {
  int64_t area = 0;
  for (SkRegion::Iterator part(region); !part.done(); part.next()) {
    area += int64_t{part.rect().width()} * part.rect().height();
  }
  return area;
}

// Adds each visible window the interface has placed in the frame. Chromium's
// own child windows cover the page and the frame, so they say nothing.
BOOL CALLBACK AddInterfaceWindow(HWND window, LPARAM param) {
  std::array<wchar_t, 64> buffer{};
  const int length =
      ::GetClassNameW(window, buffer.data(), static_cast<int>(buffer.size()));
  const std::wstring_view name(buffer.data(), static_cast<size_t>(length));
  RECT rect{};
  if (::IsWindowVisible(window) && !name.starts_with(L"Chrome_") &&
      name != L"Intermediate D3D Window" && ::GetWindowRect(window, &rect) &&
      !::IsRectEmpty(&rect)) {
    reinterpret_cast<SkRegion*>(param)->op(
        SkIRect::MakeLTRB(rect.left, rect.top, rect.right, rect.bottom),
        SkRegion::kUnion_Op);
  }
  return TRUE;
}

// Whether the interface is on screen everywhere it surrounds the page. Compact
// and frameless layouts leave only margins, and then there is nothing to wait
// for beyond the window's first frame.
bool ControlsVisible(HWND window, const KrRect& page) {
  RECT client{};
  if (!::GetClientRect(window, &client)) {
    return false;
  }
  ::MapWindowPoints(window, nullptr, reinterpret_cast<POINT*>(&client), 2);
  const float scale =
      static_cast<float>(::GetDpiForWindow(window)) / USER_DEFAULT_SCREEN_DPI;
  const auto pixels = [scale](float dips) {
    return static_cast<int>(dips * scale + 0.5f);
  };
  const int left = client.left + pixels(page.x);
  const int top = client.top + pixels(page.y);
  const int right = left + pixels(page.width);
  const int bottom = top + pixels(page.height);
  const int minimum = pixels(kMinimumControls);

  SkRegion expected;
  const auto expect = [&expected](int l, int t, int r, int b) {
    expected.op(SkIRect::MakeLTRB(l, t, r, b), SkRegion::kUnion_Op);
  };
  if (left - client.left >= minimum) {
    expect(client.left, client.top, left, client.bottom);
  }
  if (client.right - right >= minimum) {
    expect(right, client.top, client.right, client.bottom);
  }
  if (top - client.top >= minimum) {
    expect(client.left, client.top, client.right, top);
  }
  if (client.bottom - bottom >= minimum) {
    expect(client.left, bottom, client.right, client.bottom);
  }
  if (expected.isEmpty()) {
    return true;
  }
  SkRegion covered;
  ::EnumChildWindows(window, &AddInterfaceWindow,
                     reinterpret_cast<LPARAM>(&covered));
  covered.op(expected, SkRegion::kIntersect_Op);
  return static_cast<double>(Area(covered)) >=
         kCoveredShare * static_cast<double>(Area(expected));
}

// New tab pages show the window's theme instead of a page colour, exactly as
// BrowserAdapter::UpdatePageBackgrounds decides.
bool ShowsTheme(content::WebContents& contents) {
  const GURL& committed = contents.GetLastCommittedURL();
  const GURL& url = committed.is_empty() ? contents.GetVisibleURL() : committed;
  return search::IsNTPURL(url) || url == GURL(chrome::kChromeUINewTabURL);
}

class StartWindowHandoff final : public views::WidgetObserver,
                                 public content::WebContentsObserver {
 public:
  StartWindowHandoff(BrowserView& view, HWND window)
      : view_(&view),
        window_(window),
        page_color_(krypton_launch::StartWindowPageColor()) {
    widget_observation_.Observe(view.GetWidget());
    if (krypton_launch::HasStartWindow()) {
      // The drawing has already opened. Windows' own opening animation would
      // shrink and fade the real window underneath it.
      SetTransitionsDisabled(true);
      krypton_launch::AdoptStartWindow(window_);
    }
    if (view.GetWidget()->IsVisible()) {
      OnShown();
    }
  }
  ~StartWindowHandoff() override = default;
  StartWindowHandoff(const StartWindowHandoff&) = delete;
  StartWindowHandoff& operator=(const StartWindowHandoff&) = delete;

 private:
  void OnShown() {
    if (!shown_.is_null()) {
      return;
    }
    shown_ = base::TimeTicks::Now();
    krypton_launch::MarkLaunch(krypton_launch::kMarkWindowShown);
    if (auto* compositor = view_->GetWidget()->GetCompositor()) {
      compositor->RequestSuccessfulPresentationTimeForNextFrame(base::BindOnce(
          [](base::WeakPtr<StartWindowHandoff> self,
             const viz::FrameTimingDetails&) {
            if (self && self->view_) {
              self->presented_ = true;
              krypton_launch::MarkLaunch(krypton_launch::kMarkWindowPresented);
              self->Watch();
            }
          },
          weak_factory_.GetWeakPtr()));
    }
    watch_.Start(FROM_HERE, kWatchControls, this, &StartWindowHandoff::Watch);
    WatchPage();
  }

  void Watch() {
    auto* adapter = view_->krypton_ui();
    if (!adapter || !adapter->ready()) {
      Finish(/*cancel=*/true);
      return;
    }
    const base::TimeDelta elapsed = base::TimeTicks::Now() - shown_;
    WatchPage();
    if (!controls_ready_) {
      // The interface can open with the window, long before Chromium's first
      // frame, so its windows settle on their own clock.
      if (!ControlsVisible(window_, adapter->session().geometry().content())) {
        controls_shown_ = {};
      } else if (controls_shown_.is_null()) {
        controls_shown_ = base::TimeTicks::Now();
      }
      const bool settled =
          !controls_shown_.is_null() &&
          base::TimeTicks::Now() - controls_shown_ >= kSettle;
      if ((presented_ && settled) || elapsed >= kAssumeControls) {
        controls_ready_ = true;
        krypton_launch::MarkLaunch(krypton_launch::kMarkControlsReady);
        krypton_launch::StartWindowControlsReady();
        SetTransitionsDisabled(false);
        watch_.Start(FROM_HERE, kWatchPage, this, &StartWindowHandoff::Watch);
      }
    }
    if ((controls_ready_ && page_ready_) || elapsed >= kLimit) {
      Finish(/*cancel=*/false);
    }
  }

  // Follows the page the window opened with until it has painted.
  void WatchPage() {
    auto* adapter = view_->krypton_ui();
    if (page_ready_ || !adapter || !adapter->presented()) {
      return;  // Another profile's page has its own window over this one.
    }
    auto* contents = view_->GetActiveWebContents();
    if (!contents) {
      return;
    }
    if (web_contents() && web_contents() != contents) {
      PageReady();  // The user has moved on to another tab.
      return;
    }
    if (!web_contents()) {
      Observe(contents);
      if (contents->CompletedFirstVisuallyNonEmptyPaint()) {
        DidFirstVisuallyNonEmptyPaint();
      }
    }
    HoldPageColor();
  }

  // Keeps the empty page area in the colour the drawing shows, so the drawing
  // can leave before a slow page arrives without a flash. Chromium resets the
  // colour when the theme or the renderer changes, so this repeats.
  void HoldPageColor() {
    if (!page_color_ || page_ready_ || ShowsTheme(*web_contents())) {
      return;
    }
    auto* pages = view_->multi_contents_view();
    auto* page = pages ? pages->GetActiveContentsView() : nullptr;
    if (!page || page->web_contents() != web_contents() || !page->layer()) {
      return;
    }
    if (auto* layer = page->layer()->AsSolidColor()) {
      layer->SetColor(SkColor4f::FromColor(page_color_));
    }
    if (auto* host = web_contents()->GetRenderWidgetHostView()) {
      host->SetBackgroundColor(page_color_);
    }
    holding_ = true;
  }

  // Returns every page area to the colour Chromium gives it.
  void ReleasePageColor() {
    if (!std::exchange(holding_, false) || !view_->GetWidget()) {
      return;
    }
    auto* pages = view_->multi_contents_view();
    if (!pages) {
      return;
    }
    for (ContentsContainerView* container : pages->contents_container_views()) {
      auto* page = container ? container->contents_view() : nullptr;
      if (page) {
        auto* contents = page->web_contents();
        page->SetBackgroundVisible(!contents || !ShowsTheme(*contents));
      }
    }
  }

  void PageReady() {
    if (!view_ || std::exchange(page_ready_, true)) {
      return;
    }
    krypton_launch::MarkLaunch(krypton_launch::kMarkPagePainted);
    krypton_launch::StartWindowPageReady();
    ReleasePageColor();
  }

  void SetTransitionsDisabled(bool disabled) {
    if (transitions_disabled_ == disabled) {
      return;
    }
    transitions_disabled_ = disabled;
    const BOOL value = disabled;
    ::DwmSetWindowAttribute(window_, DWMWA_TRANSITIONS_FORCEDISABLED, &value,
                            sizeof(value));
  }

  void Finish(bool cancel) {
    if (!view_) {
      return;
    }
    watch_.Stop();
    page_settle_.Stop();
    if (cancel) {
      krypton_launch::CancelStartWindow();
    }
    ReleasePageColor();
    SetTransitionsDisabled(false);
    Observe(nullptr);
    widget_observation_.Reset();
    view_ = nullptr;
    weak_factory_.InvalidateWeakPtrs();
    // This may run inside one of the notifications just unregistered.
    base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(FROM_HERE, this);
  }

  // views::WidgetObserver:
  void OnWidgetVisibilityChanged(views::Widget*, bool visible) override {
    if (visible) {
      OnShown();
    } else if (!shown_.is_null()) {
      Finish(/*cancel=*/true);  // Closing hides the window first.
    }
  }
  void OnWidgetClosing(views::Widget*) override { Finish(/*cancel=*/true); }
  void OnWidgetDestroying(views::Widget*) override { Finish(/*cancel=*/true); }

  // content::WebContentsObserver:
  void DidFirstVisuallyNonEmptyPaint() override {
    // The renderer reports the paint before the screen shows it.
    if (!page_ready_ && !page_settle_.IsRunning()) {
      page_settle_.Start(FROM_HERE, kPageSettle, this,
                         &StartWindowHandoff::PageReady);
    }
  }
  void RenderViewReady() override { HoldPageColor(); }
  void WebContentsDestroyed() override { PageReady(); }

  raw_ptr<BrowserView> view_;  // Null once finished.
  const HWND window_;
  const uint32_t page_color_;
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      widget_observation_{this};
  base::RepeatingTimer watch_;
  base::OneShotTimer page_settle_;
  base::TimeTicks shown_;
  base::TimeTicks controls_shown_;
  bool presented_ = false;
  bool controls_ready_ = false;
  bool page_ready_ = false;
  bool holding_ = false;
  bool transitions_disabled_ = false;
  base::WeakPtrFactory<StartWindowHandoff> weak_factory_{this};
};

}  // namespace

void HandOffStartWindow(BrowserView& view) {
  static bool first = true;
  if (!std::exchange(first, false)) {
    return;
  }
  krypton_launch::StartupOpenedWindow();
  const HWND window =
      view.GetWidget() ? views::HWNDForWidget(view.GetWidget()) : nullptr;
  if (window && (krypton_launch::HasStartWindow() ||
                 krypton_launch::LaunchMarkersEnabled())) {
    new StartWindowHandoff(view, window);  // Deletes itself when finished.
  }
}

}  // namespace krypton_ui
