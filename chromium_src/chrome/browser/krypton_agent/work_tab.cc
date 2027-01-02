#include "chrome/browser/krypton_agent/work_tab.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/task/bind_post_task.h"
#include "base/time/time.h"
#include "chrome/browser/krypton_agent/site_allowlist.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/web_contents.h"

namespace krypton_agent {
namespace {

constexpr base::TimeDelta kLoadLimit = base::Seconds(8);

}  // namespace

WorkTab::WorkTab(Owner& owner,
                 tabs::TabInterface& tab,
                 std::string id,
                 bool opened)
    : content::WebContentsObserver(tab.GetContents()),
      handle(tab.GetHandle()),
      id(std::move(id)),
      opened(opened),
      owner_(owner),
      detach_(tab.RegisterWillDetach(
          base::BindRepeating(&WorkTab::OnWillDetach, base::Unretained(this)))),
      discard_(tab.RegisterWillDiscardContents(
          base::BindRepeating(&WorkTab::OnWillDiscard,
                              base::Unretained(this)))) {}

WorkTab::~WorkTab() {
  OnLoaded();
}

std::string WorkTab::Site() const {
  return contents() ? AgentSite(contents()->GetLastCommittedURL())
                    : std::string();
}

bool WorkTab::readable() const {
  return !readable_site_.empty() && readable_site_ == Site();
}

bool WorkTab::usable() const {
  return !usable_site_.empty() && usable_site_ == Site();
}

void WorkTab::AllowReading(std::string site) {
  readable_site_ = std::move(site);
}

void WorkTab::AllowUse(std::string site) {
  usable_site_ = std::move(site);
}

void WorkTab::WhenLoaded(base::OnceClosure done) {
  waiting_.push_back(base::BindPostTaskToCurrentDefault(std::move(done)));
  if (auto* tab = handle.Get(); tab && contents()) {
    tab->LoadIfNeeded();
    if (contents()) {
      contents()->GetController().LoadIfNecessary();
    }
  }
  if (!contents() || !contents()->IsLoading()) {
    OnLoaded();
  } else if (!load_limit_.IsRunning()) {
    load_limit_.Start(
        FROM_HERE, kLoadLimit,
        base::BindOnce(&WorkTab::OnLoaded, base::Unretained(this)));
  }
}

void WorkTab::OnLoaded() {
  load_limit_.Stop();
  for (auto& done : std::exchange(waiting_, {})) {
    std::move(done).Run();
  }
}

void WorkTab::OnWillDetach(tabs::TabInterface*,
                           tabs::TabInterface::DetachReason) {
  owner_->OnTabGoing(*this);
}

void WorkTab::OnWillDiscard(tabs::TabInterface*,
                            content::WebContents*,
                            content::WebContents* new_contents) {
  owner_->OnTabGoing(*this);
  page.reset();
  Observe(new_contents);
}

void WorkTab::DidFinishNavigation(content::NavigationHandle* navigation) {
  if (!navigation->IsInPrimaryMainFrame() || !navigation->HasCommitted() ||
      navigation->IsSameDocument()) {
    return;
  }
  page.reset();
  const auto site = Site();
  if (readable_site_ != site) {
    readable_site_.clear();
  }
  if (usable_site_ != site) {
    usable_site_.clear();
  }
  owner_->OnTabNavigated(*this, *navigation);
}

void WorkTab::DidStopLoading() {
  OnLoaded();
}

void WorkTab::WebContentsDestroyed() {
  page.reset();
  owner_->OnTabGoing(*this);
  OnLoaded();
}

}  // namespace krypton_agent
