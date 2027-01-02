#ifndef CHROME_BROWSER_KRYPTON_AGENT_QUESTION_H_
#define CHROME_BROWSER_KRYPTON_AGENT_QUESTION_H_

#include <string>

#include "base/values.h"
#include "chrome/browser/krypton_agent/permission_level.h"
#include "url/gurl.h"

namespace krypton_agent {

// What the user reads before a step that needs their yes.
struct Question {
  // The same text asks for the same thing.
  std::string Text() const;
  base::DictValue ToValue() const;

  Step step = Step::kLook;
  std::string title;
  std::string detail;
  std::string target;
  // The address that a yes opens, and whether the user can allow its site for
  // good.
  GURL address;
  bool can_always_allow = false;
  // The site that a yes opens to the rest of the chat.
  std::string site;
};

// What the browser makes of a step: the answer of the permission level, and the
// question where it says to ask.
struct Verdict {
  Permission permission = Permission::kAllow;
  Question question;
};

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_QUESTION_H_
