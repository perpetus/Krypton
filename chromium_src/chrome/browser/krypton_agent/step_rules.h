#ifndef CHROME_BROWSER_KRYPTON_AGENT_STEP_RULES_H_
#define CHROME_BROWSER_KRYPTON_AGENT_STEP_RULES_H_

#include <string_view>

#include "base/values.h"
#include "chrome/browser/krypton_agent/permission_level.h"

namespace krypton_agent {

struct PageOutline;
struct PageTarget;

// What a call would do. The permission level decides about the answer. `target`
// is the element that the call names, if it names one.
Step ClassifyStep(std::string_view tool,
                  const base::DictValue& arguments,
                  const PageOutline& page,
                  const PageTarget* target);

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_STEP_RULES_H_
