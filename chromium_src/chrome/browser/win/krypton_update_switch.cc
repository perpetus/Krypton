// Copyright 2026 Krypton Authors
// Use of this source code is governed by the license in the LICENSE file.
#include "chrome/browser/win/krypton_update_switch.h"

#include <algorithm>
#include <utility>

#include "chrome/browser/browser_process.h"
#include "components/helium_services/pref_names.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/prefs/pref_service.h"

namespace krypton {

AutomaticUpdateSwitch::AutomaticUpdateSwitch(base::RepeatingClosure changed)
    : changed_(std::move(changed)) {
  if (ProfileManager* const manager = g_browser_process->profile_manager()) {
    manager_.Observe(manager);
    for (Profile* const profile : manager->GetLoadedProfiles()) {
      Watch(profile);
    }
  }
}

AutomaticUpdateSwitch::~AutomaticUpdateSwitch() = default;

bool AutomaticUpdateSwitch::IsOn() const {
  return std::ranges::all_of(settings_, [](const auto& entry) {
    return entry.first->GetPrefs()->GetBoolean(
        prefs::kHeliumUpdateFetchingEnabled);
  });
}

void AutomaticUpdateSwitch::OnProfileAdded(Profile* profile) {
  Watch(profile);
  changed_.Run();
}

void AutomaticUpdateSwitch::OnProfileManagerDestroying() {
  manager_.Reset();
}

void AutomaticUpdateSwitch::OnProfileWillBeDestroyed(Profile* profile) {
  settings_.erase(profile);
  profiles_.RemoveObservation(profile);
}

void AutomaticUpdateSwitch::Watch(Profile* profile) {
  if (!profile->IsRegularProfile() || settings_.contains(profile)) {
    return;
  }
  auto registrar = std::make_unique<PrefChangeRegistrar>();
  registrar->Init(profile->GetPrefs());
  registrar->Add(prefs::kHeliumUpdateFetchingEnabled, changed_);
  settings_.emplace(profile, std::move(registrar));
  profiles_.AddObservation(profile);
}

}  // namespace krypton
