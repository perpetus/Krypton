// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/browser_adapter.h"

#include <algorithm>
#include <vector>

#include "chrome/browser/ui/krypton_ui/interface_keyboard.h"
#include "chrome/browser/ui/krypton_ui/linux_parent.h"
#include "chrome/browser/ui/krypton_ui/native_backdrop.h"
#include "chrome/browser/ui/krypton_ui/space_hosts.h"
#include "krypton_ui/abi/host.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/rect_f.h"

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
  // The module moves the window from its own surfaces. The bare strips beside
  // them belong to the browser's surface, which has to do the same.
  host.set_drag_regions = [](void* self, const KrRect* regions,
                             size_t count) noexcept {
    auto& kept = static_cast<BrowserAdapter*>(self)->drag_regions_;
    kept.clear();
    if (!regions) {
      return;
    }
    // The contract lends `count` rects for the length of the call.
    for (const auto& region : std::vector<KrRect>(regions, regions + count)) {
      kept.emplace_back(region.x, region.y, region.width, region.height);
    }
  };
}

float BrowserAdapter::WindowCornerRadius() const {
  const auto* presenter = space_hosts_ ? space_hosts_->presented() : nullptr;
  return (presenter ? presenter : this)->backdrop_->window_corner_radius();
}

bool BrowserAdapter::MovesWindowAt(const gfx::PointF& client_point) const {
  const auto* presenter = space_hosts_ ? space_hosts_->presented() : nullptr;
  return std::ranges::any_of(
      (presenter ? presenter : this)->drag_regions_,
      [&](const auto& region) { return region.Contains(client_point); });
}

}  // namespace krypton_ui
