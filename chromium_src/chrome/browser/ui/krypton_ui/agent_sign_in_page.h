// Copyright 2027 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_AGENT_SIGN_IN_PAGE_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_AGENT_SIGN_IN_PAGE_H_

#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "content/public/browser/web_contents_observer.h"
#include "url/gurl.h"

class Profile;

namespace krypton_ui {

// Google's page for the sign-in of a provider, in a tab of its own. Google
// leads from there to a page of the provider, whose address is the answer that
// the provider's program waits for.
class AgentSignInPage final : public content::WebContentsObserver {
 public:
  // Comes once, with the address of the answer, or without one when the user
  // closed the tab.
  using Answer = base::OnceCallback<void(std::optional<std::string>)>;

  // Nothing opens for an address that isn't such a page.
  static std::unique_ptr<AgentSignInPage> Open(Profile& profile,
                                               std::string_view address,
                                               Answer answer);
  // Closes the tab, unless the user went on to something else in it.
  ~AgentSignInPage() override;

 private:
  AgentSignInPage(content::WebContents& contents,
                  GURL leads_to,
                  std::string state,
                  Answer answer);

  // content::WebContentsObserver:
  void DidFinishNavigation(content::NavigationHandle* navigation) override;
  void WebContentsDestroyed() override;

  bool IsAnswer(const GURL& address) const;

  const GURL leads_to_;
  const std::string state_;
  Answer answer_;
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_AGENT_SIGN_IN_PAGE_H_
