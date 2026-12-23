// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/app/krypton_launch/start_window.h"

#include <windows.h>

#include <dwmapi.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>
#include <utility>

#include "base/command_line.h"
#include "base/compiler_specific.h"
#include "base/containers/span.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/memory/self_deleting.h"
#include "base/threading/platform_thread.h"
#include "base/time/time.h"
#include "base/win/scoped_handle.h"
#include "chrome/app/krypton_launch/launch_markers.h"
#include "chrome/app/krypton_launch/running_browser.h"
#include "chrome/app/krypton_launch/start_window_messages.h"
#include "chrome/app/krypton_launch/start_window_painter.h"
#include "chrome/app/krypton_launch/start_window_record.h"
#include "chrome/common/chrome_constants.h"
#include "chrome/common/chrome_switches.h"

namespace krypton_launch {
namespace {

// How long the drawn page waits for the real one after the controls have
// appeared. The page usually paints a little later, and fading into it looks
// better than fading into an empty card. Clicks already pass through, and any
// key, mouse button or move to the window's edge ends the wait.
constexpr base::TimeDelta kPageWait = base::Milliseconds(600);

constexpr base::TimeDelta kFadeIn = base::Milliseconds(70);
constexpr base::TimeDelta kControlsFade = base::Milliseconds(140);
constexpr base::TimeDelta kPageFade = base::Milliseconds(180);

// Showing the drawing later than this would only add a flash.
constexpr base::TimeDelta kTooLate = base::Milliseconds(500);
// The browser never took over: fade out and leave the attempt unfinished.
constexpr base::TimeDelta kGiveUp = base::Seconds(10);

constexpr base::TimeDelta kFadeStep = base::Milliseconds(8);
constexpr base::TimeDelta kWatchStep = base::Milliseconds(15);
constexpr base::TimeDelta kIdleStep = base::Milliseconds(100);

// A pointer this close to the window's edge may be opening a hidden sidebar,
// which slides over the page.
constexpr int kEdgeDips = 16;

std::atomic<bool> g_attempt_open = false;

RECT ToRect(const Bounds& bounds) {
  return {bounds.left, bounds.top, bounds.right, bounds.bottom};
}

Bounds ToBounds(const RECT& rect) {
  return {static_cast<int32_t>(rect.left), static_cast<int32_t>(rect.top),
          static_cast<int32_t>(rect.right), static_cast<int32_t>(rect.bottom)};
}

bool Near(const Bounds& first, const Bounds& second) {
  return std::abs(first.left - second.left) <= 1 &&
         std::abs(first.top - second.top) <= 1 &&
         std::abs(first.right - second.right) <= 1 &&
         std::abs(first.bottom - second.bottom) <= 1;
}

bool HighContrast() {
  HIGHCONTRASTW contrast{.cbSize = sizeof(contrast)};
  return ::SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast),
                                 &contrast, 0) &&
         (contrast.dwFlags & HCF_HIGHCONTRASTON);
}

bool AnimationsEnabled() {
  BOOL enabled = TRUE;
  return !::SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &enabled, 0) ||
         enabled;
}

// The monitor the window was on still has the same place, size and taskbar.
bool SameMonitor(const StartWindowRecord& record) {
  const RECT frame = ToRect(record.frame);
  const HMONITOR monitor = ::MonitorFromRect(&frame, MONITOR_DEFAULTTONULL);
  MONITORINFO info{.cbSize = sizeof(info)};
  return monitor && ::GetMonitorInfoW(monitor, &info) &&
         ToBounds(info.rcMonitor) == record.monitor &&
         ToBounds(info.rcWork) == record.work_area;
}

// One layered window. Its pixels are set once; fades only change the alpha the
// compositor applies to the whole window.
class Part {
 public:
  using Paint = void (*)(const StartWindowRecord&, base::span<uint32_t>);

  Part() = default;
  Part(const Part&) = delete;
  Part& operator=(const Part&) = delete;
  ~Part() { Destroy(); }

