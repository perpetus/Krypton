#ifndef CHROME_BROWSER_KRYPTON_AGENT_SOURCE_RECORDS_H_
#define CHROME_BROWSER_KRYPTON_AGENT_SOURCE_RECORDS_H_

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "base/containers/flat_map.h"
#include "url/gurl.h"

namespace content {
class WebContents;
}

namespace krypton_agent {

// A page that the chat read. In a step it can also be one that a search found,
// which has the ID of its link instead.
struct SourceCitation {
  std::string id;
  GURL destination;
  std::string title;
  std::string site;
  std::string display_url;
  std::vector<uint8_t> favicon_png;
  bool cited = false;
};

std::string SourceSite(const GURL& url);
std::string SourceDisplayUrl(const GURL& url);

class SourceRecords {
 public:
  SourceRecords();
  ~SourceRecords();
  SourceRecords(const SourceRecords&) = delete;
  SourceRecords& operator=(const SourceRecords&) = delete;

  void StartTurn();
  // `favicon_png` is for a page without a tab, which has no icon of its own.
  std::string Record(content::WebContents& contents,
                     std::vector<uint8_t> favicon_png = {});
  void Reuse(std::string_view id);
  const SourceCitation* Find(std::string_view id) const;
  std::vector<SourceCitation> ForAnswer(std::string_view answer) const;

 private:
  base::flat_map<std::string, SourceCitation> entries_;
  std::vector<std::string> current_turn_;
};

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_SOURCE_RECORDS_H_
