// Copyright 2027 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/agent_chat_tab.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/krypton_ui/start_page.h"
#include "chrome/browser/ui/tabs/tab_change_type.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/web_contents.h"

namespace krypton_ui {

AgentChatTab::AgentChatTab(BrowserWindowInterface& window, Lost lost)
    : window_(window), lost_(std::move(lost)) {}

AgentChatTab::~AgentChatTab() = default;

void AgentChatTab::Set(tabs::TabInterface* tab) {
  if (tab && !ShowsStartPage(*tab->GetContents())) {
    tab = nullptr;
  }
  const auto handle = tab ? tab->GetHandle() : tabs::TabHandle::Null();
  if (handle == tab_) {
    return;
  }
  TitleChanged();
  tab_ = handle;
  // A loss that is still on its way was about the other tab.
  weak_factory_.InvalidateWeakPtrs();
  if (!tab) {
    will_detach_ = {};
    will_discard_ = {};
    Observe(nullptr);
    return;
  }
  will_detach_ = tab->RegisterWillDetach(
      base::BindRepeating(&AgentChatTab::OnWillDetach, base::Unretained(this)));
  will_discard_ = tab->RegisterWillDiscardContents(base::BindRepeating(
      &AgentChatTab::OnWillDiscard, base::Unretained(this)));
  Observe(tab->GetContents());
  TitleChanged();
}

KrTabId AgentChatTab::id() const {
  return Get() ? static_cast<KrTabId>(tab_.raw_value()) : 0;
}

void AgentChatTab::TitleChanged() {
  if (!Get()) {
    return;
  }
  // The strip can be in the middle of a change.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(
                     [](tabs::TabHandle handle) {
                       auto* tab = handle.Get();
                       auto* window =
                           tab ? tab->GetBrowserWindowInterface() : nullptr;
                       if (window) {
                         window->GetTabStripModel()->NotifyTabChanged(
                             tab, TabChangeType::kAll);
                       }
                     },
                     tab_));
}

void AgentChatTab::OnWillDetach(tabs::TabInterface* tab,
                                tabs::TabInterface::DetachReason reason) {
  Lose(reason == tabs::TabInterface::DetachReason::kDelete);
}

void AgentChatTab::OnWillDiscard(tabs::TabInterface* tab,
                                 content::WebContents* old_contents,
                                 content::WebContents* new_contents) {
  Observe(new_contents);
}

void AgentChatTab::DidFinishNavigation(content::NavigationHandle* navigation) {
  if (navigation->IsInPrimaryMainFrame() && navigation->HasCommitted() &&
      !ShowsStartPage(*web_contents())) {
    Lose(/*closed=*/false);
  }
}

void AgentChatTab::Lose(bool closed) {
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(
                     [](base::WeakPtr<AgentChatTab> self, bool closed) {
                       if (!self) {
                         return;
                       }
                       // Set() takes back every pointer to the tab, and `self`
                       // is one of them.
                       const Lost lost = self->lost_;
                       self->Set(nullptr);
                       lost.Run(closed);
                     },
                     weak_factory_.GetWeakPtr(), closed));
}

}  // namespace krypton_ui
