// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/sync/sync_data.h"

#include <algorithm>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <utility>

#include "base/functional/function_ref.h"
#include "base/strings/string_number_conversions.h"
#include "chrome/browser/krypton_agent/history_space.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/krypton_ui/essential_prefs.h"
#include "chrome/browser/ui/krypton_ui/space_profiles.h"
#include "chrome/browser/ui/krypton_ui/sync/sync_settings.h"
#include "chrome/browser/ui/krypton_ui/sync/sync_text.h"
#include "chrome/browser/ui/krypton_ui/workspace_prefs.h"
#include "chrome/browser/ui/krypton_ui/workspace_session.h"
#include "chrome/browser/ui/krypton_ui/workspace_theme_prefs.h"
#include "components/prefs/pref_service.h"
#include "url/gurl.h"

namespace krypton_ui {
namespace {

enum SpaceField : uint32_t {
  kSpaceName = 2,
  kSpaceGlyph = 3,
  kSpaceColor = 4,
  kSpaceTheme = 5,
};
enum EssentialField : uint32_t {
  kEssentialAddress = 2,
  kEssentialTitle = 3,
};

// Far more than anyone has. A device that writes nonsense can't make this one
// slow. What goes beyond that is skipped here and stays in the synced data.
constexpr size_t kMaxItems = 500;
constexpr size_t kMaxNameBytes = 1024;
constexpr size_t kMaxGlyphBytes = 128;
constexpr size_t kMaxThemeBytes = 4096;
constexpr size_t kMaxAddressBytes = 8192;

std::string FieldOr(const SyncItem& item, uint32_t field, std::string other) {
  const auto found = item.fields.find(field);
  return found == item.fields.end() ? std::move(other) : found->second;
}

// Adds the entries of `mine` that `keep` names and `list` lacks. Each goes
// after the one that it follows now.
template <typename T>
void KeepInPlace(std::vector<T>& list,
                 const std::vector<T>& mine,
                 base::FunctionRef<bool(const T&)> keep) {
  auto next = list.begin();
  for (const T& entry : mine) {
    const auto found = std::ranges::find(list, entry.id, &T::id);
    if (found != list.end()) {
      next = found + 1;
    } else if (keep(entry)) {
      next = list.insert(next, entry) + 1;
    }
  }
}

SyncList ReadSpaces(const PrefService& prefs) {
  SyncList list;
  list.next_id = NextWorkspaceId(prefs);
  for (const Workspace& space : ReadWorkspaces(prefs).spaces) {
    SyncItem& item = list.items.emplace_back();
    item.id = space.id;
    item.fields = {{kSpaceName, space.name},
                   {kSpaceGlyph, space.glyph},
                   {kSpaceColor, base::NumberToString(space.color)}};
    if (auto theme = WorkspaceThemeText(prefs, space.id); !theme.empty()) {
      item.fields.emplace(kSpaceTheme, std::move(theme));
    }
  }
  return list;
}

Workspace SpaceFrom(const SyncItem& item, const Workspace& mine) {
  Workspace space = mine;
  space.id = item.id;
  space.name = FieldOr(item, kSpaceName, mine.name);
  space.glyph = FieldOr(item, kSpaceGlyph, mine.glyph);
  if (!IsSyncLabel(space.name, kMaxNameBytes) ||
      !IsSyncLabel(space.glyph, kMaxGlyphBytes) || !NormalizeWorkspace(space)) {
    space.name = mine.name;
    space.glyph = mine.glyph;
  }
  uint32_t color = 0;
  if (base::StringToUint(FieldOr(item, kSpaceColor, {}), &color)) {
    space.color = color;
  }
  return space;
}

bool WriteSpaces(Profile& profile, const SyncList& list) {
  PrefService& prefs = *profile.GetPrefs();
  const std::vector<Workspace> mine = ReadWorkspaces(prefs).spaces;
  const Workspace unnamed{0, "Space", {}, 0, {}};
  std::vector<Workspace> spaces;
  std::map<KrSpaceId, std::string> themes;
  for (const SyncItem& item : list.items) {
    const auto known = std::ranges::find(mine, item.id, &Workspace::id);
    if (known == mine.end() && spaces.size() >= kMaxItems) {
      continue;
    }
    spaces.push_back(SpaceFrom(item, known == mine.end() ? unnamed : *known));
    if (auto theme = FieldOr(item, kSpaceTheme, {});
        theme.size() <= kMaxThemeBytes) {
      themes.emplace(item.id, std::move(theme));
    }
  }
  // Tabs of another profile can't move to this profile's first Space, so their
  // Space has to stay.
  const auto used = SpacesInUse(profile);
  KeepInPlace<Workspace>(spaces, mine, [&](const Workspace& space) {
    return space.id == kDefaultWorkspace ||
           (!space.profile.empty() && used.contains(space.id));
  });
  const auto removed = ReplaceWorkspaces(prefs, std::move(spaces));
  if (!removed) {
    return false;
  }
  ReplaceWorkspaceThemes(prefs, themes);
  for (const KrSpaceId id : *removed) {
    krypton_agent::NotifySpaceRemoved(profile, id);
  }
  return true;
}

bool SyncsEssential(const std::string& address) {
  return GURL(address).SchemeIsHTTPOrHTTPS();
}

SyncList ReadEssentialList(const PrefService& prefs) {
  const EssentialCatalog catalog = ReadEssentials(prefs);
  SyncList list;
  // Zero once there are no more numbers.
  list.next_id =
      catalog.next_id ? catalog.next_id : std::numeric_limits<uint64_t>::max();
  for (const Essential& essential : catalog.items) {
    if (!SyncsEssential(essential.home)) {
      continue;
    }
    SyncItem& item = list.items.emplace_back();
    item.id = essential.id;
    item.fields.emplace(kEssentialAddress, essential.home);
    if (!essential.custom_title.empty()) {
      item.fields.emplace(kEssentialTitle, essential.custom_title);
    }
  }
  return list;
}

void WriteEssentialList(PrefService& prefs, const SyncList& list) {
  const std::vector<Essential> mine = ReadEssentials(prefs).items;
  std::vector<Essential> essentials;
  for (const SyncItem& item : list.items) {
    const auto known = std::ranges::find(mine, item.id, &Essential::id);
    if (known == mine.end() && essentials.size() >= kMaxItems) {
      continue;
    }
    Essential essential = known == mine.end() ? Essential{} : *known;
    essential.id = item.id;
    if (auto home = FieldOr(item, kEssentialAddress, {});
        home.size() <= kMaxAddressBytes && SyncsEssential(home)) {
      essential.home = std::move(home);
    }
    if (essential.home.empty()) {
      continue;
    }
    if (essential.url.empty()) {
      essential.url = essential.home;
    }
    if (auto title = FieldOr(item, kEssentialTitle, {});
        IsSyncLabel(title, kMaxTabTitleBytes)) {
      essential.custom_title = std::move(title);
    }
    essentials.push_back(std::move(essential));
  }
  KeepInPlace<Essential>(essentials, mine, [](const Essential& essential) {
    return !SyncsEssential(essential.home);
  });
  ReplaceEssentials(prefs, std::move(essentials));
}

}  // namespace

SyncList ReadSyncList(const PrefService& prefs, KsKind kind) {
  switch (kind) {
    case KS_SETTINGS:
      return ReadSyncSettings(prefs);
    case KS_SPACES:
      return ReadSpaces(prefs);
    case KS_ESSENTIALS:
      return ReadEssentialList(prefs);
  }
}

std::vector<const char*> SyncListPrefs(KsKind kind) {
  switch (kind) {
    case KS_SETTINGS:
      return SyncSettingsPrefs();
    case KS_SPACES:
      return {kWorkspacesPref, kWorkspaceThemesPref};
    case KS_ESSENTIALS:
      return {kEssentialsPref};
  }
}

bool WriteSyncLists(Profile& profile, const SyncLists& lists) {
  // The only one that can fail goes first.
  if (const auto spaces = lists.find(KS_SPACES);
      spaces != lists.end() && !WriteSpaces(profile, spaces->second)) {
    return false;
  }
  if (const auto settings = lists.find(KS_SETTINGS); settings != lists.end()) {
    WriteSyncSettings(*profile.GetPrefs(), settings->second);
  }
  if (const auto essentials = lists.find(KS_ESSENTIALS);
      essentials != lists.end()) {
    WriteEssentialList(*profile.GetPrefs(), essentials->second);
  }
  return true;
}

}  // namespace krypton_ui
