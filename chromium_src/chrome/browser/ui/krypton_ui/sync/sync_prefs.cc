// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/sync/sync_prefs.h"

#include "base/files/file_path.h"
#include "base/time/time.h"
#include "components/pref_registry/pref_registry_syncable.h"
#include "krypton_ui/abi/sync.h"

namespace krypton_ui {

void RegisterSyncPrefs(user_prefs::PrefRegistrySyncable& registry) {
  registry.RegisterBooleanPref(kSyncEnabledPref, false);
  registry.RegisterFilePathPref(kSyncFolderPref, base::FilePath());
  registry.RegisterIntegerPref(
      kSyncItemsPref, KR_SYNC_SETTINGS | KR_SYNC_SPACES | KR_SYNC_ESSENTIALS);
  registry.RegisterTimePref(kSyncedAtPref, base::Time(),
                            PrefRegistry::LOSSY_PREF);
  registry.RegisterBooleanPref(kSyncErasePref, false);
  registry.RegisterStringPref(kSyncRevisionPref, "1");
  registry.RegisterStringPref(kSyncAppliedPref, "0");
}

}  // namespace krypton_ui
