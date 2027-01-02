#ifndef CHROME_BROWSER_KRYPTON_AGENT_TOOL_LABELS_H_
#define CHROME_BROWSER_KRYPTON_AGENT_TOOL_LABELS_H_

#include <string>
#include <string_view>

namespace base {
class DictValue;
}

namespace krypton_agent {

struct ToolLabels {
  std::string_view running;
  std::string_view done;
};

ToolLabels GetToolLabels(std::string_view tool);
std::string GetToolDetail(std::string_view tool,
                          const base::DictValue& arguments);
std::string CleanToolDetail(std::string_view detail);

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_TOOL_LABELS_H_
