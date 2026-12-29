// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_NATIVE_WINDOW_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_NATIVE_WINDOW_H_

#include <optional>

#include "chrome/browser/ui/krypton_ui/frame_material.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect.h"

namespace ui {
class KeyEvent;
}

namespace views {
class Widget;
}

// What the module's surfaces need from the window system and Views doesn't
// offer. Each platform has its own native_window_<platform> file; nothing else
// in the per-window code calls the system directly.
namespace krypton_ui {

// The window as KrCreateParams.parent_window describes it. Null when this
// window can't hold the module's surfaces.
[[nodiscard]] void* NativeWindowFor(const views::Widget* widget);

// The top left corner of native_client.h's area on the screen, in DIPs.
[[nodiscard]] std::optional<gfx::Point> ReadNativeClientOrigin(
    const views::Widget* widget);
// The window that has `client` as its drawable area, both in DIPs.
[[nodiscard]] gfx::Rect WindowBoundsForClient(const views::Widget* widget,
                                              const gfx::Rect& client);

// Takes the keyboard back when one of the module's own surfaces holds it.
void TakeFocusFromModule(const views::Widget* widget);
// Whether the user is in this window or in one that belongs to it.
[[nodiscard]] bool OwnsForegroundWindow(const views::Widget* widget);
// Gives `widget`, a popup, to one of the module's windows, so that it stays
// above that one. False where the window system can't.
[[nodiscard]] bool KeepAboveWindow(const views::Widget* widget, void* window);

// KrBrowser.unhandled_key's message, when it's a key press.
[[nodiscard]] std::optional<ui::KeyEvent> KeyPressFromModule(
    const void* native_message);

enum class FrameCorners { kSystem, kSquare, kRound };
void SetFrameCorners(const views::Widget* widget, FrameCorners corners);
// Both return whether the window system took the change.
[[nodiscard]] bool SetFrameDark(const views::Widget* widget, bool dark);
[[nodiscard]] bool SetFrameMaterial(const views::Widget* widget,
                                    FrameMaterial material);

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_NATIVE_WINDOW_H_
