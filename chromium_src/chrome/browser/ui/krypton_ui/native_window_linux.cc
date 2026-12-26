// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include <algorithm>

#include "chrome/browser/ui/krypton_ui/native_window.h"
#include "ui/events/event.h"
#include "ui/views/widget/widget.h"

namespace krypton_ui {

void* NativeWindowFor(const views::Widget* widget) {
  // The contract doesn't say yet how a Wayland or X11 window reaches the
  // module, so ordinary windows keep Chromium's own controls for now.
  return nullptr;
}

std::optional<gfx::Point> ReadNativeClientOrigin(const views::Widget* widget) {
  if (!widget) {
    return std::nullopt;
  }
  return widget->GetClientAreaBoundsInScreen().origin();
}

gfx::Rect WindowBoundsForClient(const views::Widget* widget,
                                const gfx::Rect& client) {
  if (!widget) {
    return client;
  }
  const auto window = widget->GetWindowBoundsInScreen();
  const auto current = widget->GetClientAreaBoundsInScreen();
  auto result = client;
  result.Offset(window.origin() - current.origin());
  result.set_size(gfx::Size(
      client.width() + std::max(0, window.width() - current.width()),
      client.height() + std::max(0, window.height() - current.height())));
  return result;
}

void TakeFocusFromModule(const views::Widget* widget) {
  // The compositor gives the keyboard to the browser's own surface.
}

bool OwnsForegroundWindow(const views::Widget* widget) {
  if (!widget) {
    return false;
  }
  return widget->IsActive() ||
         std::ranges::any_of(
             views::Widget::GetAllOwnedWidgets(widget->GetNativeView()),
             [](const views::Widget* owned) { return owned->IsActive(); });
}

std::optional<ui::KeyEvent> KeyPressFromModule(const void* native_message) {
  // The contract has no key message for Linux yet.
  return std::nullopt;
}

void SetFrameCorners(const views::Widget* widget, FrameCorners corners) {
  // Krypton draws the frame itself, corners included.
}

bool SetFrameDark(const views::Widget* widget, bool dark) {
  return false;
}

bool SetFrameMaterial(const views::Widget* widget, FrameMaterial material) {
  return !HasNativeFrameMaterial(material);
}

}  // namespace krypton_ui
