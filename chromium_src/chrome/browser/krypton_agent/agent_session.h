#ifndef CHROME_BROWSER_KRYPTON_AGENT_AGENT_SESSION_H_
#define CHROME_BROWSER_KRYPTON_AGENT_AGENT_SESSION_H_

#include <optional>
#include <string>
#include <string_view>

#include "base/functional/callback.h"
#include "base/values.h"
#include "chrome/browser/krypton_agent/session_options.h"

class BrowserWindowInterface;
class Profile;

namespace gfx {
class Rect;
}

namespace tabs {
class TabInterface;
}

namespace krypton_agent {

class ChatCard;
struct ChatLook;

inline constexpr char kAgentNewTabUrl[] = "about:blank#krypton-agent";

using SessionEvent = base::RepeatingCallback<void(base::DictValue)>;

// Browser-side entry points for an explicit user session. Each window has at
// most one. The caller owns presentation and provider selection.
bool CanStartAgentSession(BrowserWindowInterface& window);
// Leaves `options` as it is when it returns false.
bool StartAgentSession(BrowserWindowInterface& window,
                       SessionOptions&& options,
                       SessionEvent events);
// `message.model` holds from this turn on, within the chat's provider.
bool SendAgentMessage(BrowserWindowInterface& window, ChatMessage message);
bool HasRunningAgentSession(BrowserWindowInterface& window);
bool StopAgentTurn(BrowserWindowInterface& window);
// The transcript of a session that has ended, for its next one.
ChatThread TakeAgentChat(BrowserWindowInterface& window);
void CloseAgentChat(BrowserWindowInterface& window);
void StopAgentSession();

bool HasAgentChat(BrowserWindowInterface& window);
bool IsAgentWorkingOnTab(tabs::TabInterface& tab);
bool PlaceAgentChatCard(ChatCard& card,
                        BrowserWindowInterface& window,
                        const gfx::Rect& bounds);
// Reserved browser-client bounds supplied by native layout. An empty rect
// detaches the transcript. The host never picks an overlapping position.
bool SetAgentChatBounds(BrowserWindowInterface& window,
                        const gfx::Rect& bounds);
void SetAgentChatLook(BrowserWindowInterface& window, const ChatLook& look);

bool SetAgentProviderConsent(Profile& profile,
                             std::string_view provider,
                             bool provider_web_access,
                             bool allowed,
                             bool job_only = false);

using AgentHistoryList =
    base::OnceCallback<void(std::optional<base::ListValue>)>;
bool ListAgentSavedSessions(Profile& profile, AgentHistoryList reply);
using SavedTranscriptReply =
    base::OnceCallback<void(std::optional<base::DictValue>)>;
// Reads a saved chat after the record with the number `after`.
bool OpenAgentSavedTranscript(Profile& profile,
                              std::string session_id,
                              int after,
                              SavedTranscriptReply reply);
bool SetAgentSessionArchived(Profile& profile,
                             std::string session_id,
                             bool archived,
                             base::OnceCallback<void(bool)> reply);
// An empty selector pair deletes all history for this profile.
bool DeleteAgentSavedSessions(Profile& profile,
                              std::optional<std::string> session_id,
                              std::optional<std::string> space_id,
                              base::OnceCallback<void(bool)> reply);

void MaybeStartDevelopmentSession();
void StopDevelopmentSession();

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_AGENT_SESSION_H_
