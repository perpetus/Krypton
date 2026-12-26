// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#import <AppKit/AppKit.h>

#include <utility>

#include "base/apple/owned_objc.h"
#include "base/functional/callback.h"
#include "chrome/browser/ui/krypton_ui/page_capture_keys.h"
#include "ui/events/event.h"

namespace krypton_ui {
namespace {

class MacKeys final : public PageCaptureKeys {
 public:
  MacKeys(NSWindow* window, Handler handler) {
    NSWindow* __weak weak_window = window;
    monitor_ = [NSEvent
        addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown
                                     handler:^NSEvent*(NSEvent* event) {
                                       if (event.window != weak_window) {
                                         return event;
                                       }
                                       const ui::KeyEvent key{
                                           base::apple::OwnedNSEvent(event)};
                                       return handler.Run(key) ? nil : event;
                                     }];
  }
  ~MacKeys() override { [NSEvent removeMonitor:monitor_]; }

 private:
  id __strong monitor_ = nil;
};

}  // namespace

// static
std::unique_ptr<PageCaptureKeys> PageCaptureKeys::Create(gfx::NativeView page,
                                                         Handler handler) {
  return std::make_unique<MacKeys>(page.GetNativeNSView().window,
                                   std::move(handler));
}

}  // namespace krypton_ui
