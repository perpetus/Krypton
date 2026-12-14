// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.
#include "chrome/browser/ui/krypton_ui/workspace_container_prefs.h"

#include <utility>
#include <vector>

#include "base/strings/string_number_conversions.h"
#include "base/values.h"
#include "components/pref_registry/pref_registry_syncable.h"
#include "components/prefs/pref_service.h"

namespace krypton_ui {

void RegisterWorkspaceContainerPrefs(
    user_prefs::PrefRegistrySyncable& registry) {
  registry.RegisterDictionaryPref(kWorkspaceContainersPref);
}

std::string ReadWorkspaceContainer(const PrefService& prefs,
                                   KrSpaceId space,
                                   std::string_view profile) {
  const auto* row = prefs.GetDict(kWorkspaceContainersPref)
                        .FindDict(base::NumberToString(space));
  const auto* stored_profile = row ? row->FindString("profile") : nullptr;
  const auto* id = row ? row->FindString("container") : nullptr;
  return stored_profile && *stored_profile == profile && id ? *id
                                                            : std::string();
}

void WriteWorkspaceContainer(PrefService& prefs,
                             KrSpaceId space,
                             std::string_view profile,
                             std::string_view container) {
  if (container.empty()) {
    ClearWorkspaceContainer(prefs, space);
    return;
  }
  auto defaults = prefs.GetDict(kWorkspaceContainersPref).Clone();
  defaults.Set(
      base::NumberToString(space),
      base::DictValue().Set("profile", profile).Set("container", container));
  prefs.SetDict(kWorkspaceContainersPref, std::move(defaults));
}

void ClearWorkspaceContainer(PrefService& prefs, KrSpaceId space) {
  const auto key = base::NumberToString(space);
  const auto& stored = prefs.GetDict(kWorkspaceContainersPref);
  if (!stored.contains(key)) {
    return;
  }
  auto defaults = stored.Clone();
  defaults.Remove(key);
  prefs.SetDict(kWorkspaceContainersPref, std::move(defaults));
}

void PruneWorkspaceContainers(PrefService& prefs,
                              std::string_view profile,
                              const base::flat_set<std::string>& editable_ids) {
  const auto& stored = prefs.GetDict(kWorkspaceContainersPref);
  std::vector<std::string> removed;
  for (const auto [key, value] : stored) {
    const auto* row = value.GetIfDict();
    const auto* stored_profile = row ? row->FindString("profile") : nullptr;
    const auto* id = row ? row->FindString("container") : nullptr;
    if (stored_profile && *stored_profile == profile &&
        (!id || !editable_ids.contains(*id))) {
      removed.emplace_back(key);
    }
  }
  if (removed.empty()) {
    return;
  }
  auto defaults = stored.Clone();
  for (const auto& key : removed) {
    defaults.Remove(key);
  }
  prefs.SetDict(kWorkspaceContainersPref, std::move(defaults));
}

}  // namespace krypton_ui
