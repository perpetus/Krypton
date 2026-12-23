// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_CLOSED_ENTRIES_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_CLOSED_ENTRIES_H_

#include <stddef.h>

#include <string>
#include <vector>

#include "base/time/time.h"

namespace sessions {
class TabRestoreService;
namespace tab_restore {
struct Entry;
struct Window;
}  // namespace tab_restore
}  // namespace sessions

namespace krypton_ui {

// The closed tabs and windows for a menu, latest first and at most `limit`.
// Reopening a window and closing it again leaves a copy with the same tabs
// each time; only the latest one is listed.
std::vector<sessions::tab_restore::Entry*> ListClosedEntries(
    const sessions::TabRestoreService& service,
    size_t limit);

// The day `closed` falls on, such as "Today". Empty for an unknown time.
std::u16string ClosedDay(base::Time closed, base::Time midnight_today);

// Names a closed window by the tab it showed and how many it had.
std::u16string ClosedWindowLabel(const sessions::tab_restore::Window& window);

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_CLOSED_ENTRIES_H_
