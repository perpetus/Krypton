// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include <utility>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/scoped_observation.h"
#include "chrome/browser/ui/krypton_ui/page_capture_keys.h"
#include "ui/aura/window.h"
#include "ui/aura/window_observer.h"
#include "ui/events/event.h"
#include "ui/events/event_handler.h"

namespace krypton_ui {
namespace {

class AuraKeys final : public PageCaptureKeys,
                       public ui::EventHandler,
                       public aura::WindowObserver {
 public:
  AuraKeys(aura::Window* window, Handler handler)
      : window_(window), handler_(std::move(handler)) {
    window_->AddPreTargetHandler(this);
    observation_.Observe(window_);
  }
  ~AuraKeys() override {
    if (window_) {
      window_->RemovePreTargetHandler(this);
    }
  }

  // ui::EventHandler:
  void OnKeyEvent(ui::KeyEvent* event) override {
    if (event->type() != ui::EventType::kKeyPressed) {
      return;
    }
    // The character event that follows a handled key must not reach the page.
    if (event->is_char()) {
      if (std::exchange(swallow_char_, false)) {
        event->StopPropagation();
      }
      return;
    }
    swallow_char_ = false;
    if (handler_.Run(*event)) {
      swallow_char_ = true;
      event->StopPropagation();
    }
  }

  // aura::WindowObserver:
  void OnWindowDestroying(aura::Window* window) override {
    window_->RemovePreTargetHandler(this);
    observation_.Reset();
    window_ = nullptr;
  }

 private:
  raw_ptr<aura::Window> window_;
  const Handler handler_;
  bool swallow_char_ = false;
  base::ScopedObservation<aura::Window, aura::WindowObserver> observation_{
      this};
};

}  // namespace

// static
std::unique_ptr<PageCaptureKeys> PageCaptureKeys::Create(gfx::NativeView page,
                                                         Handler handler) {
  return std::make_unique<AuraKeys>(page, std::move(handler));
}

}  // namespace krypton_ui
