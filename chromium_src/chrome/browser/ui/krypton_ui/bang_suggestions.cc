// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/bang_suggestions.h"

#include <algorithm>
#include <tuple>
#include <utility>

#include "base/memory/raw_ptr.h"
#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/ui/krypton_ui/command_bar_entry.h"
#include "chrome/browser/ui/krypton_ui/site_icons.h"
#include "components/search_engines/template_url_bang.h"
#include "components/search_engines/template_url_service.h"
#include "url/gurl.h"

namespace krypton_ui {
namespace {

// The bangs that "!" alone offers, and that go before longer lists of matches.
// The bundled list has no order of its own.
constexpr std::string_view kWellKnown[] = {
    "g",  "w",    "yt",     "gmap", "r",  "a",  "gh",  "imdb",   "gi",
    "so", "ebay", "reddit", "x",    "wt", "wa", "osm", "steam",  "spotify",
    "nf", "etsy", "npm",    "mdn",  "gn", "gt", "ddg", "crates", "pypi"};

// Lower goes first.
enum class Fit { kExact, kWellKnown, kKeyword, kName };

struct Candidate {
  Fit fit;
  // The place among the well-known bangs, otherwise the length.
  size_t order;
  std::u16string_view keyword;
  raw_ptr<const Bangs::Bang> bang;
};

size_t WellKnownPlace(std::string_view trigger) {
  return static_cast<size_t>(std::ranges::find(kWellKnown, trigger) -
                             std::begin(kWellKnown));
}

}  // namespace

std::optional<TypedBang> FindBang(std::u16string_view text) {
  size_t start = 0;
  while (true) {
    start = text.find(u'!', start);
    if (start == std::u16string_view::npos) {
      return std::nullopt;
    }
    if (start == 0 || base::IsUnicodeWhitespace(text[start - 1])) {
      break;
    }
    ++start;
  }
  const size_t end =
      std::min(text.find_first_of(base::kWhitespaceUTF16, start), text.size());
  const auto before =
      base::TrimWhitespace(text.substr(0, start), base::TRIM_ALL);
  const auto after = base::TrimWhitespace(text.substr(end), base::TRIM_ALL);
  return TypedBang{
      .keyword = base::ToLowerASCII(text.substr(start, end - start)),
      .words = before.empty() || after.empty()
                   ? std::u16string(before.empty() ? after : before)
                   : base::StrCat({before, u" ", after}),
      .at_end = end == text.size()};
}

std::vector<CommandBarEntry> SuggestBangs(const TemplateURLService& engines,
                                          std::u16string_view typed,
                                          size_t limit,
                                          SiteIcons& icons) {
  const std::string trigger = base::UTF16ToUTF8(typed.substr(1));
  std::vector<Candidate> found;
  engines.ForEachBang(
      [&](const std::u16string& keyword, const Bangs::Bang& bang) {
        const size_t place = WellKnownPlace(bang.bang);
        const bool well_known = place != std::size(kWellKnown);
        if (trigger.empty() && !well_known) {
          return;
        }
        const bool by_keyword = keyword.starts_with(typed);
        // One letter starts too many names.
        if (!by_keyword &&
            (trigger.size() < 2 ||
             !base::StartsWith(bang.name, trigger,
                               base::CompareCase::INSENSITIVE_ASCII))) {
          return;
        }
        const bool exact = keyword.size() == typed.size() && by_keyword;
        found.push_back({.fit = exact        ? Fit::kExact
                                : well_known ? Fit::kWellKnown
                                : by_keyword ? Fit::kKeyword
                                             : Fit::kName,
                         .order = well_known   ? place
                                  : by_keyword ? keyword.size()
                                               : bang.name.size(),
                         .keyword = keyword,
                         .bang = &bang});
      });
  std::ranges::sort(found, {}, [](const Candidate& candidate) {
    return std::tuple(candidate.fit, candidate.order, candidate.keyword);
  });

  std::vector<CommandBarEntry> rows;
  std::vector<std::string_view> addresses;
  for (const Candidate& candidate : found) {
    if (rows.size() == limit) {
      break;
    }
    const auto& bang = *candidate.bang;
    // Many sites have more than one bang.
    if (std::ranges::contains(addresses, bang.template_url)) {
      continue;
    }
    addresses.push_back(bang.template_url);
    CommandBarEntry row;
    row.kind = KR_SUGGESTION_BANG;
    row.title = bang.name;
    row.description = base::UTF16ToUTF8(candidate.keyword);
    row.icon = icons.Find(GURL(bang.template_url));
    row.keyword = std::u16string(candidate.keyword);
    rows.push_back(std::move(row));
  }
  return rows;
}

}  // namespace krypton_ui
