#ifndef CHROME_BROWSER_KRYPTON_AGENT_TOOL_ARGUMENTS_H_
#define CHROME_BROWSER_KRYPTON_AGENT_TOOL_ARGUMENTS_H_

#include <optional>
#include <string>
#include <string_view>

#include "base/values.h"

namespace krypton_agent {

// The tool that a model means by an older or similar name.
std::string_view CanonicalTool(std::string_view name);

// Brings the arguments into the form of the tool's schema: other names for a
// field, a number written as text, one value where a list belongs. Returns what
// is wrong where that isn't enough, with the fields that the tool takes.
std::optional<std::string> FitArguments(std::string_view tool,
                                        base::DictValue& arguments);

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_TOOL_ARGUMENTS_H_
