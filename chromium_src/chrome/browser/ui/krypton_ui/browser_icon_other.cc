// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/browser_icon.h"

namespace krypton_ui {

base::CallbackListSubscription ObserveBrowserIcon(
    base::RepeatingClosure on_change) {
  return {};
}

uint32_t SelectedBrowserIcon() {
  return 0;
}

void SetBrowserIcon(uint32_t selection) {}

}  // namespace krypton_ui
