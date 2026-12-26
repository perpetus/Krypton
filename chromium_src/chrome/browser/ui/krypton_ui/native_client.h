// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_NATIVE_CLIENT_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_NATIVE_CLIENT_H_

#include <optional>

// The part of a window that the module lays out. `window` is always
// KrCreateParams.parent_window. Each platform has a native_client_<platform>
// file, which reads the window system itself: Views can lag behind a resize.
namespace krypton_ui {

struct NativeClient {
  int pixel_width = 0;
  int pixel_height = 0;
  float scale = 1;
};
[[nodiscard]] std::optional<NativeClient> ReadNativeClient(const void* window);

// Whether `window` exists and this thread may give it to the module.
[[nodiscard]] bool IsUsableNativeWindow(const void* window);

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_NATIVE_CLIENT_H_
