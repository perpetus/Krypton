// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_BROWSER_ICON_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_BROWSER_ICON_H_

#include <stdint.h>

#include "base/callback_list.h"

namespace krypton_ui {

// The icon the user picked for the browser. Only Windows can change it: on the
// other systems the choice stays the ordinary icon, number 0.
base::CallbackListSubscription ObserveBrowserIcon(
    base::RepeatingClosure on_change);
uint32_t SelectedBrowserIcon();
void SetBrowserIcon(uint32_t selection);

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_BROWSER_ICON_H_
