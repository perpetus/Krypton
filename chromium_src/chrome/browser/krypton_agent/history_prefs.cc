#include "chrome/browser/krypton_agent/history_prefs.h"

#include "chrome/browser/krypton_agent/choice_prefs.h"
#include "chrome/browser/krypton_agent/permission_level.h"
#include "components/prefs/pref_registry_simple.h"

namespace krypton_agent {

void RegisterHistoryPrefs(PrefRegistrySimple* registry) {
  registry->RegisterBooleanPref(kHistoryEnabled, true);
  registry->RegisterIntegerPref(kArchiveAfterDays, 7);
  registry->RegisterIntegerPref(kDeleteAfterDays, 30);
  registry->RegisterDictionaryPref(kProviderConsents);
  RegisterPermissionLevel(registry);
  registry->RegisterListPref("krypton.agent.site_allowlist");
  registry->RegisterListPref("krypton.agent.user_content_sites");
  RegisterChoicePrefs(registry);
}

}  // namespace krypton_agent
