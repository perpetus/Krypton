// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/linux_window.h"

#include <cstdint>

#include "ui/aura/window_tree_host_platform.h"
#include "ui/platform_window/extensions/native_interface_extension.h"
#include "ui/platform_window/platform_window.h"

namespace krypton_ui {

void* NativeWindowFromId(gfx::AcceleratedWidget id) {
  static_assert(sizeof(id) <= sizeof(uintptr_t));
  return reinterpret_cast<void*>(static_cast<uintptr_t>(id));
}

aura::WindowTreeHostPlatform* HostOf(const void* window) {
  const auto id =
      static_cast<gfx::AcceleratedWidget>(reinterpret_cast<uintptr_t>(window));
  auto* host = id != gfx::kNullAcceleratedWidget
                   ? aura::WindowTreeHost::GetForAcceleratedWidget(id)
                   : nullptr;
  return host ? aura::WindowTreeHostPlatform::GetHostForWindow(host->window())
              : nullptr;
}

ui::NativeInterfaceExtension* InterfaceOf(const void* window) {
  auto* host = HostOf(window);
  return host && host->platform_window()
             ? ui::GetNativeInterfaceExtension(*host->platform_window())
             : nullptr;
}

gfx::Insets FrameInsetsOf(const void* window) {
  auto* host = HostOf(window);
  return host && host->platform_window()
             ? host->CalculateInsetsInDIP(
                   host->platform_window()->GetPlatformWindowState())
             : gfx::Insets();
}

KrLinuxWindow DescribeLinuxWindow(const ui::NativeInterfaceParent& parent) {
  KrLinuxWindow window{};
  window.struct_size = sizeof(window);
  window.kind = KR_LINUX_WINDOW_WAYLAND;
  window.wayland_display = parent.display;
  if (!parent.generation) {
    return window;
  }
  window.generation = parent.generation;
  window.wayland_surface = parent.surface;
  window.wayland_xdg_surface = parent.xdg_surface;
  window.wayland_xdg_toplevel = parent.xdg_toplevel;
  window.wayland_window_geometry = {
      static_cast<float>(parent.geometry.x()),
      static_cast<float>(parent.geometry.y()),
      static_cast<float>(parent.geometry.width()),
      static_cast<float>(parent.geometry.height())};
  window.wayland_units_per_dip = parent.units_per_dip;
  window.wayland_topmost_sibling = parent.page_ceiling;
  return window;
}

}  // namespace krypton_ui
