#ifndef CHROME_BROWSER_KRYPTON_AGENT_PAGE_OUTLINE_TEXT_H_
#define CHROME_BROWSER_KRYPTON_AGENT_PAGE_OUTLINE_TEXT_H_

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace krypton_agent {

struct OutlineRow;
struct PageOutline;

// A part of a page as text. `next` is the row to go on with, 0 at the end.
struct PagePart {
  std::string text;
  size_t next = 0;
};

std::string OutlineLine(const OutlineRow& row);

// The page from the row `start` on. Menus, banners and footers are left out
// unless `full` asks for them or the page has little else.
PagePart DescribePage(const PageOutline& page,
                      bool full,
                      size_t start,
                      size_t max_bytes);

// The places that contain the words, each with its heading and neighbours.
std::string FindOnPage(const PageOutline& page, std::string_view words);

// What an action changed. Nothing when most of the page is new, which is
// shorter to read from its start.
std::optional<std::string> DescribeOutlineChanges(const PageOutline& before,
                                                  const PageOutline& after,
                                                  size_t max_bytes);

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_PAGE_OUTLINE_TEXT_H_
