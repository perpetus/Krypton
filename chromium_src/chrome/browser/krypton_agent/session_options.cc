#include "chrome/browser/krypton_agent/session_options.h"

#include <utility>

#include "chrome/browser/krypton_agent/chat/chat_card.h"
#include "chrome/browser/krypton_agent/confirmation_gate.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "content/public/browser/web_contents.h"

namespace krypton_agent {

std::optional<ContextTab> ContextTab::Capture(tabs::TabInterface& tab,
                                              BrowserWindowInterface& window) {
  const auto* contents = tab.GetContents();
  const auto* profile = window.GetProfile();
  if (tab.GetBrowserWindowInterface() != &window || !profile ||
      profile != tab.GetProfile() || !profile->IsRegularProfile() ||
      !contents ||
      !ConfirmationGate::IsWebNavigation(contents->GetLastCommittedURL())) {
    return std::nullopt;
  }
  return ContextTab{tab.GetHandle(), contents->GetLastCommittedURL()};
}

base::DictValue LinkReview(const GURL& url) {
  return base::DictValue()
      .Set("title", "Open this link?")
      .Set("detail", "It opens in a new tab.")
      .Set("url", url.spec());
}

ChatThread::ChatThread() = default;
ChatThread::ChatThread(std::unique_ptr<ChatCard> card, int sequence)
    : card(std::move(card)), sequence(sequence) {}
ChatThread::ChatThread(ChatThread&&) = default;
ChatThread& ChatThread::operator=(ChatThread&&) = default;
ChatThread::~ChatThread() = default;

}  // namespace krypton_agent
