// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include <optional>
#include <tuple>
#include <utility>

#include "base/functional/bind.h"
#include "chrome/browser/ui/krypton_ui/browser_adapter.h"
#include "chrome/browser/ui/krypton_ui/interface_theme.h"
#include "krypton_ui/abi.h"

namespace krypton_ui {

void BrowserAdapter::BindInterfaceTheme(KrBrowser& host) {
  host.set_interface_theme = [](void* self,
                                const KrInterfaceTheme* record) noexcept {
    auto theme = CopyInterfaceTheme(record);
    if (!theme) {
      return KR_ERR_INVALID_ARGUMENT;
    }
    auto& owner = *static_cast<BrowserAdapter*>(self);
    return owner.session_.Defer(base::BindOnce(
               [](base::WeakPtr<BrowserAdapter> owner, InterfaceTheme theme) {
                 if (owner && !owner->closed_) {
                   WriteInterfaceTheme(owner->WindowPrefs(), std::move(theme));
                 }
               },
               owner.weak_factory_.GetWeakPtr(), std::move(*theme)))
               ? KR_OK
               : KR_ERR_PLATFORM;
  };
}

void BrowserAdapter::PublishInterfaceTheme() {
  const auto* api = session_.api();
  if (!api || closed_ || !KR_HAS_SLOT(api, KrShellUI, set_interface_theme) ||
      !api->set_interface_theme) {
    return;
  }
  const auto theme = ReadInterfaceTheme(WindowPrefs());
  const KrInterfaceTheme record{sizeof(record),
                                static_cast<uint32_t>(theme.look),
                                0,
                                {theme.themes.data(), theme.themes.size()}};
  std::ignore = api->set_interface_theme(api->self, &record);
}

}  // namespace krypton_ui
