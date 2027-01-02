#ifndef CHROME_BROWSER_KRYPTON_AGENT_PAGE_KEYS_H_
#define CHROME_BROWSER_KRYPTON_AGENT_PAGE_KEYS_H_

#include <optional>
#include <string>
#include <string_view>

namespace krypton_agent {

struct PageOutline;
enum class Step;

// The text that makes the page's typing press `key` several times, for whatever
// has the focus there. None for a key that isn't offered. Browser and system
// shortcuts aren't: the page alone gets the keys.
std::optional<std::string> KeysAsText(std::string_view key, int times);

// Text that a model writes must never turn into keys.
std::string WithoutKeys(std::string_view text);

// What a key can do on the page as it is now.
Step ClassifyKey(std::string_view key, const PageOutline& page);

inline constexpr std::string_view kKeyNames =
    "Enter, Escape, Tab, Space, Backspace, Delete, Up, Down, Left, Right, "
    "Home, End, PageUp, PageDown, or one letter, digit or sign";

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_PAGE_KEYS_H_