  // Creates the window hidden and gives it its pixels.
  [[nodiscard]] bool Create(const wchar_t* window_class,
                            const Bounds& bounds,
                            HWND owner,
                            void* context,
                            const StartWindowRecord& record,
                            Paint paint) {
    // A tool window without a title stays out of the taskbar and Alt+Tab, and
    // one that never takes activation or focus isn't announced.
    window_ = ::CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, window_class, L"",
        WS_POPUP, bounds.left, bounds.top, bounds.width(), bounds.height(),
        owner, nullptr, ::GetModuleHandleW(nullptr), context);
    return window_ && ::GetDpiForWindow(window_) == record.dpi &&
           SetPixels(bounds, record, paint);
  }

  void Destroy() {
    if (window_) {
      ::DestroyWindow(std::exchange(window_, nullptr));
    }
  }

  // The window has already gone.
  void Forget() { window_ = nullptr; }

  void SetOpacity(double opacity) {
    const auto alpha =
        static_cast<BYTE>(std::clamp(opacity, 0.0, 1.0) * 255 + 0.5);
    if (!window_ || alpha == alpha_) {
      return;
    }
    alpha_ = alpha;
    BLENDFUNCTION blend{AC_SRC_OVER, 0, alpha, AC_SRC_ALPHA};
    ::UpdateLayeredWindow(window_, nullptr, nullptr, nullptr, nullptr, nullptr,
                          0, &blend, ULW_ALPHA);
  }

  void PassClicksThrough() {
    if (window_) {
      ::SetWindowLongPtrW(
          window_, GWL_EXSTYLE,
          ::GetWindowLongPtrW(window_, GWL_EXSTYLE) | WS_EX_TRANSPARENT);
    }
  }

  [[nodiscard]] HWND window() const { return window_; }

 private:
  [[nodiscard]] bool SetPixels(const Bounds& bounds,
                               const StartWindowRecord& record,
                               Paint paint) {
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = bounds.width();
    info.bmiHeader.biHeight = -bounds.height();  // Top row first.
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    const HDC context = ::CreateCompatibleDC(nullptr);
    void* bits = nullptr;
    const HBITMAP bitmap =
        ::CreateDIBSection(context, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    bool updated = false;
    if (context && bitmap && bits) {
      const auto count = static_cast<size_t>(bounds.width()) *
                         static_cast<size_t>(bounds.height());
      // SAFETY: the DIB section above holds exactly width * height 32-bit
      // pixels, and it outlives the call.
      paint(record,
            UNSAFE_BUFFERS(base::span(static_cast<uint32_t*>(bits), count)));
      const HGDIOBJ previous = ::SelectObject(context, bitmap);
      POINT origin{bounds.left, bounds.top};
      SIZE size{bounds.width(), bounds.height()};
      POINT source{};
      BLENDFUNCTION blend{AC_SRC_OVER, 0, alpha_, AC_SRC_ALPHA};
      updated = ::UpdateLayeredWindow(window_, nullptr, &origin, &size, context,
                                      &source, 0, &blend, ULW_ALPHA);
      ::SelectObject(context, previous);
    }
    if (bitmap) {
      ::DeleteObject(bitmap);
    }
    if (context) {
      ::DeleteDC(context);
    }
    return updated;
  }

  HWND window_ = nullptr;
  BYTE alpha_ = 0;
};

// Lives on the start window's thread from the first check to the last fade.
//
// Once the browser's window owns these, Windows joins the two threads' input
// queues, so a stall here could hold up the browser's input. From then on this
// thread only pumps messages, reads window state and changes alpha. Registry
// and file work happens before the windows show and after they are destroyed.
class StartWindow {
 public:
  explicit StartWindow(const StartWindowRecord& record)
      : record_(record),
        animate_(!record.reduce_motion && AnimationsEnabled()) {}
  StartWindow(const StartWindow&) = delete;
  StartWindow& operator=(const StartWindow&) = delete;

