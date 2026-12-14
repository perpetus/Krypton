// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.
#ifndef CHROME_BROWSER_UI_KRYPTON_UI_WORKSPACE_CONTAINER_PREFS_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_WORKSPACE_CONTAINER_PREFS_H_

#include <string>
#include <string_view>

#include "base/containers/flat_set.h"
#include "krypton_ui/abi/core/types.h"

class PrefService;
namespace user_prefs {
class PrefRegistrySyncable;
}  // namespace user_prefs

namespace krypton_ui {

inline constexpr char kWorkspaceContainersPref[] =
    "krypton_ui.workspace_containers";

void RegisterWorkspaceContainerPrefs(
    user_prefs::PrefRegistrySyncable& registry);
std::string ReadWorkspaceContainer(const PrefService& prefs,
                                   KrSpaceId space,
                                   std::string_view profile);
void WriteWorkspaceContainer(PrefService& prefs,
                             KrSpaceId space,
                             std::string_view profile,
                             std::string_view container);
void ClearWorkspaceContainer(PrefService& prefs, KrSpaceId space);
void PruneWorkspaceContainers(PrefService& prefs,
                              std::string_view profile,
                              const base::flat_set<std::string>& editable_ids);

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_WORKSPACE_CONTAINER_PREFS_H_
