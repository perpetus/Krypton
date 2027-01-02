// Copyright 2027 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/agent_sign_in_page.h"

#include <utility>

#include "base/memory/ptr_util.h"
#include "base/task/bind_post_task.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/web_contents.h"
#include "net/base/url_util.h"
#include "url/origin.h"
#include "url/url_constants.h"

namespace krypton_ui {
namespace {

constexpr char kSignInHost[] = "accounts.google.com";

}  // namespace

std::unique_ptr<AgentSignInPage> AgentSignInPage::Open(Profile& profile,
                                                       std::string_view address,
                                                       Answer answer) {
  const GURL page(address);
  std::string leads_to;
  std::string state;
  if (!page.SchemeIs(url::kHttpsScheme) || page.host() != kSignInHost ||
      page.has_username() || page.has_password() ||
      !net::GetValueForKeyInQuery(page, "redirect_uri", &leads_to) ||
      !net::GetValueForKeyInQuery(page, "state", &state) || state.empty()) {
    return nullptr;
  }
  GURL target(leads_to);
  if (!target.SchemeIs(url::kHttpsScheme)) {
    return nullptr;
  }
  NavigateParams params(&profile, page, ui::PAGE_TRANSITION_LINK);
  params.disposition = WindowOpenDisposition::kNewForegroundTab;
  Navigate(&params);
  auto* contents = params.navigated_or_inserted_contents.get();
  return contents ? base::WrapUnique(new AgentSignInPage(
                        *contents, std::move(target), std::move(state),
                        std::move(answer)))
                  : nullptr;
}

AgentSignInPage::AgentSignInPage(content::WebContents& contents,
                                 GURL leads_to,
                                 std::string state,
                                 Answer answer)
    : content::WebContentsObserver(&contents),
      leads_to_(std::move(leads_to)),
      state_(std::move(state)),
      // The one who gets the answer can close this page.
      answer_(base::BindPostTaskToCurrentDefault(std::move(answer))) {}

AgentSignInPage::~AgentSignInPage() {
  auto* contents = web_contents();
  if (!contents) {
    return;
  }
  Observe(nullptr);
  const GURL& shown = contents->GetVisibleURL();
  if (shown.host() == kSignInHost ||
      url::IsSameOriginWith(shown, leads_to_)) {
    contents->ClosePage();
  }
}

void AgentSignInPage::DidFinishNavigation(
    content::NavigationHandle* navigation) {
  if (answer_ && navigation->IsInPrimaryMainFrame() &&
      IsAnswer(navigation->GetURL())) {
    std::move(answer_).Run(navigation->GetURL().spec());
  }
}

void AgentSignInPage::WebContentsDestroyed() {
  if (answer_) {
    std::move(answer_).Run(std::nullopt);
  }
}

bool AgentSignInPage::IsAnswer(const GURL& address) const {
  std::string state;
  return url::IsSameOriginWith(address, leads_to_) &&
         address.path() == leads_to_.path() &&
         net::GetValueForKeyInQuery(address, "state", &state) &&
         state == state_;
}

}  // namespace krypton_ui
