#ifndef CHROME_BROWSER_KRYPTON_AGENT_BROWSER_PAGE_DIALOG_H_
#define CHROME_BROWSER_KRYPTON_AGENT_BROWSER_PAGE_DIALOG_H_

#include <optional>
#include <string>
#include <string_view>

#include "base/functional/callback.h"

namespace content {
class RenderFrameHost;
class WebContents;
}  // namespace content

namespace krypton_agent {

struct BrowserPageDialog {
  std::string id;
  std::string kind;
  std::string message;
};

bool HoldAgentPageDialog(
    content::RenderFrameHost& frame,
    std::string_view kind,
    std::u16string_view message,
    base::OnceCallback<void(bool, const std::u16string&)>& reply);
std::optional<BrowserPageDialog> ReadAgentPageDialog(
    content::WebContents& contents);
bool AnswerAgentPageDialog(content::WebContents& contents,
                           std::string_view id,
                           bool accept,
                           const std::u16string& prompt);
void DismissAgentPageDialog(content::WebContents& contents);

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_BROWSER_PAGE_DIALOG_H_
