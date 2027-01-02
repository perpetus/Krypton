// Copyright 2027 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_AGENT_CHAT_TAB_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_AGENT_CHAT_TAB_H_

#include "base/callback_list.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents_observer.h"
#include "krypton_ui/abi/core/types.h"

class BrowserWindowInterface;

namespace krypton_ui {

// The new tab page that a window's chat fills. It can be no tab at all.
class AgentChatTab : public content::WebContentsObserver {
 public:
  // The tab is gone. `closed` says that the user closed it. Otherwise it shows
  // a page now, or it moved to another window.
  using Lost = base::RepeatingCallback<void(bool closed)>;

  AgentChatTab(BrowserWindowInterface& window, Lost lost);
  ~AgentChatTab() override;

  AgentChatTab(const AgentChatTab&) = delete;
  AgentChatTab& operator=(const AgentChatTab&) = delete;

  // Fills `tab` if it shows the new tab page. None otherwise.
  void Set(tabs::TabInterface* tab);
  tabs::TabInterface* Get() const { return tab_.Get(); }
  // Zero for none.
  KrTabId id() const;
  // Makes the tab strip read the tab's title again.
  void TitleChanged();

 private:
  void OnWillDetach(tabs::TabInterface* tab,
                    tabs::TabInterface::DetachReason reason);
  void OnWillDiscard(tabs::TabInterface* tab,
                     content::WebContents* old_contents,
                     content::WebContents* new_contents);
  void DidFinishNavigation(content::NavigationHandle* navigation) override;
  void Lose(bool closed);

  const raw_ref<BrowserWindowInterface> window_;
  const Lost lost_;
  tabs::TabHandle tab_ = tabs::TabHandle::Null();
  base::CallbackListSubscription will_detach_;
  base::CallbackListSubscription will_discard_;
  base::WeakPtrFactory<AgentChatTab> weak_factory_{this};
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_AGENT_CHAT_TAB_H_
