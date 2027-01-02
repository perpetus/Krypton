#ifndef CHROME_BROWSER_KRYPTON_AGENT_WORK_TAB_H_
#define CHROME_BROWSER_KRYPTON_AGENT_WORK_TAB_H_

#include <optional>
#include <string>
#include <vector>

#include "base/callback_list.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ref.h"
#include "base/timer/timer.h"
#include "chrome/browser/krypton_agent/page_reader.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents_observer.h"

namespace krypton_agent {

// A tab that a chat uses, with what the chat may do there and what it last
// read. Steps that wait keep the tab's ID and look it up again.
class WorkTab final : public content::WebContentsObserver {
 public:
  // Called in the middle of changes to the tab, so an owner only takes notes
  // here. It never deletes the tab's object.
  class Owner {
   public:
    virtual void OnTabNavigated(WorkTab& tab,
                                content::NavigationHandle& navigation) = 0;
    // The tab closes, leaves its window or gets other contents.
    virtual void OnTabGoing(const WorkTab& tab) = 0;

   protected:
    virtual ~Owner() = default;
  };

  WorkTab(Owner& owner, tabs::TabInterface& tab, std::string id, bool opened);
  WorkTab(const WorkTab&) = delete;
  WorkTab& operator=(const WorkTab&) = delete;
  ~WorkTab() override;

  content::WebContents* contents() const { return web_contents(); }
  // The site that the tab shows now. Empty for a page of the browser.
  std::string Site() const;

  // What the user allowed holds for one site, and ends when the tab leaves it.
  bool readable() const;
  bool usable() const;
  void AllowReading(std::string site);
  void AllowUse(std::string site);

  // Wakes the tab where it sleeps. `done` runs later, once the page has
  // loaded, took too long or went away.
  void WhenLoaded(base::OnceClosure done);

  const tabs::TabHandle handle;
  const std::string id;
  const bool opened;  // By the chat.
  // The last reading of the document that the tab shows.
  std::optional<PageOutline> page;
  // That reading had its menus and footers.
  bool full = false;

 private:
  void OnWillDetach(tabs::TabInterface* tab,
                    tabs::TabInterface::DetachReason reason);
  void OnWillDiscard(tabs::TabInterface* tab,
                     content::WebContents* old_contents,
                     content::WebContents* new_contents);
  void OnLoaded();

  // content::WebContentsObserver:
  void DidFinishNavigation(content::NavigationHandle* navigation) override;
  void DidStopLoading() override;
  void WebContentsDestroyed() override;

  const raw_ref<Owner> owner_;
  std::string readable_site_;
  std::string usable_site_;
  std::vector<base::OnceClosure> waiting_;
  base::OneShotTimer load_limit_;
  base::CallbackListSubscription detach_;
  base::CallbackListSubscription discard_;
};

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_WORK_TAB_H_
