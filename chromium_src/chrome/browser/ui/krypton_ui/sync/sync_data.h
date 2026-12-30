// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_SYNC_SYNC_DATA_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_SYNC_SYNC_DATA_H_

#include <vector>

#include "chrome/browser/ui/krypton_ui/sync/sync_types.h"

class PrefService;
class Profile;

namespace krypton_ui {

// A profile's settings, Spaces and Essentials as the lists that sync. Tabs, a
// Space's profile and container, and the page that an Essential shows stay on
// this device.

[[nodiscard]] SyncList ReadSyncList(const PrefService& prefs, KsKind kind);
// The preferences behind it.
[[nodiscard]] std::vector<const char*> SyncListPrefs(KsKind kind);

// Makes the profile have what is in `lists`. What this browser can't use, it
// skips, and what only this device can have, it keeps. False, with nothing
// changed, if a new Space has a number that this browser gave away meanwhile.
[[nodiscard]] bool WriteSyncLists(Profile& profile, const SyncLists& lists);

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_SYNC_SYNC_DATA_H_