  // Draws the hidden windows. The browser can already find and message them.
  [[nodiscard]] bool Create() {
    if (!RegisterClasses()) {
      return false;
    }
    const Bounds& frame = record_.frame;
    const Bounds card{
        frame.left + record_.card.left, frame.top + record_.card.top,
        frame.left + record_.card.right, frame.top + record_.card.bottom};
    // The page owns the frame until the browser owns both, so nothing can come
    // between them.
    if (!page_.Create(kStartWindowClass, card, nullptr, this, record_,
                      &PaintCard) ||
        !frame_.Create(kStartWindowFrameClass, frame, page_.window(), this,
                       record_, &PaintFrame)) {
      return false;
    }
    if (record_.page_color) {
      ::SetPropW(
          page_.window(), kStartWindowPageColor,
          reinterpret_cast<HANDLE>(static_cast<uintptr_t>(record_.page_color)));
    }
    return true;
  }

  // Shows the windows and stays until they have left. Returns false when the
  // browser never took over.
  [[nodiscard]] bool Run() {
    Show();
    // Finer than the default timer, which would make the fades uneven.
    const base::win::ScopedHandle fade_timer(
        ::CreateWaitableTimerExW(nullptr, nullptr,
                                 CREATE_WAITABLE_TIMER_HIGH_RESOLUTION |
                                     CREATE_WAITABLE_TIMER_MANUAL_RESET,
                                 TIMER_ALL_ACCESS));
    while (!done_) {
      const base::TimeDelta step = NextStep();
      HANDLE timer = fade_timer.get();
      LARGE_INTEGER due{.QuadPart = -step.InMicroseconds() * 10};
      const bool use_timer =
          fade_timer.is_valid() && step == kFadeStep &&
          ::SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE);
      ::MsgWaitForMultipleObjectsEx(
          use_timer ? 1 : 0, use_timer ? &timer : nullptr,
          static_cast<DWORD>(step.InMilliseconds()) + (use_timer ? 8 : 0),
          QS_ALLINPUT, MWMO_INPUTAVAILABLE);
      MSG message;
      while (!done_ && ::PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
        ::DispatchMessageW(&message);
      }
      if (!done_) {
        Advance(base::TimeTicks::Now());
      }
    }
    frame_.Destroy();
    if (page_.window()) {
      ::RemovePropW(page_.window(), kStartWindowPageColor);
    }
    page_.Destroy();
    if (!shown_.is_null()) {
      MarkLaunch(kMarkStartWindowGone);
    }
    return !gave_up_;
  }

 private:
  // A fade from opaque to clear.
  struct Fade {
    std::optional<base::TimeTicks> start;
    base::TimeDelta length;

    [[nodiscard]] bool running() const { return start.has_value(); }
    [[nodiscard]] double Opacity(base::TimeTicks now) const {
      if (!start) {
        return 1;
      }
      const double amount =
          length.is_zero() ? 1 : std::min(1.0, (now - *start) / length);
      return 1 - amount * amount * (3 - 2 * amount);
    }
  };

  [[nodiscard]] static bool RegisterClasses() {
    for (const wchar_t* name : {kStartWindowClass, kStartWindowFrameClass}) {
      const WNDCLASSEXW window_class{
          .cbSize = sizeof(window_class),
          .lpfnWndProc = &StartWindow::WindowProc,
          .hInstance = ::GetModuleHandleW(nullptr),
          .hCursor = ::LoadCursorW(nullptr, IDC_ARROW),
          .lpszClassName = name,
      };
      if (!::RegisterClassExW(&window_class)) {
        return false;
      }
    }
    return true;
  }

  static LRESULT CALLBACK WindowProc(HWND window,
                                     UINT message,
                                     WPARAM wparam,
                                     LPARAM lparam) {
    if (message == WM_NCCREATE) {
      ::SetWindowLongPtrW(
          window, GWLP_USERDATA,
          reinterpret_cast<LONG_PTR>(
              reinterpret_cast<CREATESTRUCTW*>(lparam)->lpCreateParams));
    }
    auto* self = reinterpret_cast<StartWindow*>(
        ::GetWindowLongPtrW(window, GWLP_USERDATA));
    if (self && self->OnMessage(window, message, wparam)) {
      return message == WM_MOUSEACTIVATE ? MA_NOACTIVATE : 0;
    }
    return ::DefWindowProcW(window, message, wparam, lparam);
  }

  bool OnMessage(HWND window, UINT message, WPARAM wparam) {
    switch (message) {
      case WM_MOUSEACTIVATE:
        return true;
      case WM_CLOSE:
      case WM_DISPLAYCHANGE:
      case WM_DPICHANGED:
      case kStartWindowCancel:
        done_ = true;
        return true;
      case WM_ENDSESSION:
        // Signing out or shutting down isn't a crash.
        if (wparam && g_attempt_open.exchange(false)) {
          EndAttempt();
        }
        return false;
      case WM_NCDESTROY:
        if (window == page_.window()) {
          page_.Forget();
          done_ = true;
        } else if (window == frame_.window()) {
          frame_.Forget();
        }
        return false;
      case kStartWindowAdopt:
        Adopt(reinterpret_cast<HWND>(wparam));
        return true;
      case kStartWindowControlsReady:
        ControlsReady(base::TimeTicks::Now());
        return true;
      case kStartWindowPageReady:
        page_ready_ = true;
        if (controls_fade_.running()) {
          FadePage(base::TimeTicks::Now());
        }
        return true;
    }
    return false;
  }

  void Show() {
    // Handle anything the browser already sent. It may have its own window up.
    MSG message;
    while (!done_ && ::PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
      ::DispatchMessageW(&message);
    }
    if (done_ || (browser_ && ::IsWindowVisible(browser_))) {
      done_ = true;
      return;
    }
    shown_ = base::TimeTicks::Now();
    if (!animate_) {
      frame_.SetOpacity(1);
      page_.SetOpacity(1);
    }
    // Not ShowWindow: the first call uses the launch's own show state, which
    // belongs to the browser's window.
    constexpr UINT kFlags =
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW;
    ::SetWindowPos(page_.window(), HWND_TOP, 0, 0, 0, 0, kFlags);
    ::SetWindowPos(frame_.window(), HWND_TOP, 0, 0, 0, 0, kFlags);
    MarkLaunch(kMarkStartWindowShown);
  }

  // The browser's window owns the drawing: Windows then keeps it above that
  // window, below other apps, and hides both together.
  void Adopt(HWND browser) {
    DWORD process = 0;
    if (browser_ || !::GetWindowThreadProcessId(browser, &process) ||
        process != ::GetCurrentProcessId()) {
      return;
    }
    browser_ = browser;
    for (const HWND part : {page_.window(), frame_.window()}) {
      ::SetWindowLongPtrW(part, GWLP_HWNDPARENT,
                          reinterpret_cast<LONG_PTR>(browser));
    }
    StayAboveBrowser();
  }

  // Ownership orders the windows whenever one of them moves in the stack. This
  // covers a browser window that came to the front just before it.
  void StayAboveBrowser() {
    HWND above = ::GetWindow(browser_, GW_HWNDPREV);
    if (above && (above == page_.window() || above == frame_.window())) {
      return;
    }
    if (!above || (::GetWindowLongPtrW(above, GWL_EXSTYLE) & WS_EX_TOPMOST)) {
      above = HWND_TOP;  // The top of the ordinary windows.
    }
    constexpr UINT kFlags =
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER;
    for (const HWND part : {page_.window(), frame_.window()}) {
      if (part) {
        ::SetWindowPos(part, above, 0, 0, 0, 0, kFlags);
      }
    }
  }

  // False once the browser's window no longer matches the drawing: it closed,
  // hid, minimized, moved or was resized.
  [[nodiscard]] bool BrowserMatches() {
    if (!::IsWindow(browser_) || ::IsIconic(browser_)) {
      return false;
    }
    if (!::IsWindowVisible(browser_)) {
      return !browser_seen_;
    }
    if (!browser_seen_) {
      browser_seen_ = true;
      StayAboveBrowser();
    }
    RECT rect{};
    if (FAILED(::DwmGetWindowAttribute(browser_, DWMWA_EXTENDED_FRAME_BOUNDS,
                                       &rect, sizeof(rect)))) {
      return false;
    }
    // Its first bounds can lag behind the show by one step.
    mismatches_ = Near(ToBounds(rect), record_.frame) ? 0 : mismatches_ + 1;
    return mismatches_ < 2;
  }

  void ControlsReady(base::TimeTicks now) {
    if (controls_fade_.running()) {
      return;
    }
    frame_.PassClicksThrough();
    page_.PassClicksThrough();
    controls_fade_ = {now, animate_ ? kControlsFade : base::TimeDelta()};
    if (page_ready_) {
      FadePage(now);
      return;
    }
    page_deadline_ = now + kPageWait;
    ::GetCursorPos(&pointer_);
    last_input_ = LastInput();
  }

  void FadePage(base::TimeTicks now) {
    if (!page_fade_.running()) {
      page_fade_ = {now, animate_ ? kPageFade : base::TimeDelta()};
    }
  }

  [[nodiscard]] static DWORD LastInput() {
    LASTINPUTINFO input{.cbSize = sizeof(input)};
    return ::GetLastInputInfo(&input) ? input.dwTime : 0;
  }

  // Whether the user has started to do something the drawn page could hide.
  [[nodiscard]] bool UserActed() {
    for (const int button : {VK_LBUTTON, VK_RBUTTON, VK_MBUTTON}) {
      if (::GetAsyncKeyState(button) < 0) {
        return true;
      }
    }
    const DWORD input = LastInput();
    POINT pointer = pointer_;
    ::GetCursorPos(&pointer);
    const bool input_changed = std::exchange(last_input_, input) != input;
    const POINT previous = std::exchange(pointer_, pointer);
    if (previous.x == pointer.x && previous.y == pointer.y) {
      return input_changed;  // Input that isn't a move: a key or the wheel.
    }
    const int edge = ::MulDiv(kEdgeDips, static_cast<int>(record_.dpi),
                              USER_DEFAULT_SCREEN_DPI);
    RECT middle = ToRect(record_.frame);
    ::InflateRect(&middle, -edge, -edge);
    const RECT frame = ToRect(record_.frame);
    return ::PtInRect(&frame, pointer) && !::PtInRect(&middle, pointer);
  }

  [[nodiscard]] base::TimeDelta NextStep() const {
    if ((controls_fade_.running() && frame_.window()) || page_fade_.running() ||
        (animate_ && base::TimeTicks::Now() - shown_ < kFadeIn)) {
      return kFadeStep;
    }
    return browser_ ? kWatchStep : kIdleStep;
  }

  void Advance(base::TimeTicks now) {
    if (browser_ && !BrowserMatches()) {
      done_ = true;
      return;
    }
    if (!page_fade_.running()) {
      if (page_deadline_ && UserActed()) {
        done_ = true;
        return;
      }
      if (page_deadline_ && now >= *page_deadline_) {
        // The real card already shows the saved page colour, so this is only
        // visible if the page paints in the meantime.
        FadePage(now);
      } else if (now - shown_ >= kGiveUp) {
        gave_up_ = true;
        ControlsReady(now);
        FadePage(now);
      }
    }
    const double fade_in =
        animate_ ? std::min(1.0, (now - shown_) / kFadeIn) : 1;
    const double frame_opacity = controls_fade_.Opacity(now);
    const double page_opacity = page_fade_.Opacity(now);
    frame_.SetOpacity(fade_in * frame_opacity);
    page_.SetOpacity(fade_in * page_opacity);
    if (frame_opacity <= 0) {
      frame_.Destroy();
    }
    done_ = frame_opacity <= 0 && page_opacity <= 0;
  }

  const StartWindowRecord record_;
  const bool animate_;
  Part page_;
  Part frame_;
  HWND browser_ = nullptr;
  bool browser_seen_ = false;
  int mismatches_ = 0;
  bool page_ready_ = false;
  bool gave_up_ = false;
  bool done_ = false;
  base::TimeTicks shown_;
  Fade controls_fade_;
  Fade page_fade_;
  std::optional<base::TimeTicks> page_deadline_;
  POINT pointer_{};
  DWORD last_input_ = 0;
};

