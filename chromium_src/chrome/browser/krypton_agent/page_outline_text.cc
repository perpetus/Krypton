#include "chrome/browser/krypton_agent/page_outline_text.h"

#include <algorithm>
#include <map>
#include <set>
#include <utility>
#include <vector>

#include "base/i18n/case_conversion.h"
#include "base/json/string_escape.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/krypton_agent/page_reader.h"

namespace krypton_agent {
namespace {

constexpr std::string_view kUserContentStart = "<user_content>\n";
constexpr std::string_view kUserContentEnd = "</user_content>\n";
constexpr size_t kMaxMatches = 12;

void AppendQuoted(std::string_view prefix,
                  std::string_view text,
                  std::string& line) {
  if (!text.empty()) {
    line += prefix;
    // Also escapes "<", so that a page can't write any of the tags here.
    base::EscapeJSONString(text, /*put_in_quotes=*/true, &line);
  }
}

// Collects lines and puts the ones that other people wrote between tags.
class LineWriter {
 public:
  explicit LineWriter(size_t max_bytes) : max_bytes_(max_bytes) {}

  // Returns false when the line no longer fits.
  bool Add(std::string_view line, bool user_content) {
    const size_t needed =
        line.size() + 1 + kUserContentStart.size() + kUserContentEnd.size();
    if (text_.size() + needed > max_bytes_ && !text_.empty()) {
      return false;
    }
    SetUserContent(user_content);
    base::StrAppend(&text_, {line, "\n"});
    return true;
  }

  std::string Take() {
    SetUserContent(false);
    return std::move(text_);
  }

 private:
  void SetUserContent(bool user_content) {
    if (std::exchange(user_content_, user_content) != user_content) {
      text_ += user_content ? kUserContentStart : kUserContentEnd;
    }
  }

