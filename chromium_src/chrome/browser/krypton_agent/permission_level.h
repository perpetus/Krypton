#ifndef CHROME_BROWSER_KRYPTON_AGENT_PERMISSION_LEVEL_H_
#define CHROME_BROWSER_KRYPTON_AGENT_PERMISSION_LEVEL_H_

class PrefRegistrySimple;
class PrefService;

namespace krypton_agent {

inline constexpr char kPermissionLevel[] = "krypton.agent.permission_level";

// How much a chat may do before it asks. The user can change it at any time,
// so every step reads it again.
enum class PermissionLevel {
  kReadOnly = 0,
  kAskFirst = 1,
  kAuto = 2,
  kFullAccess = 3,
  kMaxValue = kFullAccess,
};

// What a step of a chat does.
enum class Step {
  kLook,         // Scroll, wait, find, play, back and forward on one site.
  kSeeTabs,      // The titles and addresses of the open tabs.
  kReadTab,      // The text or a picture of a tab.
  kReadLinked,   // A search, or a page that the chat found, in the background.
  kReadAddress,  // Any other address in the background.
  kOpenSite,     // A site in a tab.
  kActOnPage,    // An ordinary click, a form field, a choice.
  kArrangeTabs,  // Order, folders, pins, new Spaces.
  kCloseTabs,    // What the user would have to bring back.
  kConsequential,  // Send, buy, delete, upload, sign in.
  kPrivateHistory,
  kSendDataElsewhere,  // Text of one site that goes to another.
  kSecret,             // A consequential step on a page that asks for secrets.
};

enum class Permission { kAllow, kAsk, kRefuse };

void RegisterPermissionLevel(PrefRegistrySimple* registry);
PermissionLevel GetPermissionLevel(const PrefService& prefs);

// A `careful` chat behaves one level lower: a page tried to give it orders.
Permission CheckStep(PermissionLevel level, Step step, bool careful);

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_PERMISSION_LEVEL_H_
