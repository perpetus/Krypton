// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_SYNC_SYNC_TEXT_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_SYNC_SYNC_TEXT_H_

#include <cstddef>
#include <string_view>

namespace krypton_ui {

// Whether a text that another device wrote is fit for one line on the screen.
[[nodiscard]] bool IsSyncLabel(std::string_view text, size_t max_bytes);

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_SYNC_SYNC_TEXT_H_
