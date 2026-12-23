// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.
#include "chrome/browser/ui/krypton_ui/browser_adapter.h"
#include "krypton_ui/abi.h"

namespace krypton_ui {

bool BrowserAdapter::RunTabCommand(uint32_t command) {
  const auto* api = session_.api();
  return GetLiveWindow() && api &&
         KR_HAS_SLOT(api, KrShellUI, run_tab_command) && api->run_tab_command &&
         api->run_tab_command(api->self, command) == KR_OK;
}

}  // namespace krypton_ui