class StartWindowThread final : public base::PlatformThread::Delegate,
                                public base::SelfDeleting {
 public:
  StartWindowThread(base::FilePath user_data_dir,
                    std::wstring profile_directory,
                    bool maximize,
                    base::SelfDeletingPassKey key)
      : SelfDeleting(key),
        requested_(base::TimeTicks::Now()),
        user_data_dir_(std::move(user_data_dir)),
        profile_directory_(std::move(profile_directory)),
        maximize_(maximize) {}

  void ThreadMain() override {
    base::PlatformThread::SetName("KryptonStartWindow");
    Run();
    delete this;
  }

 private:
  ~StartWindowThread() override = default;

  void Run() {
    // The first run and its welcome page look nothing like the last window.
    if (HighContrast() ||
        !base::PathExists(user_data_dir_.Append(chrome::kFirstRunSentinel))) {
      return;
    }
    const auto record = ReadRecord();
    if (!record || (maximize_ && !record->maximized) ||
        (!profile_directory_.empty() &&
         record->profile != HashProfileDirectory(profile_directory_))) {
      return;
    }
    // Two quick launches both find no running browser. Only the first draws.
    const std::wstring name = L"Local\\KryptonStartWindow-" + InstallKeyName();
    const HANDLE mutex = ::CreateMutexW(nullptr, FALSE, name.c_str());
    const bool taken = ::GetLastError() == ERROR_ALREADY_EXISTS;
    const base::win::ScopedHandle only_one(mutex);
    if (!only_one.is_valid() || taken) {
      return;
    }
    // The browser sets the process's DPI awareness only once it runs.
    ::SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (!SameMonitor(*record)) {
      return;
    }
    StartWindow window(*record);
    if (!window.Create() || base::TimeTicks::Now() - requested_ > kTooLate ||
        !BeginAttempt()) {
      return;
    }
    g_attempt_open = true;
    const bool handed_over = window.Run();
    if (g_attempt_open.exchange(false) && handed_over) {
      EndAttempt();
    }
  }

  const base::TimeTicks requested_;
  const base::FilePath user_data_dir_;
  const std::wstring profile_directory_;
  const bool maximize_;
};

