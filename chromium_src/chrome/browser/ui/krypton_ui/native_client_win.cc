// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include <windows.h>

#include "chrome/browser/ui/krypton_ui/native_client.h"

namespace krypton_ui {
namespace {

HWND WindowOf(const void* window) {
  return static_cast<HWND>(const_cast<void*>(window));
}

}  // namespace

std::optional<NativeClient> ReadNativeClient(const void* window) {
  RECT client{};
  if (!window || !::GetClientRect(WindowOf(window), &client)) {
    return std::nullopt;
  }
  const UINT dpi = ::GetDpiForWindow(WindowOf(window));
  if (!dpi) {
    return std::nullopt;
  }
  return NativeClient{static_cast<int>(client.right - client.left),
                      static_cast<int>(client.bottom - client.top),
                      static_cast<float>(dpi) / USER_DEFAULT_SCREEN_DPI};
}

bool IsUsableNativeWindow(const void* window) {
  return ::IsWindow(WindowOf(window)) &&
         ::GetWindowThreadProcessId(WindowOf(window), nullptr) ==
             ::GetCurrentThreadId();
}

}  // namespace krypton_ui
