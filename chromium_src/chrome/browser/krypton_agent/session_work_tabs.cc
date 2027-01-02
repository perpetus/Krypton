#include "chrome/browser/krypton_agent/agent_session_internal.h"

#include <algorithm>
#include <utility>

#include "base/containers/adapters.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/krypton_agent/browser_page_dialog.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/web_contents.h"

namespace krypton_agent {

bool AgentSession::InWindow(const tabs::TabInterface& tab) const {
  const auto* owner = tab.GetBrowserWindowInterface();
  return owner && owner->GetSessionID() == window_id_ &&
         tab.GetProfile() == profile_ && tab.GetContents() &&
         !tab.GetContents()->IsBeingDestroyed();
}

bool AgentSession::IsOpen(const WorkTab& work) const {
  const auto* tab = work.handle.Get();
  return tab && InWindow(*tab) && tab->GetContents() == work.contents();
}

WorkTab* AgentSession::FindTab(std::string_view id) const {
  const auto work = std::ranges::find(
      work_tabs_, id,
      [](const auto& entry) -> const auto& { return entry->id; });
  return work != work_tabs_.end() && IsOpen(**work) ? work->get() : nullptr;
}

WorkTab* AgentSession::TabOf(const PendingCall& call) {
  auto* tab = FindTab(call.tab);
  if (!tab) {
    Finish(call.call_id,
           base::StrCat({"Tab ", call.tab,
                         " is gone. Choose another tab or "
                         "open the address again."}),
           /*error=*/true);
  }
  return tab;
}

void AgentSession::PruneTabs() {
  // Looking a tab up by its ID would go through the list while entries move.
  std::erase_if(work_tabs_, [this](const std::unique_ptr<WorkTab>& work) {
    return !IsOpen(*work);
  });
}

WorkTab* AgentSession::AdoptTab(tabs::TabInterface& tab, bool opened) {
  PruneTabs();
  const auto known = std::ranges::find(
      work_tabs_, tab.GetHandle(),
      [](const std::unique_ptr<WorkTab>& work) { return work->handle; });
  if (known != work_tabs_.end()) {
    return known->get();
  }
  return InWindow(tab)
             ? work_tabs_
                   .emplace_back(std::make_unique<WorkTab>(
                       *this, tab, tab_ids_.ForTab(tab.GetHandle()), opened))
                   .get()
             : nullptr;
}

WorkTab* AgentSession::AdoptTab(std::string_view id) {
  auto* tab = tab_ids_.FindTab(id).Get();
  return tab && InWindow(*tab) ? AdoptTab(*tab) : nullptr;
}

WorkTab* AgentSession::DefaultTab() {
  PruneTabs();
  if (auto* tab = FindTab(current_tab_)) {
    return tab;
  }
  auto* active = window()->GetActiveTabInterface();
  return active && InWindow(*active) &&
                 ConfirmationGate::IsWebNavigation(
                     active->GetContents()->GetLastCommittedURL())
             ? AdoptTab(*active)
             : nullptr;
}

WorkTab* AgentSession::LastOpenedTab() const {
  return FindTab(last_opened_tab_);
}

WorkTab* AgentSession::OpenTab() {
  auto* strip = window()->GetTabStripModel();
  auto* active = window()->GetActiveTabInterface();
  if (!strip || strip->closing_all() || !active) {
    return nullptr;
  }
  auto* before = active;
  if (const auto* last = LastOpenedTab()) {
    before = last->handle.Get();
  }
  const int index = strip->GetIndexOfTab(before);
  gfx::Size viewport = active->GetContents()->GetContainerBounds().size();
  if (viewport.IsEmpty()) {
    if (auto* view = BrowserView::GetBrowserViewForBrowser(window())) {
      viewport = view->GetContentsSize();
    }
  }
  if (index == TabStripModel::kNoTab || viewport.IsEmpty()) {
    return nullptr;
  }
  // The tab starts empty. Its address loads once the browser's checks are
  // bound to it.
  content::WebContents::CreateParams params(&profile());
  params.initially_hidden = true;
  auto contents = content::WebContents::Create(params);
  const auto weak_contents = contents->GetWeakPtr();
  strip->InsertWebContentsAt(index + 1, std::move(contents), ADD_NONE,
                             before->GetGroup());
  auto* tab =
      weak_contents
          ? tabs::TabInterface::MaybeGetFromContents(weak_contents.get())
          : nullptr;
  if (!IsRunning() || !tab) {
    return nullptr;
  }
  // Inserting doesn't give a tab in the background its size.
  weak_contents->Resize(gfx::Rect(viewport));
  auto* work = AdoptTab(*tab, /*opened=*/true);
  if (work) {
    last_opened_tab_ = work->id;
  }
  return work;
}

bool AgentSession::IsActiveTab(const WorkTab& tab) const {
  const auto* active = window() ? window()->GetActiveTabInterface() : nullptr;
  return active && active->GetHandle() == tab.handle;
}

std::string AgentSession::TabTitle(const WorkTab& tab) {
  return tab.contents() ? base::UTF16ToUTF8(tab.contents()->GetTitle())
                        : std::string();
}

std::string AgentSession::DescribeTab(const WorkTab& tab) {
  return base::StrCat(
      {"Tab ", tab.id,
       IsActiveTab(tab) ? " (the user sees it)" : " (in the background)"});
}

void AgentSession::OnTabNavigated(WorkTab& tab,
                                  content::NavigationHandle& navigation) {
  if (tab.id == bound_tab_) {
    DismissAgentPageDialog(*navigation.GetWebContents());
  }
}

void AgentSession::OnTabGoing(const WorkTab& tab) {
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&AgentSession::OnTabGone,
                                weak_factory_.GetWeakPtr(), tab.id));
}

