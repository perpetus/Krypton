#ifndef CHROME_BROWSER_KRYPTON_AGENT_AGENT_TOOLS_H_
#define CHROME_BROWSER_KRYPTON_AGENT_AGENT_TOOLS_H_

#include <optional>
#include <string>
#include <string_view>

#include "base/functional/function_ref.h"
#include "base/values.h"

namespace krypton_agent {

inline constexpr int kMaxHtmlBytes = 512'000;
inline constexpr int kMinHtmlWidth = 240;
inline constexpr int kMaxHtmlWidth = 1600;
inline constexpr int kMinHtmlHeight = 80;
inline constexpr int kMaxHtmlHeight = 2000;
inline constexpr int kDefaultHtmlWidth = 728;

inline constexpr size_t kMaxBatchSteps = 8;

using ToolFilter = base::FunctionRef<bool(std::string_view)>;

// The tools that a model sees from the start. `more_tools` names the others.
// The list is the same at every permission level: a refusal says what the
// level doesn't allow.
base::ListValue ListTools(ToolFilter can_call);
// The description and the arguments of one tool, for `more_tools`.
std::string ExplainTool(std::string_view name);
// The JSON schema of the arguments. Nothing for an unknown tool.
std::optional<base::DictValue> ToolSchema(std::string_view name);
bool IsBatchStep(std::string_view name);

// Whether a program outside of the browser can have the tool. It draws nothing
// in a chat, and the user's chats are none of its business.
bool IsProgramTool(std::string_view name);

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_AGENT_TOOLS_H_
