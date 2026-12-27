// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include <cmath>

#include "chrome/browser/ui/krypton_ui/linux_window.h"
#include "chrome/browser/ui/krypton_ui/native_client.h"
#include "ui/aura/window_tree_host_platform.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/platform_window/platform_window.h"

namespace krypton_ui {

std::optional<NativeClient> ReadNativeClient(const void* window) {
  auto* host = HostOf(window);
  if (!host || !host->platform_window()) {
    return std::nullopt;
  }
  gfx::Rect client(host->platform_window()->GetBoundsInDIP().size());
  client.Inset(FrameInsetsOf(window));
  const float scale = host->device_scale_factor();
  return NativeClient{static_cast<int>(std::lround(client.width() * scale)),
                      static_cast<int>(std::lround(client.height() * scale)),
                      scale};
}

bool IsUsableNativeWindow(const void* window) {
  return InterfaceOf(window);
}

}  // namespace krypton_ui
