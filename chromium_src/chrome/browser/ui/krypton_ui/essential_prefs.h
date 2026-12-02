// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.
#ifndef CHROME_BROWSER_UI_KRYPTON_UI_ESSENTIAL_PREFS_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_ESSENTIAL_PREFS_H_

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

class PrefService;
namespace user_prefs {
class PrefRegistrySyncable;
}
namespace krypton_ui {
inline constexpr char kEssentialsPref[] = "krypton_ui.essentials";
struct Essential {
  uint64_t id = 0;
  std::string url;
  std::string custom_title;
};
struct EssentialCatalog {
  uint64_t next_id = 1;
  std::vector<Essential> items;
};
void RegisterEssentialPrefs(user_prefs::PrefRegistrySyncable* registry);
EssentialCatalog ReadEssentials(const PrefService& prefs);
std::optional<uint64_t> SaveEssential(
    PrefService& prefs,
    uint64_t id,
    std::string url,
    std::optional<std::string> custom_title = std::nullopt);
bool RemoveEssential(PrefService& prefs, uint64_t id);
bool ReorderEssentials(PrefService& prefs, std::span<const uint64_t> order);
}  // namespace krypton_ui
#endif
