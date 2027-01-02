#ifndef CHROME_BROWSER_KRYPTON_AGENT_ORGANIZATION_H_
#define CHROME_BROWSER_KRYPTON_AGENT_ORGANIZATION_H_

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/containers/span.h"
#include "base/memory/raw_ref.h"
#include "base/values.h"
#include "chrome/browser/krypton_agent/permission_level.h"
#include "components/tabs/public/tab_interface.h"

class BrowserWindowInterface;

namespace krypton_ui {
class BrowserAdapter;
}

namespace krypton_agent {

class PrivacyFilter;
class TabIds;

// The user's tabs, folders and Spaces. Tools see them by the names of TabIds.
class Organization {
 public:
  struct Operation {
    std::string_view name;
    std::string_view description;
    // Names of arguments, with a space between them.
    std::string_view required;
    std::string_view optional;
    Step step = Step::kArrangeTabs;
  };

  struct Result {
    std::string text;
    bool error = false;
    bool page_derived = false;
    // A tab that the operation opened.
    tabs::TabHandle opened = tabs::TabHandle::Null();
  };

  explicit Organization(TabIds& ids);
  ~Organization();

  static const Operation* Find(std::string_view name);
  static base::span<const Operation> All();
  static base::DictValue Schema(const Operation& operation);

  // What the user reads before this runs: the title of the question and its
  // details. Nothing when a name in `arguments` is unknown, which Run() says.
  struct Summary {
    Step step = Step::kArrangeTabs;
    std::string title;
    std::string detail;
  };
  Summary Describe(const Operation& operation,
                   const base::DictValue& arguments,
                   BrowserWindowInterface& browser) const;

  // `filter` cleans the titles and addresses of a list.
  Result Run(const Operation& operation,
             const base::DictValue& arguments,
             BrowserWindowInterface& browser,
             PrivacyFilter& filter);

 private:
  struct TabState {
    tabs::TabHandle tab;
    int position;
    uint64_t space;
    uint64_t folder;
    bool pinned;
  };

  tabs::TabInterface* FindTab(std::string_view id,
                              BrowserWindowInterface& browser) const;
  Result Read(const Operation& operation,
              const base::DictValue& arguments,
              BrowserWindowInterface& browser,
              krypton_ui::BrowserAdapter& adapter,
              PrivacyFilter& filter);
  Result ChangeSpace(std::string_view name,
                     const base::DictValue& arguments,
                     uint64_t space,
                     krypton_ui::BrowserAdapter& adapter);
  Result ChangeFolder(std::string_view name,
                      const base::DictValue& arguments,
                      uint64_t space,
                      uint64_t folder,
                      uint64_t parent,
                      krypton_ui::BrowserAdapter& adapter);
  Result OpenTab(const base::DictValue& arguments,
                 uint64_t space,
                 uint64_t folder,
                 BrowserWindowInterface& browser,
                 krypton_ui::BrowserAdapter& adapter);
  Result ChangeTabs(std::string_view name,
                    const base::DictValue& arguments,
                    uint64_t space,
                    uint64_t folder,
                    BrowserWindowInterface& browser,
                    krypton_ui::BrowserAdapter& adapter);
  Result ApplyPlan(const base::ListValue& plan,
                   BrowserWindowInterface& browser,
                   krypton_ui::BrowserAdapter& adapter);

  const raw_ref<TabIds> ids_;
};

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_ORGANIZATION_H_
