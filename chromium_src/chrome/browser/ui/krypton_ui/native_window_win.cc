// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include <windows.h>

#include <dwmapi.h>

#include <algorithm>

#include "base/numerics/safe_conversions.h"
#include "chrome/browser/ui/krypton_ui/native_window.h"
#include "ui/display/win/screen_win.h"
#include "ui/events/event.h"
#include "ui/events/win/events_win_utils.h"
#include "ui/views/widget/widget.h"
#include "ui/views/win/hwnd_util.h"

namespace krypton_ui {
namespace {

HWND WindowOf(const views::Widget* widget) {
  return widget ? views::HWNDForWidget(widget) : nullptr;
}

}  // namespace

void* NativeWindowFor(const views::Widget* widget) {
  return WindowOf(widget);
}

std::optional<gfx::Point> ReadNativeClientOrigin(const views::Widget* widget) {
  const HWND window = WindowOf(widget);
  POINT origin{};
  if (!window || !::ClientToScreen(window, &origin)) {
    return std::nullopt;
  }
  return display::win::GetScreenWin()
      ->ScreenToDIPRect(window, gfx::Rect(origin.x, origin.y, 0, 0))
      .origin();
}

gfx::Rect WindowBoundsForClient(const views::Widget* widget,
                                const gfx::Rect& client) {
  const HWND window = WindowOf(widget);
  RECT native_client{}, native_window{};
  POINT client_origin{};
  if (!window || !::GetClientRect(window, &native_client) ||
      !::GetWindowRect(window, &native_window) ||
      !::ClientToScreen(window, &client_origin)) {
    return client;
  }
  const UINT dpi = ::GetDpiForWindow(window);
  if (!dpi) {
    return client;
  }
  const float scale = static_cast<float>(dpi) / USER_DEFAULT_SCREEN_DPI;
  // Read the actual native frame after titlebar extension, rather than adding
  // an assumed caption or resize-border size from a different frame mode.
  const int horizontal = std::max(
      0L, native_window.right - native_window.left - native_client.right);
  const int vertical = std::max(
      0L, native_window.bottom - native_window.top - native_client.bottom);
  auto result = client;
  result.Offset(
      -base::ClampCeil<int>((client_origin.x - native_window.left) / scale),
      -base::ClampCeil<int>((client_origin.y - native_window.top) / scale));
  result.set_size(
      gfx::Size(base::ClampCeil<int>(client.width() + horizontal / scale),
                base::ClampCeil<int>(client.height() + vertical / scale)));
  return result;
}

void TakeFocusFromModule(const views::Widget* widget) {
  // The module's islands are child windows that hold Win32 keyboard focus while
  // in use. Chromium only moves focus inside its own window, so a focused page
  // would still leave keys with the island.
  const HWND window = WindowOf(widget);
  const HWND focus = ::GetFocus();
  if (window && focus && ::IsChild(window, focus)) {
    ::SetFocus(window);
  }
}

bool OwnsForegroundWindow(const views::Widget* widget) {
  const HWND window = WindowOf(widget);
  const HWND foreground = ::GetForegroundWindow();
  return window && foreground &&
         ::GetAncestor(foreground, GA_ROOTOWNER) ==
             ::GetAncestor(window, GA_ROOTOWNER);
}

bool KeepAboveWindow(const views::Widget* widget, void* window) {
  const HWND popup = WindowOf(widget);
  const HWND owner = static_cast<HWND>(window);
  if (!popup || !::IsWindow(owner)) {
    return false;
  }
  ::SetWindowLongPtr(popup, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(owner));
  return ::GetWindow(popup, GW_OWNER) == ::GetAncestor(owner, GA_ROOT);
}

std::optional<ui::KeyEvent> KeyPressFromModule(const void* native_message) {
  const auto& message = *static_cast<const MSG*>(native_message);
  if (message.message != WM_KEYDOWN && message.message != WM_SYSKEYDOWN) {
    return std::nullopt;
  }
  // Use Chromium's native conversion, including repeat state, AltGr and the
  // original event timestamp, just as its Views keyboard path does.
  return ui::KeyEventFromMSG({message.hwnd,
                              message.message,
                              message.wParam,
                              message.lParam,
                              message.time,
                              {message.pt.x, message.pt.y}});
}

void SetFrameCorners(const views::Widget* widget, FrameCorners corners) {
  if (const HWND window = WindowOf(widget)) {
    const DWM_WINDOW_CORNER_PREFERENCE preference =
        corners == FrameCorners::kSquare  ? DWMWCP_DONOTROUND
        : corners == FrameCorners::kRound ? DWMWCP_ROUND
                                          : DWMWCP_DEFAULT;
    ::DwmSetWindowAttribute(window, DWMWA_WINDOW_CORNER_PREFERENCE, &preference,
                            sizeof(preference));
  }
}

bool SetFrameDark(const views::Widget* widget, bool dark) {
  const HWND window = WindowOf(widget);
  const BOOL value = dark;
  return window &&
         SUCCEEDED(::DwmSetWindowAttribute(
             window, DWMWA_USE_IMMERSIVE_DARK_MODE, &value, sizeof(value)));
}

bool SetFrameMaterial(const views::Widget* widget, FrameMaterial material) {
  // Mica also restores the stock fallback behind the opaque compositor.
  DWM_SYSTEMBACKDROP_TYPE type = DWMSBT_MAINWINDOW;
  if (material == FrameMaterial::kMicaAlt) {
    type = DWMSBT_TABBEDWINDOW;
  } else if (material == FrameMaterial::kTransparent ||
             material == FrameMaterial::kAcrylic) {
    type = DWMSBT_TRANSIENTWINDOW;
  }
  const HWND window = WindowOf(widget);
  return window && SUCCEEDED(::DwmSetWindowAttribute(
                       window, DWMWA_SYSTEMBACKDROP_TYPE, &type, sizeof(type)));
}

}  // namespace krypton_ui
