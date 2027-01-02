// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_SYNC_SYNC_PREFS_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_SYNC_SYNC_PREFS_H_

namespace user_prefs {
class PrefRegistrySyncable;
}

namespace krypton_ui {

// What a profile remembers about its sync. None of it syncs itself.
inline constexpr char kSyncEnabledPref[] = "krypton_ui.sync.enabled";
// Where the data is, inside the folder that the user picked.
inline constexpr char kSyncFolderPref[] = "krypton_ui.sync.folder";
// KrSyncItems. Everything unless the user chose otherwise.
inline constexpr char kSyncItemsPref[] = "krypton_ui.sync.items";
inline constexpr char kSyncedAtPref[] = "krypton_ui.sync.synced_at";
// Sync is off, but some of its records may still be on the disk.
inline constexpr char kSyncErasePref[] = "krypton_ui.sync.erase";
// How often what syncs changed, and the last offer taken over. Both only ever
// go up, even after sync was turned off and on again. They are text because a
// preference has no 64-bit numbers.
inline constexpr char kSyncRevisionPref[] = "krypton_ui.sync.revision";
inline constexpr char kSyncAppliedPref[] = "krypton_ui.sync.applied";

void RegisterSyncPrefs(user_prefs::PrefRegistrySyncable& registry);

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_SYNC_SYNC_PREFS_H_
