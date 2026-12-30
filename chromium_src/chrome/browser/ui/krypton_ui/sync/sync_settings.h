// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_SYNC_SYNC_SETTINGS_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_SYNC_SYNC_SETTINGS_H_

#include <vector>

#include "chrome/browser/ui/krypton_ui/sync/sync_types.h"

class PrefService;

namespace krypton_ui {

// The settings that sync: one item for all devices, and one for those with this
// device's system. What each number means is fixed for good in the sync
// format's catalog.

[[nodiscard]] SyncList ReadSyncSettings(const PrefService& prefs);
// Skips every value that this browser couldn't have written itself.
void WriteSyncSettings(PrefService& prefs, const SyncList& settings);
// The preferences behind them.
[[nodiscard]] std::vector<const char*> SyncSettingsPrefs();

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_SYNC_SYNC_SETTINGS_H_
