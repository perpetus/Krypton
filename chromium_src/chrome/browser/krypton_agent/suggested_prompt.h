#ifndef CHROME_BROWSER_KRYPTON_AGENT_SUGGESTED_PROMPT_H_
#define CHROME_BROWSER_KRYPTON_AGENT_SUGGESTED_PROMPT_H_

#include <string>
#include <string_view>

namespace krypton_agent {

// Prepares a question that a drawing in a transcript offers for the user's
// field, without characters that could hide what it says. Empty when nothing
// is left of it, or when it's too long to send.
std::string CleanSuggestedPrompt(std::string_view text);

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_SUGGESTED_PROMPT_H_
