#include "chrome/browser/krypton_agent/help_topics.h"

#include <utility>

namespace krypton_agent {
namespace {

// `krypton_help` in agent_tools.cc lists the same topics.
constexpr std::pair<std::string_view, std::string_view> kTopics[] = {
    {"spaces",
     "Spaces group tabs into separate work areas. Switch Spaces from the "
     "sidebar. Some Spaces use their own profile."},
    {"essentials",
     "Essentials are shortcuts in the sidebar. A tab's menu adds it to "
     "Essentials or takes it out."},
    {"folders",
     "Folders group related tabs in a Space. Create a folder from the "
     "sidebar and move tabs into it."},
    {"splits",
     "Split view shows tabs side by side. A tab's menu starts and ends it."},
    {"glance",
     "Glance opens a link in a temporary card. Close it to return to the page "
     "underneath, or open the link as a tab."},
    {"notes",
     "Notes keep text in Krypton. Create one from the sidebar, in the Space "
     "where it belongs."},
    {"easels",
     "Easels let you arrange items on a canvas. Create one from the sidebar, "
     "in the Space where it belongs."},
    {"agent_permissions",
     "The chat field has a control for what the chat may do. Read only: it "
     "reads and searches. Ask first: it asks before it changes something. "
     "Auto: it asks only before it sends, buys or deletes something. Full "
     "access: it asks only on pages with passwords or payment details. AI "
     "itself is turned on and off in Settings, under Privacy."},
    {"plugins",
     "Plugins change Krypton's own interface: buttons, panels, rules, "
     "shortcuts "
     "and looks. Settings has them under Plugins. The user can ask you for "
     "one, "
     "tries it there and decides whether it stays."},
    {"settings",
     "Settings open from the browser menu. Privacy has the switch for AI and "
     "the sites that a chat may open without asking."},
};

}  // namespace

std::string_view GetKryptonHelp(std::string_view topic) {
  for (const auto& [name, text] : kTopics) {
    if (name == topic) {
      return text;
    }
  }
  return {};
}

}  // namespace krypton_agent
