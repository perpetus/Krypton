#ifndef CHROME_BROWSER_KRYPTON_AGENT_BROWSER_PROMPT_GATE_H_
#define CHROME_BROWSER_KRYPTON_AGENT_BROWSER_PROMPT_GATE_H_

#include "base/functional/callback.h"

namespace content {
class NavigationHandle;
class NavigationThrottleRegistry;
class RenderFrameHost;
class WebContents;
}  // namespace content

class GURL;

namespace krypton_agent {

// What the agent decides about in a tab that the browser controls for it. The
// calls can come in the middle of a change to the tab.
struct AgentTabGate {
  AgentTabGate();
  AgentTabGate(
      base::RepeatingCallback<bool()> pause,
      base::RepeatingCallback<bool(content::NavigationHandle&, bool)> navigate,
      base::RepeatingCallback<void(const GURL&)> open_window = {},
      base::RepeatingCallback<bool()> page_dialog = {});
  AgentTabGate(const AgentTabGate&);
  ~AgentTabGate();

  // The browser would ask the user something. Returns true to give them the
  // tab instead.
  base::RepeatingCallback<bool()> pause;
  base::RepeatingCallback<bool(content::NavigationHandle&, bool)> navigate;
  // A page opens a window.
  base::RepeatingCallback<void(const GURL&)> open_window;
  // A page shows a dialog. Returns true when the agent answers it.
  base::RepeatingCallback<bool()> page_dialog;
};

// Returns true when a request was blocked because the task controlled the tab.
// The native caller cancels the pending request and lets the user retry it.
bool PauseForBrowserPrompt(content::WebContents* contents);
bool ArmAgentFilePicker(content::RenderFrameHost& frame);
void DisarmAgentFilePicker(content::WebContents* contents);
bool ConsumeAgentFilePicker(content::RenderFrameHost& frame);
bool NotifyAgentOfPageDialog(content::WebContents& contents);
// A page that the agent controls opens a window. The caller refuses it in any
// case: what the agent may open comes as a tab of the chat.
void NotifyAgentOfNewWindow(content::WebContents* contents,
                            const GURL& address);
bool AllowAgentNavigation(content::NavigationHandle& navigation,
                          bool redirected);
bool BindBrowserPromptGate(content::WebContents& contents, AgentTabGate gate);
void UnbindBrowserPromptGate(content::WebContents& contents);
void MarkHiddenResearch(content::WebContents& contents);
bool IsHiddenResearch(const content::WebContents* contents);
void AddHiddenResearchThrottle(content::NavigationThrottleRegistry& registry);

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_BROWSER_PROMPT_GATE_H_
