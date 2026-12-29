// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#import <AppKit/AppKit.h>

#include <algorithm>

#include "base/apple/owned_objc.h"
#include "chrome/browser/ui/krypton_ui/native_window.h"
#include "ui/events/event.h"
#include "ui/views/widget/widget.h"

namespace krypton_ui {
namespace {

NSWindow* WindowOf(const views::Widget* widget) {
  return widget ? widget->GetNativeWindow().GetNativeNSWindow() : nil;
}

}  // namespace

void* NativeWindowFor(const views::Widget* widget) {
  return (__bridge void*)WindowOf(widget).contentView;
}

std::optional<gfx::Point> ReadNativeClientOrigin(const views::Widget* widget) {
  if (!WindowOf(widget)) {
    return std::nullopt;
  }
  return widget->GetClientAreaBoundsInScreen().origin();
}

gfx::Rect WindowBoundsForClient(const views::Widget* widget,
                                const gfx::Rect& client) {
  NSWindow* window = WindowOf(widget);
  if (!window) {
    return client;
  }
  // Only the title bar can lie outside the content, and it's at the top.
  const NSRect frame =
      [window frameRectForContentRect:NSMakeRect(0, 0, client.width(),
                                                 client.height())];
  auto result = client;
  const int title_bar =
      std::max(0, static_cast<int>(NSHeight(frame)) - client.height());
  result.Offset(0, -title_bar);
  result.set_height(client.height() + title_bar);
  return result;
}

void TakeFocusFromModule(const views::Widget* widget) {
  // Every focusable thing is a view of the same window here, so focusing the
  // page already takes the keyboard from the module's views.
}

bool OwnsForegroundWindow(const views::Widget* widget) {
  NSWindow* window = WindowOf(widget);
  for (NSWindow* key = NSApp.keyWindow; window && key; key = key.parentWindow) {
    if (key == window) {
      return true;
    }
  }
  return false;
}

bool KeepAboveWindow(const views::Widget* widget, void* window) {
  // The module opens videos in their own app here instead.
  return false;
}

std::optional<ui::KeyEvent> KeyPressFromModule(const void* native_message) {
  NSEvent* event = (__bridge NSEvent*)native_message;
  if (event.type != NSEventTypeKeyDown) {
    return std::nullopt;
  }
  return ui::KeyEvent(base::apple::OwnedNSEvent(event));
}

void SetFrameCorners(const views::Widget* widget, FrameCorners corners) {
  // macOS rounds and squares window corners itself.
}

bool SetFrameDark(const views::Widget* widget, bool dark) {
  NSWindow* window = WindowOf(widget);
  window.appearance = [NSAppearance
      appearanceNamed:dark ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua];
  return window != nil;
}

bool SetFrameMaterial(const views::Widget* widget, FrameMaterial material) {
  // Windows' materials have no counterpart here; the module draws its own.
  return !HasNativeFrameMaterial(material);
}

}  // namespace krypton_ui
