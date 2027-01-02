#ifndef CHROME_BROWSER_KRYPTON_AGENT_SESSION_OPTIONS_H_
#define CHROME_BROWSER_KRYPTON_AGENT_SESSION_OPTIONS_H_

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/functional/callback.h"
#include "base/values.h"
#include "chrome/browser/krypton_agent/choice_prefs.h"
#include "chrome/browser/krypton_agent/launch_authorization.h"
#include "chrome/browser/krypton_agent/permission_level.h"
#include "components/tabs/public/tab_interface.h"
#include "url/gurl.h"

class BrowserWindowInterface;

namespace krypton_agent {

class ChatCard;

// `page` is the title of the page where the step waits for the user.
using ReviewHandoff =
    base::RepeatingCallback<void(std::string reason,
                                 std::string page,
                                 base::OnceCallback<void(bool)> decision)>;

using ReviewAction =
    base::RepeatingCallback<void(base::DictValue action,
                                 base::OnceCallback<void(bool)> decision)>;
// What the user reviews before a transcript's link opens.
base::DictValue LinkReview(const GURL& url);

enum class SignInDecision { kDeny, kAllowOnce, kAllowInChat };
using ReviewSignIn = base::RepeatingCallback<
    void(std::string site, base::OnceCallback<void(SignInDecision)> decision)>;

// A tab that the user sent along with a message. It lets the chat read the site
// that the tab showed then.
struct ContextTab {
  static std::optional<ContextTab> Capture(tabs::TabInterface& tab,
                                           BrowserWindowInterface& window);

  tabs::TabHandle tab;
  GURL url;
};

// One message of the user.
struct ChatMessage {
  std::string text;
  // Empty keeps the chat's model.
  std::string model;
  // The model's T3 reasoning option and the chosen level; empty for the
  // model's default.
  std::string reasoning_option;
  std::string reasoning;
  // The page on screen comes first.
  std::vector<ContextTab> context_tabs;
  // A small model wrote the text, so it can repeat what a page said.
  bool suggested = false;
};

// A transcript, and the number that its last message has.
struct ChatThread {
  ChatThread();
  ChatThread(std::unique_ptr<ChatCard> card, int sequence);
  ChatThread(ChatThread&& other);
  ChatThread& operator=(ChatThread&& other);
  ~ChatThread();

  std::unique_ptr<ChatCard> card;
  int sequence = 0;
};

struct SessionOptions {
  // Empty where a program outside of the browser drives the session.
  std::string provider;
  // The name of that program, for what the user reads.
  std::string program;
  // What the session may do by itself. Without it the user's choice for chats
  // holds.
  std::optional<PermissionLevel> level;
  // The first one. It can be empty where a saved chat is resumed.
  ChatMessage message;
  // The saved chat to continue, and the model that its record names.
  std::string resume_session_id;
  std::string resume_model;
  // The transcript to continue, which shows `message` already. The session
  // makes its own without one.
  ChatThread thread;
  // The chat goes when the user closes it.
  bool temporary = false;
  VisualAnswers visual_answers = VisualAnswers::kAutomatic;
  bool allow_actions = false;
  bool allow_research = false;
  bool allow_tab_list = false;
  bool allow_organize = false;
  bool allow_history = false;
  ReviewAction review;
  ReviewHandoff handoff;
  ReviewSignIn review_sign_in;
  base::RepeatingCallback<void(std::string)> suggest_prompt;
  // The plugins of Krypton's own interface: the guide, or with an ID one that
  // a chat wrote. Both are missing where no plugin can run.
  base::RepeatingCallback<std::string(std::string_view id)> describe_plugins;
  // Lets the user decide about a plugin, and says what came of it.
  base::RepeatingCallback<void(
      const std::string& manifest,
      base::OnceCallback<void(std::string answer, bool failed)>)>
      write_plugin;
  // Says when the task fits a program on this computer better.
  bool suggest_hand_over = false;
  // Populated by native browser code for the selected provider instance.
  ProviderProgram approved_program;
  ProviderIsolation isolation = ProviderIsolation::kAppContainer;
  bool unsandboxed_development_provider = false;
  bool restricted_provider = true;
  bool provider_web_access = true;
};

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_SESSION_OPTIONS_H_
