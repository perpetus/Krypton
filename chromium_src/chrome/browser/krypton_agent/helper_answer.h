#ifndef CHROME_BROWSER_KRYPTON_AGENT_HELPER_ANSWER_H_
#define CHROME_BROWSER_KRYPTON_AGENT_HELPER_ANSWER_H_

#include <string>

#include "base/functional/callback_forward.h"
#include "base/types/expected.h"
#include "base/values.h"

namespace krypton_agent {

// What the AI component answered, or why it didn't, for the user to read.
using HelperAnswer = base::expected<base::DictValue, std::string>;
using HelperReply = base::OnceCallback<void(HelperAnswer)>;

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_HELPER_ANSWER_H_
