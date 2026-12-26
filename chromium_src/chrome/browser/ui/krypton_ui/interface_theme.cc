// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/interface_theme.h"

#include <utility>

#include "base/numerics/safe_conversions.h"
#include "base/strings/string_util.h"
#include "base/values.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/pref_service.h"
#include "krypton_ui/abi.h"

namespace krypton_ui {
namespace {

constexpr char kLookKey[] = "look";
constexpr char kThemesKey[] = "themes";

}  // namespace

void RegisterInterfaceThemePref(PrefRegistrySimple& registry) {
  registry.RegisterDictionaryPref(kInterfaceThemePref);
}

std::optional<InterfaceTheme> CopyInterfaceTheme(
    const KrInterfaceTheme* record) {
  if (!record || !KR_HAS_FIELD(record, KrInterfaceTheme, themes) ||
      !base::IsValueInRangeForNumericType<int>(record->look)) {
    return std::nullopt;
  }
  const KrStr themes = record->themes;
  if ((themes.size && !themes.data) ||
      themes.size > KR_INTERFACE_THEMES_MAX_BYTES) {
    return std::nullopt;
  }
  InterfaceTheme theme{.look = static_cast<int>(record->look)};
  if (themes.size) {
    theme.themes.assign(themes.data, themes.size);
  }
  if (!base::IsStringUTF8(theme.themes)) {
    return std::nullopt;
  }
  return theme;
}

InterfaceTheme ReadInterfaceTheme(const PrefService& prefs) {
  const auto& stored = prefs.GetDict(kInterfaceThemePref);
  InterfaceTheme theme;
  if (const auto look = stored.FindInt(kLookKey); look && *look > 0) {
    theme.look = *look;
  }
  if (const auto* themes = stored.FindString(kThemesKey)) {
    theme.themes = *themes;
  }
  return theme;
}

void WriteInterfaceTheme(PrefService& prefs, InterfaceTheme theme) {
  base::DictValue stored;
  stored.Set(kLookKey, theme.look);
  if (!theme.themes.empty()) {
    stored.Set(kThemesKey, std::move(theme.themes));
  }
  prefs.SetDict(kInterfaceThemePref, std::move(stored));
}

}  // namespace krypton_ui
