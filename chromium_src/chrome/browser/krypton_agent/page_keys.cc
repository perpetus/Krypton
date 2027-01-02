#include "chrome/browser/krypton_agent/page_keys.h"

#include <algorithm>

#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/values.h"
#include "chrome/browser/krypton_agent/page_reader.h"
#include "chrome/browser/krypton_agent/permission_level.h"
#include "chrome/browser/krypton_agent/step_rules.h"

namespace krypton_agent {
namespace {

struct NamedKey {
  std::string_view name;
  char16_t code;
};

// The codes that test drivers use for keys without a character. The patched
// typing tool of the page knows the same ones.
constexpr char16_t kMark = 0xE000;
constexpr char16_t kLastCode = 0xE05D;
constexpr NamedKey kKeys[] = {
    {"backspace", 0xE003}, {"tab", 0xE004},        {"enter", 0xE007},
    {"return", 0xE007},    {"escape", 0xE00C},     {"esc", 0xE00C},
    {"space", 0xE00D},     {"pageup", 0xE00E},     {"pagedown", 0xE00F},
    {"end", 0xE010},       {"home", 0xE011},       {"left", 0xE012},
    {"arrowleft", 0xE012}, {"up", 0xE013},         {"arrowup", 0xE013},
    {"right", 0xE014},     {"arrowright", 0xE014}, {"down", 0xE015},
    {"arrowdown", 0xE015}, {"delete", 0xE017},     {"del", 0xE017},
};

const NamedKey* FindKey(std::string_view name) {
  std::string wanted = base::ToLowerASCII(name);
  base::RemoveChars(wanted, " _-", &wanted);
  const auto* found = std::ranges::find(kKeys, wanted, &NamedKey::name);
  return found == std::end(kKeys) ? nullptr : found;
}

bool IsCharacter(std::string_view key) {
  return key.size() == 1 && key.front() > ' ' && key.front() < 0x7f;
}

}  // namespace

std::optional<std::string> KeysAsText(std::string_view key, int times) {
  const auto* named = FindKey(key);
  if (!named && !IsCharacter(key)) {
    return std::nullopt;
  }
  const char16_t code = named ? named->code : key.front();
  return base::UTF16ToUTF8(
      base::StrCat({std::u16string(1, kMark),
                    std::u16string(static_cast<size_t>(times), code)}));
}

std::string WithoutKeys(std::string_view text) {
  auto plain = base::UTF8ToUTF16(text);
  std::erase_if(plain, [](char16_t c) { return c >= kMark && c <= kLastCode; });
  return base::UTF16ToUTF8(plain);
}

Step ClassifyKey(std::string_view key, const PageOutline& page) {
  const Step consequential =
      page.sensitive_page ? Step::kSecret : Step::kConsequential;
  const auto* named = FindKey(key);
  const auto focused = page.targets.find(page.focused);
  const auto* target =
      focused == page.targets.end() ? nullptr : &focused->second;
  const auto code = named ? named->code : char16_t();
  switch (code) {
    case 0xE007:  // Enter
    case 0xE00D:  // Space
      if (!target) {
        // Nobody knows what it presses.
        return consequential;
      }
      if (target->is_text_field) {
        return code == 0xE007
                   ? ClassifyStep("type", base::DictValue().Set("enter", true),
                                  page, target)
                   : Step::kActOnPage;
      }
      return ClassifyStep("click", base::DictValue(), page, target);
    case 0xE003:  // Backspace
    case 0xE017:  // Delete
    case 0:       // A character
      // In a field it's typing. Elsewhere it's a shortcut of the page, which
      // can also delete or send.
      return target && target->is_text_field ? Step::kActOnPage : consequential;
    default:
      return Step::kActOnPage;
  }
}

}  // namespace krypton_agent
