#ifndef CHROME_BROWSER_KRYPTON_AGENT_PAGE_READER_H_
#define CHROME_BROWSER_KRYPTON_AGENT_PAGE_READER_H_

#include <stddef.h>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/containers/flat_map.h"
#include "base/functional/callback_forward.h"
#include "base/types/expected.h"
#include "base/values.h"
#include "components/optimization_guide/content/browser/page_content_proto_provider.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace content {
class WebContents;
}

namespace krypton_agent {
class PrivacyFilter;

// A choice of a selection list.
struct PageChoice {
  std::string value;
  std::string text;
};

// An element that the agent can use, by its number.
struct PageTarget {
  // Whether this is still the element that the agent read about. What a page
  // changes all the time, such as the position, doesn't count.
  bool SameElement(const PageTarget& other) const;

  std::string document;
  std::string label;
  std::string text;  // What a link or button says.
  GURL link;
  int control_type = 0;
  std::optional<bool> checked;
  bool disabled = false;
  bool in_form = false;
  bool sensitive_field = false;
  bool on_screen = false;
  // Keys write in it.
  bool is_text_field = false;
  // Where a click goes instead: the middle of a table's row can be the gap
  // between two cells. 0 for the element itself.
  int click_node = 0;
  std::vector<PageChoice> choices;
};

enum class HandoffReason { kNone, kSignIn, kVerify, kEnterInformation };
enum class PageReadMode { kActionable, kResearch };

struct ResearchLink {
  GURL url;
  std::string title;
  bool heading = false;
};

struct PagePicture {
  GURL address;
  std::string caption;
};

// One line of a reading. The privacy filter has seen all of its text.
struct OutlineRow {
  std::string role;
  int node = 0;  // The element's number, where the agent can use it.
  std::string label;
  std::string text;
  std::string placeholder;
  std::string value;
  std::string url;
  std::vector<std::string> choices;
  std::optional<bool> checked;
  bool disabled = false;
  bool code = false;
  bool user_content = false;  // Written by other people.
  bool aside = false;         // Navigation, a footer and the like.
  bool on_screen = false;
  int link = -1;  // In the links of a research reading.
};

struct PageOutline {
  PageOutline();
  PageOutline(PageOutline&&);
  PageOutline& operator=(PageOutline&&);
  ~PageOutline();

  // Whether the page shows this text, or has the element with this number.
  bool Contains(const base::Value& condition) const;

  base::flat_map<int, PageTarget> targets;
  std::vector<OutlineRow> rows;
  std::vector<ResearchLink> links;
  std::vector<PagePicture> pictures;
  std::string document;
  std::string source_id;
  size_t hidden = 0;
  // What the part on screen asks of the user.
  HandoffReason handoff = HandoffReason::kNone;
  bool sensitive_page = false;
  bool instruction_like = false;
  bool user_content = false;
  bool truncated = false;
  // The user has scrolled away from the top.
  bool scrolled = false;
  int height = 0;  // Of the whole page, where it's known.
  // The element that keys go to, where the page has the keyboard.
  int focused = 0;
};

inline constexpr size_t kMaxPaintPreviewRecordingBytes = 16 * 1024 * 1024;

void ReadPage(content::WebContents& contents,
              optimization_guide::OnAIPageContentDone done);
PageOutline ExtractOutline(
    const optimization_guide::proto::AnnotatedPageContent& content,
    PrivacyFilter& filter,
    const url::Origin& origin,
    bool categorized_user_content = false,
    PageReadMode mode = PageReadMode::kActionable);
std::string WrapContent(std::string text,
                        const url::Origin& origin,
                        std::string_view tab = {},
                        std::string_view source_id = {});

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_PAGE_READER_H_
