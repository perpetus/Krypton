#ifndef CHROME_BROWSER_KRYPTON_AGENT_HELPER_PROTOCOL_H_
#define CHROME_BROWSER_KRYPTON_AGENT_HELPER_PROTOCOL_H_

#include <string_view>

#include "base/values.h"

namespace krypton_agent {

// The version of the link between the browser and its AI component. It is part
// of every frame, and a component of another version is never started.
inline constexpr int kHelperProtocol = 2;

// The browser sends requests only. `id` starts with "b-" and is used once per
// connection.
base::DictValue HelperRequest(std::string_view id,
                              std::string_view method,
                              base::DictValue params);

bool IsHelperFrame(const base::DictValue& frame);

// Whether `result` answers "hello" from the component of this `version`.
bool IsHelperWelcome(const base::DictValue& result, std::string_view version);

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_HELPER_PROTOCOL_H_
