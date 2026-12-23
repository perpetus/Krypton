// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.
#include "chrome/browser/ui/krypton_ui/inbox_prefs.h"

#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/pref_service.h"

namespace krypton_ui {

void RegisterInboxPrefs(PrefRegistrySimple& registry) {
  registry.RegisterBooleanPref(kInboxPreviewsEnabledPref, true);
  registry.RegisterBooleanPref(kInboxPreviewsPromptedPref, false);
  registry.RegisterDictionaryPref(kInboxAccountsPref);
}

bool InboxPreviewsOffered(const PrefService& prefs) {
  return prefs.GetBoolean(kInboxPreviewsEnabledPref);
}

bool InboxPreviewsActive(const PrefService& prefs) {
  return InboxPreviewsOffered(prefs) &&
         prefs.GetBoolean(kInboxPreviewsPromptedPref);
}

void SetInboxPreviewsActive(PrefService& prefs, bool active) {
  prefs.SetBoolean(kInboxPreviewsEnabledPref, active);
  prefs.SetBoolean(kInboxPreviewsPromptedPref, true);
}

}  // namespace krypton_ui
