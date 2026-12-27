// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_LINUX_WINDOW_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_LINUX_WINDOW_H_

#include "krypton_ui/abi/linux.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/native_ui_types.h"

namespace aura {
class WindowTreeHostPlatform;
}

namespace ui {
class NativeInterfaceExtension;
struct NativeInterfaceParent;
}  // namespace ui

// On Linux the opaque native window of native_window.h is an accelerated widget
// id. It names a toplevel window without pointing at it, so a stale one is
// harmless: every function here takes an id whose window is gone.
namespace krypton_ui {

[[nodiscard]] void* NativeWindowFromId(gfx::AcceleratedWidget id);
[[nodiscard]] aura::WindowTreeHostPlatform* HostOf(const void* window);

// Null when the window can't hold the module's surfaces.
[[nodiscard]] ui::NativeInterfaceExtension* InterfaceOf(const void* window);

// The band around the client area that holds the window's shadow and its resize
// edges, in DIPs. The browser draws it, so it is part of the native window.
[[nodiscard]] gfx::Insets FrameInsetsOf(const void* window);

[[nodiscard]] KrLinuxWindow DescribeLinuxWindow(
    const ui::NativeInterfaceParent& parent);

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_LINUX_WINDOW_H_
