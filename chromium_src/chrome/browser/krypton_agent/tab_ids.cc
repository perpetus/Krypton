#include "chrome/browser/krypton_agent/tab_ids.h"

#include <algorithm>

#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"

namespace krypton_agent {
namespace {

template <typename T>
std::string NameOf(std::string_view prefix,
                   std::vector<T>& entries,
                   const T& entry) {
  auto found = std::ranges::find(entries, entry);
  if (found == entries.end()) {
    entries.push_back(entry);
    found = std::prev(entries.end());
  }
  return base::StrCat(
      {prefix, base::NumberToString(found - entries.begin() + 1)});
}

// Models also write a name as the results show it, such as [T3].
template <typename T>
const T* FindName(std::string_view prefix,
                  const std::vector<T>& entries,
                  std::string_view id) {
  id = base::TrimString(id, "[] ", base::TRIM_ALL);
  size_t number = 0;
  return base::StartsWith(id, prefix, base::CompareCase::INSENSITIVE_ASCII) &&
                 base::StringToSizeT(id.substr(prefix.size()), &number) &&
                 number && number <= entries.size()
             ? &entries[number - 1]
             : nullptr;
}

}  // namespace

TabIds::TabIds() = default;
TabIds::~TabIds() = default;

std::string TabIds::ForTab(tabs::TabHandle tab) {
  return NameOf("T", tabs_, tab);
}

tabs::TabHandle TabIds::FindTab(std::string_view id) const {
  const auto* tab = FindName("T", tabs_, id);
  return tab ? *tab : tabs::TabHandle::Null();
}

std::string TabIds::ForCatalog(Kind kind, uint64_t entry) {
  if (!entry) {
    return {};
  }
  return kind == Kind::kSpace ? NameOf("SP", spaces_, entry)
                              : NameOf("F", folders_, entry);
}

std::optional<uint64_t> TabIds::FindCatalog(Kind kind,
                                            std::string_view id) const {
  if (id.empty()) {
    return 0;
  }
  const auto* entry = kind == Kind::kSpace ? FindName("SP", spaces_, id)
                                           : FindName("F", folders_, id);
  return entry ? std::make_optional(*entry) : std::nullopt;
}

}  // namespace krypton_agent
