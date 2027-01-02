#ifndef CHROME_BROWSER_KRYPTON_AGENT_HELP_TOPICS_H_
#define CHROME_BROWSER_KRYPTON_AGENT_HELP_TOPICS_H_

#include <string_view>

namespace krypton_agent {

// How a feature of Krypton works. Empty for an unknown topic.
std::string_view GetKryptonHelp(std::string_view topic);

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_HELP_TOPICS_H_