// Whether this is a plain launch, from a shortcut or by hand.
bool IsPlainLaunch(const base::CommandLine& command_line) {
  // Installed shortcuts say where they are, which changes nothing else.
  return std::ranges::all_of(
             command_line.GetSwitches(),
             [](const auto& entry) {
               return entry.first == switches::kProfileDirectory ||
                      entry.first == switches::kSourceShortcutLocation;
             }) &&
         command_line.GetArgs().empty();
}

}  // namespace

void ShowStartWindow(const base::CommandLine& command_line) {
  if (!IsPlainLaunch(command_line) ||
      IsLaunchStepOff(L"KRYPTON_START_WINDOW")) {
    return;
  }
  base::FilePath user_data_dir = LaunchUserDataDir(command_line);
  if (user_data_dir.empty() || IsBrowserRunning(user_data_dir)) {
    return;
  }
  STARTUPINFOW startup{.cb = sizeof(startup)};
  ::GetStartupInfoW(&startup);
  bool maximize = false;
  if (startup.dwFlags & STARTF_USESHOWWINDOW) {
    switch (startup.wShowWindow) {
      case SW_HIDE:
      case SW_SHOWMINIMIZED:
      case SW_MINIMIZE:
      case SW_SHOWMINNOACTIVE:
      case SW_FORCEMINIMIZE:
        return;
      case SW_SHOWMAXIMIZED:
        maximize = true;
        break;
    }
  }
  base::PlatformThread::CreateNonJoinableWithType(
      0,
      base::MakeSelfDeleting<StartWindowThread>(
          std::move(user_data_dir),
          command_line.GetSwitchValueNative(switches::kProfileDirectory),
          maximize),
      base::ThreadType::kDefault);
}

void EndStartWindow() {
  if (g_attempt_open.exchange(false)) {
    EndAttempt();
  }
}

}  // namespace krypton_launch
