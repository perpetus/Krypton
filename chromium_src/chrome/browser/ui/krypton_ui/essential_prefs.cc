// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.
#include "chrome/browser/ui/krypton_ui/essential_prefs.h"

#include <algorithm>
#include <limits>
#include <utility>

#include "base/strings/string_number_conversions.h"
#include "base/values.h"
#include "components/pref_registry/pref_registry_syncable.h"
#include "components/prefs/pref_service.h"
#include "url/gurl.h"

namespace krypton_ui {
namespace {
uint64_t Parse(const std::string* text) {
  uint64_t id = 0;
  return text && base::StringToUint64(*text, &id) ? id : 0;
}
void Write(PrefService& prefs, const EssentialCatalog& catalog) {
  base::DictValue data;
  data.Set("next_id", base::NumberToString(catalog.next_id));
  base::ListValue items;
  for (const auto& item : catalog.items) {
    base::DictValue value;
    value.Set("id", base::NumberToString(item.id));
    value.Set("url", item.url);
    value.Set("home", item.home);
    if (!item.custom_title.empty()) {
      value.Set("custom_title", item.custom_title);
    }
    items.Append(std::move(value));
  }
  data.Set("items", std::move(items));
  prefs.SetDict(kEssentialsPref, std::move(data));
}
}  // namespace
void RegisterEssentialPrefs(user_prefs::PrefRegistrySyncable* registry) {
  registry->RegisterDictionaryPref(kEssentialsPref);
}
EssentialCatalog ReadEssentials(const PrefService& prefs) {
  EssentialCatalog catalog;
  const auto& data = prefs.GetDict(kEssentialsPref);
  const auto* next_text = data.FindString("next_id");
  if (next_text)
    catalog.next_id = Parse(next_text);
  const auto* items = data.FindList("items");
  if (!items)
    return catalog;
  uint64_t highest = 0;
  for (const auto& value : *items) {
    const auto* row = value.GetIfDict();
    if (!row)
      continue;
    const auto id = Parse(row->FindString("id"));
    highest = std::max(highest, id);
    const auto* url = row->FindString("url");
    if (id && url && GURL(*url).is_valid() &&
        std::ranges::none_of(
            catalog.items, [id](const auto& item) { return item.id == id; })) {
      const auto* title = row->FindString("custom_title");
      const auto* home = row->FindString("home");
      catalog.items.push_back({id, *url, title ? *title : std::string(),
                               home && GURL(*home).is_valid() ? *home : *url});
    }
  }
  if (highest == std::numeric_limits<uint64_t>::max())
    catalog.next_id = 0;
  else if (catalog.next_id)
    catalog.next_id = std::max(catalog.next_id, highest + 1);
  return catalog;
}
std::optional<uint64_t> SaveEssential(PrefService& prefs,
                                      uint64_t id,
                                      std::string url,
                                      std::optional<std::string> custom_title) {
  if (!GURL(url).is_valid())
    return std::nullopt;
  auto catalog = ReadEssentials(prefs);
  if (id) {
    const auto found = std::ranges::find(catalog.items, id, &Essential::id);
    if (found == catalog.items.end())
      return std::nullopt;
    if (found->url == url &&
        (!custom_title || found->custom_title == *custom_title)) {
      return id;
    }
    found->url = std::move(url);
    if (custom_title) {
      found->custom_title = std::move(*custom_title);
    }
  } else {
    id = catalog.next_id;
    if (!id)
      return std::nullopt;
    catalog.next_id = id == std::numeric_limits<uint64_t>::max() ? 0 : id + 1;
    catalog.items.push_back(
        {id, url, std::move(custom_title).value_or(std::string()), url});
  }
  Write(prefs, catalog);
  return id;
}
bool RemoveEssential(PrefService& prefs, uint64_t id) {
  auto catalog = ReadEssentials(prefs);
  if (!std::erase_if(catalog.items,
                     [id](const auto& item) { return item.id == id; }))
    return false;
  Write(prefs, catalog);
  return true;
}
bool ReorderEssentials(PrefService& prefs, std::span<const uint64_t> order) {
  auto catalog = ReadEssentials(prefs);
  if (order.size() != catalog.items.size())
    return false;
  auto reordered = catalog.items;
  for (size_t index = 0; index < order.size(); ++index) {
    const auto found = std::find_if(
        reordered.begin() + index, reordered.end(),
        [&](const Essential& item) { return item.id == order[index]; });
    if (found == reordered.end())
      return false;
    std::rotate(reordered.begin() + index, found, found + 1);
  }
  if (std::equal(
          catalog.items.begin(), catalog.items.end(), reordered.begin(),
          [](const Essential& a, const Essential& b) { return a.id == b.id; }))
    return true;
  catalog.items = std::move(reordered);
  Write(prefs, catalog);
  return true;
}
void ReplaceEssentials(PrefService& prefs, std::vector<Essential> items) {
  auto catalog = ReadEssentials(prefs);
  for (const auto& item : items) {
    if (catalog.next_id && item.id >= catalog.next_id) {
      catalog.next_id =
          item.id == std::numeric_limits<uint64_t>::max() ? 0 : item.id + 1;
    }
  }
  catalog.items = std::move(items);
  Write(prefs, catalog);
}
}  // namespace krypton_ui
