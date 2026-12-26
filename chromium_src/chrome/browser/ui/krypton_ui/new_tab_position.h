// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.
#ifndef CHROME_BROWSER_UI_KRYPTON_UI_NEW_TAB_POSITION_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_NEW_TAB_POSITION_H_

#include <optional>

struct NavigateParams;

namespace krypton_ui {

// Where a tab that no page opened belongs in a vertical tab list, or nullopt
// to leave the position to the tab strip.
[[nodiscard]] std::optional<int> GetNewTabIndex(const NavigateParams& params);

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_NEW_TAB_POSITION_H_
