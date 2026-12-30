// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_BANG_SUGGESTIONS_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_BANG_SUGGESTIONS_H_

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

class TemplateURLService;

namespace krypton_ui {
struct CommandBarEntry;
class SiteIcons;

// The first word of a text that starts with "!", and the other words.
struct TypedBang {
  // Lower case, with the "!".
  std::u16string keyword;
  std::u16string words;
  // Nothing follows it, not even a space: it may still be typed.
  bool at_end = false;
};
std::optional<TypedBang> FindBang(std::u16string_view text);

// Rows for the sites that a bang of which `typed` ("!wi") is the start
// searches, best first and one per site. "!" alone gives well-known sites.
std::vector<CommandBarEntry> SuggestBangs(const TemplateURLService& engines,
                                          std::u16string_view typed,
                                          size_t limit,
                                          SiteIcons& icons);

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_BANG_SUGGESTIONS_H_
