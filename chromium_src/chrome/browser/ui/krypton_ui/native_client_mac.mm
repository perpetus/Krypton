// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#import <AppKit/AppKit.h>

#include <cmath>

#include "chrome/browser/ui/krypton_ui/native_client.h"

namespace krypton_ui {

std::optional<NativeClient> ReadNativeClient(const void* window) {
  NSView* view = (__bridge NSView*)window;
  if (!view.window) {
    return std::nullopt;
  }
  const NSSize pixels = [view convertSizeToBacking:view.bounds.size];
  return NativeClient{static_cast<int>(std::lround(pixels.width)),
                      static_cast<int>(std::lround(pixels.height)),
                      static_cast<float>(view.window.backingScaleFactor)};
}

bool IsUsableNativeWindow(const void* window) {
  return window && NSThread.isMainThread;
}

}  // namespace krypton_ui
