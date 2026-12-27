// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/browser_adapter.h"
#include "chrome/browser/ui/krypton_ui/interface_keyboard.h"
#include "chrome/browser/ui/krypton_ui/linux_parent.h"
#include "chrome/browser/ui/krypton_ui/native_backdrop.h"
#include "chrome/browser/ui/krypton_ui/space_hosts.h"
#include "krypton_ui/abi/host.h"

namespace krypton_ui {

void BrowserAdapter::BindLinuxWindow(KrBrowser& host) {
  host.request_linux_parent_commit = [](void* self,
                                        uint64_t generation) noexcept {
    if (auto* parent =
            static_cast<BrowserAdapter*>(self)->session_.linux_parent()) {
      parent->RequestCommit(generation);
    }
  };
  host.linux_keyboard_changed = [](void* self, uint64_t generation,
                                   uint32_t flags) noexcept {
    auto& owner = *static_cast<BrowserAdapter*>(self);
    if (auto* parent = owner.session_.linux_parent()) {
      parent->SetKeyboard(generation, flags);
    }
    if (owner.interface_keyboard_) {
      owner.interface_keyboard_->OnModuleKeyboardChanged();
    }
  };
}

float BrowserAdapter::WindowCornerRadius() const {
  const auto* presenter = space_hosts_ ? space_hosts_->presented() : nullptr;
  return (presenter ? presenter : this)->backdrop_->window_corner_radius();
}

}  // namespace krypton_ui