  const size_t max_bytes_;
  std::string text_;
  bool user_content_ = false;
};

// Whether the page says enough without its menus and footers.
bool HasMainContent(const PageOutline& page) {
  size_t bytes = 0;
  for (const auto& row : page.rows) {
    if (!row.aside) {
      bytes += row.text.size() + row.label.size() + row.placeholder.size();
      if (bytes > 400) {
        return true;
      }
    }
  }
  return false;
}

std::u16string Folded(std::string_view text) {
  return base::i18n::FoldCase(base::UTF8ToUTF16(text));
}

// Returns false when there is no room for all of them.
bool AddDifference(const std::vector<std::string>& lines,
                   const std::vector<std::string>& other,
                   const std::vector<OutlineRow>& rows,
                   std::string_view sign,
                   LineWriter& writer) {
  std::map<std::string_view, size_t> remaining;
  for (const auto& line : other) {
    ++remaining[line];
  }
  for (size_t index = 0; index < lines.size(); ++index) {
    const auto it = remaining.find(lines[index]);
    if (it != remaining.end() && it->second) {
      --it->second;
    } else if (!writer.Add(base::StrCat({sign, lines[index]}),
                           rows[index].user_content)) {
      return false;
    }
  }
  return true;
}

std::vector<std::string> Lines(const PageOutline& page) {
  std::vector<std::string> lines;
  lines.reserve(page.rows.size());
  for (const auto& row : page.rows) {
    lines.push_back(OutlineLine(row));
  }
  return lines;
}

}  // namespace

std::string OutlineLine(const OutlineRow& row) {
  std::string line;
  if (row.role != "text") {
    line = row.role;
  } else if (row.code) {
    line = "code";
  }
  const auto add = [&line](std::string_view part) {
    if (!line.empty()) {
      line.push_back(' ');
    }
    line += part;
  };
  if (row.node) {
    add(base::StrCat({"[", base::NumberToString(row.node), "]"}));
  }
  AppendQuoted(line.empty() ? "" : " ", row.label, line);
  AppendQuoted(line.empty() ? "" : " ", row.text, line);
  AppendQuoted(" placeholder=", row.placeholder, line);
  AppendQuoted(" value=", row.value, line);
  if (!row.choices.empty()) {
    std::string_view separator = " choices=";
    for (const auto& choice : row.choices) {
      AppendQuoted(separator, choice, line);
      separator = "|";
    }
  }
  if (row.checked) {
    add(*row.checked ? "checked" : "unchecked");
  }
  if (row.disabled) {
    add("disabled");
  }
  if (!row.url.empty()) {
    add(row.url);
  }
  return line;
}

PagePart DescribePage(const PageOutline& page,
                      bool full,
                      size_t start,
                      size_t max_bytes) {
  const bool skip_asides = !full && HasMainContent(page);
  size_t left_out = 0;
  size_t first_on_screen = page.rows.size();
  size_t last_on_screen = 0;
  for (size_t index = 0; index < page.rows.size(); ++index) {
    const auto& row = page.rows[index];
    if (row.aside && skip_asides) {
      ++left_out;
    } else if (row.on_screen && !row.aside) {
      first_on_screen = std::min(first_on_screen, index);
      last_on_screen = index;
    }
  }
  PagePart part;
  LineWriter writer(max_bytes);
  if (!start && left_out) {
    writer.Add(base::StrCat({"(Left out: ", base::NumberToString(left_out),
                             " lines of menus, banners and footers. Use full "
                             "to see them.)"}),
               false);
  }
  for (size_t index = start; index < page.rows.size(); ++index) {
    const auto& row = page.rows[index];
    if (row.aside && skip_asides) {
      continue;
    }
    if (page.scrolled && index == first_on_screen) {
      writer.Add("(The user sees the page from here.)", false);
    }
    if (!writer.Add(OutlineLine(row), row.user_content)) {
      part.next = index;
      break;
    }
    if (page.scrolled && index == last_on_screen && index) {
      writer.Add("(The user sees the page up to here.)", false);
    }
  }
  if (!part.next && page.truncated) {
    writer.Add("(The page is longer than the browser can read.)", false);
  }
  part.text = writer.Take();
  return part;
}

std::string FindOnPage(const PageOutline& page, std::string_view words) {
  std::vector<std::u16string> texts;
  texts.reserve(page.rows.size());
  for (const auto& row : page.rows) {
    texts.push_back(Folded(base::StrCat(
        {row.label, " ", row.text, " ", row.placeholder, " ", row.value})));
  }
  const auto find = [&texts](const std::vector<std::u16string>& needles) {
    std::vector<size_t> matches;
    for (size_t index = 0; index < texts.size(); ++index) {
      if (std::ranges::all_of(needles, [&](const std::u16string& needle) {
            return texts[index].contains(needle);
          })) {
        matches.push_back(index);
      }
    }
    return matches;
  };
  const auto wanted = Folded(words);
  auto matches = find({wanted});
  if (matches.empty()) {
    // The words can stand apart.
    matches = find(base::SplitString(wanted, u" ", base::TRIM_WHITESPACE,
                                     base::SPLIT_WANT_NONEMPTY));
  }
  if (matches.empty()) {
    return "Nothing on this page matches. Try one word, or read_page.";
  }
  LineWriter writer(12 * 1024);
  if (matches.size() > kMaxMatches) {
    writer.Add(base::StrCat({"(", base::NumberToString(matches.size()),
                             " matches, the first ",
                             base::NumberToString(kMaxMatches), " here.)"}),
               false);
    matches.resize(kMaxMatches);
  }
  size_t shown = 0;  // All rows before this one are done.
  for (const size_t match : matches) {
    if (match < shown) {
      continue;
    }
    size_t heading = match;
    while (heading > shown && !page.rows[heading].role.starts_with("heading")) {
      --heading;
    }
    const size_t first = std::max(shown, match ? match - 1 : 0);
    const size_t last = std::min(match + 2, page.rows.size() - 1);
    if (shown) {
      writer.Add("…", false);
    }
    const auto add = [&](size_t index) {
      return writer.Add(OutlineLine(page.rows[index]),
                        page.rows[index].user_content);
    };
    if (heading < first && page.rows[heading].role.starts_with("heading")) {
      add(heading);
    }
    for (size_t index = first; index <= last; ++index) {
      if (!add(index)) {
        return writer.Take();
      }
    }
    shown = last + 1;
  }
  return writer.Take();
}

std::optional<std::string> DescribeOutlineChanges(const PageOutline& before,
                                                  const PageOutline& after,
                                                  size_t max_bytes) {
  const auto old_lines = Lines(before);
  const auto new_lines = Lines(after);
  if (old_lines == new_lines) {
    return "Done. Nothing on the page changed.";
  }
  const std::multiset<std::string_view> known(old_lines.begin(),
                                              old_lines.end());
  const size_t added = std::ranges::count_if(
      new_lines, [&known](const auto& line) { return !known.contains(line); });
  if (added > 20 && added * 2 > new_lines.size()) {
    return std::nullopt;
  }
  LineWriter writer(max_bytes);
  writer.Add("Done. What changed on the page (+ new, - gone):", false);
  if (!AddDifference(new_lines, old_lines, after.rows, "+ ", writer) ||
      !AddDifference(old_lines, new_lines, before.rows, "- ", writer)) {
    return base::StrCat({writer.Take(), "(There is more. Use read_page.)\n"});
  }
  return writer.Take();
}

}  // namespace krypton_agent
