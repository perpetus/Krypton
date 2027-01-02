#ifndef CHROME_BROWSER_KRYPTON_AGENT_TAB_IDS_H_
#define CHROME_BROWSER_KRYPTON_AGENT_TAB_IDS_H_

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "components/tabs/public/tab_interface.h"

namespace krypton_agent {

// Short names for what a chat can point at: T3 for a tab, SP2 for a Space, F1
// for a folder. They hold for the whole chat and are never given out twice. S2
// is the second source of an answer.
class TabIds {
 public:
  enum class Kind { kSpace, kFolder };

  TabIds();
  ~TabIds();
  TabIds(const TabIds&) = delete;
  TabIds& operator=(const TabIds&) = delete;

  std::string ForTab(tabs::TabHandle tab);
  // A null handle for a name that nobody has.
  tabs::TabHandle FindTab(std::string_view id) const;

  // Empty for 0, which stands for none.
  std::string ForCatalog(Kind kind, uint64_t entry);
  // 0 for an empty name, and nothing for an unknown one.
  std::optional<uint64_t> FindCatalog(Kind kind, std::string_view id) const;

 private:
  std::vector<tabs::TabHandle> tabs_;
  std::vector<uint64_t> spaces_;
  std::vector<uint64_t> folders_;
};

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_TAB_IDS_H_