void AgentSession::OnTabGone(std::string id) {
  if (bound_tab_ == id) {
    ReleaseTab();
  }
  if (batch_ && batch_->tab == id) {
    FinishBatch("The tab closed or went to sleep.");
  }
  std::vector<std::string> ending;
  for (const auto& [call_id, call] : running_) {
    if (call.tab == id) {
      ending.push_back(call_id);
    }
  }
  for (const auto& call_id : ending) {
    Abort(call_id, "The tab closed, moved to another window or went to sleep.");
  }
}

std::string AgentSession::LinkId(const GURL& url) {
  const auto [link, added] = link_numbers_.try_emplace(url, links_.size() + 1);
  if (added) {
    links_.push_back(url);
  }
  return base::StrCat({"L", base::NumberToString(link->second)});
}

std::optional<AgentSession::Address> AgentSession::ResolveAddress(
    std::string_view text,
    WorkTab* tab) {
  text = base::TrimString(text, "[] ", base::TRIM_ALL);
  size_t number = 0;
  if (base::StartsWith(text, "L", base::CompareCase::INSENSITIVE_ASCII) &&
      base::StringToSizeT(text.substr(1), &number)) {
    return number && number <= links_.size()
               ? std::make_optional(Address{links_[number - 1], true})
               : std::nullopt;
  }
  GURL url;
  bool from_link = false;
  if (int node = 0; base::StringToInt(text, &node)) {
    if (!tab || !tab->page) {
      return std::nullopt;
    }
    const auto target = tab->page->targets.find(node);
    if (target != tab->page->targets.end()) {
      url = target->second.link;
      from_link = true;
    }
  } else if (text.starts_with('/') && tab && tab->contents()) {
    url = tab->contents()->GetLastCommittedURL().Resolve(text);
  } else {
    url = GURL(text);
    if (!url.is_valid() && text.contains('.') && !text.contains("://") &&
        !text.contains(' ')) {
      url = GURL(base::StrCat({"https://", text}));
    }
  }
  if (!ConfirmationGate::IsWebNavigation(url)) {
    return std::nullopt;
  }
  return Address{std::move(url), from_link};
}

}  // namespace krypton_agent
