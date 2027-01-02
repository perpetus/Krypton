#ifndef CHROME_BROWSER_KRYPTON_AGENT_ACTION_FAILURES_H_
#define CHROME_BROWSER_KRYPTON_AGENT_ACTION_FAILURES_H_

#include <string>

#include "chrome/common/actor.mojom.h"

namespace krypton_agent {

// Why an action failed, in words that tell the agent what to do next.
std::string DescribeActionFailure(actor::mojom::ActionResultCode code);

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_ACTION_FAILURES_H_
