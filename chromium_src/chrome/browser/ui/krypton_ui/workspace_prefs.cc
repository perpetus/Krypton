// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.
#include "chrome/browser/ui/krypton_ui/workspace_prefs.h"

#include <algorithm>
#include <limits>
#include <utility>

#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/values.h"
#include "chrome/browser/ui/krypton_ui/folder_prefs.h"
#include "chrome/browser/ui/krypton_ui/inbox_prefs.h"
#include "chrome/browser/ui/krypton_ui/local_model_prefs.h"
#include "chrome/browser/ui/krypton_ui/site_customization.h"
#include "chrome/browser/ui/krypton_ui/tab_archive_prefs.h"
#include "chrome/browser/ui/krypton_ui/workspace_container_prefs.h"
#include "chrome/browser/ui/krypton_ui/workspace_theme_prefs.h"
#include "components/pref_registry/pref_registry_syncable.h"
#include "components/prefs/pref_service.h"

namespace krypton_ui {
namespace {
KrSpaceId ReadId(const std::string* text) {
  uint64_t id = 0;
  return text && base::StringToUint64(*text, &id) ? id : 0;
}
bool ValidText(std::string_view text) {
  return text.find('\0') == std::string_view::npos && base::IsStringUTF8(text);
}
KrSpaceId& NextDraftId() {
  // Catalog mutations run on the UI thread. Keep abandoned draft IDs from
  // being reused while a queued edit could still refer to one.
  static KrSpaceId next_draft_id = 2;
  return next_draft_id;
}
void Write(PrefService& prefs, const WorkspaceCatalog& catalog) {
  base::DictValue data;
  data.Set("version", 1);
  data.Set("next_id", base::NumberToString(catalog.next_id));
  base::ListValue spaces;
  for (const auto& space : catalog.spaces) {
    base::DictValue row;
    row.Set("id", base::NumberToString(space.id));
    row.Set("name", space.name);
    row.Set("glyph", space.glyph);
    row.Set("color", base::NumberToString(space.color));
    spaces.Append(std::move(row));
  }
  data.Set("spaces", std::move(spaces));
  prefs.SetDict(kWorkspacesPref, std::move(data));
}
void ReadProfiles(const PrefService& prefs, WorkspaceCatalog& catalog) {
  const auto& profiles = prefs.GetDict(kWorkspaceProfilesPref);
  for (auto& space : catalog.spaces) {
    const auto* value = profiles.Find(base::NumberToString(space.id));
    if (!value || space.id == kDefaultWorkspace)
      continue;
    const auto* row = value->GetIfDict();
    const auto* name = row ? row->FindString("profile") : nullptr;
    space.profile = name && ValidProfileBaseName(*name)
                        ? *name
                        : std::string(kDamagedWorkspaceProfile);
  }
}
// Drops what other preferences keep for a removed Space.
void ForgetWorkspace(PrefService& prefs, KrSpaceId id) {
  RemoveWorkspaceTheme(prefs, id);
  ClearWorkspaceContainer(prefs, id);
  // Ids are never reused, but a removed Space keeps no profile mapping.
  if (const auto key = base::NumberToString(id);
      prefs.GetDict(kWorkspaceProfilesPref).contains(key)) {
    auto profiles = prefs.GetDict(kWorkspaceProfilesPref).Clone();
    profiles.Remove(key);
    prefs.SetDict(kWorkspaceProfilesPref, std::move(profiles));
  }
}
}  // namespace

bool WorkspaceCatalog::Contains(KrSpaceId id) const {
  return std::ranges::any_of(
      spaces, [id](const auto& space) { return space.id == id; });
}
void RegisterWorkspacePrefs(user_prefs::PrefRegistrySyncable* registry) {
  registry->RegisterStringPref(kVoicePackPref, "");
  registry->RegisterBooleanPref(kVoiceLocalNoticePref, false);
  registry->RegisterBooleanPref(kTranslationLocalNoticePref, false);
  registry->RegisterDictionaryPref(kWorkspacesPref);
  registry->RegisterIntegerPref(kArchiveInactiveTabsPref, 0);
  RegisterInboxPrefs(*registry);
  registry->RegisterDictionaryPref(kWorkspaceProfilesPref);
  RegisterWorkspaceContainerPrefs(*registry);
  RegisterSiteCustomizationPrefs(registry);
  registry->RegisterStringPref(kLastWorkspacePref, "1");
  RegisterWorkspaceThemePrefs(registry);
  RegisterFolderPrefs(registry);
}
WorkspaceCatalog ReadWorkspaces(const PrefService& prefs) {
  WorkspaceCatalog catalog;
  const auto& data = prefs.GetDict(kWorkspacesPref);
  if (data.FindInt("version").value_or(1) != 1)
    return WorkspaceCatalog{{{kDefaultWorkspace, "Default", {}, 0}}};
  catalog.next_id = std::max(KrSpaceId{2}, ReadId(data.FindString("next_id")));
  if (const auto* rows = data.FindList("spaces")) {
    for (const auto& row : *rows) {
      const auto* value = row.GetIfDict();
      if (!value)
        continue;
      const auto id = ReadId(value->FindString("id"));
      if (!id || id == std::numeric_limits<KrSpaceId>::max())
        continue;
      // Even a damaged label must not let a future workspace reuse this id
      // and acquire tabs restored from the old workspace.
      catalog.next_id = std::max(catalog.next_id, id + 1);
      const auto* name = value->FindString("name");
      const auto* glyph = value->FindString("glyph");
      if (!name || !ValidText(*name) || !glyph || !ValidText(*glyph))
        continue;
      std::string trimmed;
      base::TrimWhitespaceASCII(*name, base::TRIM_ALL, &trimmed);
      if (trimmed.empty())
        continue;
      uint32_t color = 0;
      if (const auto* text = value->FindString("color");
          text && !base::StringToUint(*text, &color))
        color = 0;
      Workspace space{id, std::move(trimmed), *glyph, color};
      if (!catalog.Contains(id)) {
        catalog.spaces.push_back(std::move(space));
      }
    }
  }
  if (!catalog.Contains(kDefaultWorkspace)) {
    catalog.spaces.insert(catalog.spaces.begin(),
                          Workspace{kDefaultWorkspace, "Default", {}, 0});
  }
  ReadProfiles(prefs, catalog);
  return catalog;
}
bool NormalizeWorkspace(Workspace& value) {
  if (!ValidText(value.name) || !ValidText(value.glyph)) {
    return false;
  }
  base::TrimWhitespaceASCII(value.name, base::TRIM_ALL, &value.name);
  return !value.name.empty();
}

KrSpaceId ReserveWorkspaceDraftId(const WorkspaceCatalog& catalog) {
  auto& next = NextDraftId();
  next = std::max(next, catalog.next_id);
  if (next == std::numeric_limits<KrSpaceId>::max()) {
    return 0;
  }
  return next++;
}

bool SaveWorkspaceDraft(PrefService& prefs, Workspace value) {
  if (value.id <= kDefaultWorkspace || value.id >= NextDraftId() ||
      !NormalizeWorkspace(value)) {
    return false;
  }
  auto catalog = ReadWorkspaces(prefs);
  if (catalog.Contains(value.id)) {
    return false;
  }
  catalog.next_id = std::max(catalog.next_id, value.id + 1);
  catalog.spaces.push_back(std::move(value));
  Write(prefs, catalog);
  return true;
}

std::optional<KrSpaceId> SaveWorkspace(PrefService& prefs, Workspace value) {
  if (!NormalizeWorkspace(value)) {
    return std::nullopt;
  }
  auto catalog = ReadWorkspaces(prefs);
  if (!value.id) {
    catalog.next_id = std::max(catalog.next_id, NextDraftId());
    if (catalog.next_id == std::numeric_limits<KrSpaceId>::max())
      return std::nullopt;
    value.id = catalog.next_id++;
    catalog.spaces.push_back(value);
  } else {
    const auto found =
        std::ranges::find(catalog.spaces, value.id, &Workspace::id);
    if (found == catalog.spaces.end())
      return std::nullopt;
    *found = value;
  }
  Write(prefs, catalog);
  return value.id;
}
bool ReorderWorkspace(PrefService& prefs, KrSpaceId id, size_t to_index) {
  auto catalog = ReadWorkspaces(prefs);
  const auto from = std::ranges::find(catalog.spaces, id, &Workspace::id);
  if (from == catalog.spaces.end() || to_index >= catalog.spaces.size()) {
    return false;
  }
  const auto to = catalog.spaces.begin() + to_index;
  if (from < to) {
    std::rotate(from, from + 1, to + 1);
  } else if (from > to) {
    std::rotate(to, from, from + 1);
  } else {
    return true;
  }
  Write(prefs, catalog);
  return true;
}

bool RemoveWorkspace(PrefService& prefs, KrSpaceId id) {
  auto catalog = ReadWorkspaces(prefs);
  if (id == kDefaultWorkspace || !catalog.Contains(id))
    return false;
  std::erase_if(catalog.spaces,
                [id](const auto& space) { return space.id == id; });
  Write(prefs, catalog);
  ForgetWorkspace(prefs, id);
  return true;
}
KrSpaceId NextWorkspaceId(const PrefService& prefs) {
  return std::max(ReadWorkspaces(prefs).next_id, NextDraftId());
}
std::optional<std::vector<KrSpaceId>> ReplaceWorkspaces(
    PrefService& prefs,
    std::vector<Workspace> spaces) {
  auto catalog = ReadWorkspaces(prefs);
  const auto next_id = NextWorkspaceId(prefs);
  WorkspaceCatalog changed{{}, next_id};
  for (auto& space : spaces) {
    if (!space.id || space.id == std::numeric_limits<KrSpaceId>::max() ||
        changed.Contains(space.id) || !NormalizeWorkspace(space) ||
        (space.id >= next_id) == catalog.Contains(space.id)) {
      return std::nullopt;
    }
    changed.next_id = std::max(changed.next_id, space.id + 1);
    changed.spaces.push_back(std::move(space));
  }
  if (!changed.Contains(kDefaultWorkspace)) {
    return std::nullopt;
  }
  std::vector<KrSpaceId> removed;
  for (const auto& space : catalog.spaces) {
    if (!changed.Contains(space.id)) {
      removed.push_back(space.id);
    }
  }
  Write(prefs, changed);
  for (const auto id : removed) {
    ForgetWorkspace(prefs, id);
  }
  return removed;
}
KrSpaceId LastWorkspace(const PrefService& prefs,
                        const WorkspaceCatalog& catalog) {
  const auto id = ReadId(&prefs.GetString(kLastWorkspacePref));
  return catalog.Contains(id) ? id : kDefaultWorkspace;
}
void RememberWorkspace(PrefService& prefs, KrSpaceId id) {
  prefs.SetString(kLastWorkspacePref, base::NumberToString(id));
}
bool ValidProfileBaseName(std::string_view name) {
  // Windows drops trailing dots and spaces, so those names would alias.
  return !name.empty() && name.size() <= 255 && name != "." && name != ".." &&
         base::IsStringUTF8(name) && !base::IsAsciiWhitespace(name.front()) &&
         !base::IsAsciiWhitespace(name.back()) && name.back() != '.' &&
         std::ranges::none_of(name, [](char c) {
           return static_cast<unsigned char>(c) < 0x20 || c == '/' ||
                  c == '\\' || c == ':';
         });
}
bool SetWorkspaceProfile(PrefService& prefs,
                         KrSpaceId id,
                         std::string_view profile) {
  const auto catalog = ReadWorkspaces(prefs);
  const auto current = std::ranges::find(catalog.spaces, id, &Workspace::id);
  if (id == kDefaultWorkspace || current == catalog.spaces.end() ||
      (!profile.empty() && !ValidProfileBaseName(profile))) {
    return false;
  }
  auto profiles = prefs.GetDict(kWorkspaceProfilesPref).Clone();
  if (profile.empty()) {
    profiles.Remove(base::NumberToString(id));
  } else {
    profiles.Set(base::NumberToString(id),
                 base::DictValue().Set("profile", profile));
  }
  prefs.SetDict(kWorkspaceProfilesPref, std::move(profiles));
  if (current->profile != profile) {
    ClearWorkspaceContainer(prefs, id);
  }
  return true;
}
}  // namespace krypton_ui
