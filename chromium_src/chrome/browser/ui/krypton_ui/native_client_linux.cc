// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/native_client.h"

// The contract doesn't say yet how a Wayland or X11 window reaches the module.
// Until it does, NativeWindowFor() returns no window and none gets here.
namespace krypton_ui {

std::optional<NativeClient> ReadNativeClient(const void* window) {
  return std::nullopt;
}

bool IsUsableNativeWindow(const void* window) {
  return false;
}

}  // namespace krypton_ui
