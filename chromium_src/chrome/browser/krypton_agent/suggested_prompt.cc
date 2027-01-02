#include "chrome/browser/krypton_agent/suggested_prompt.h"

#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/krypton_agent/agent_session_internal.h"

namespace krypton_agent {

std::string CleanSuggestedPrompt(std::string_view text) {
  if (text.size() > 4 * session::kMaxPromptChars ||
      !session::PromptFits(text)) {
    return {};
  }
  auto cleaned = base::UTF8ToUTF16(text);
  std::erase_if(cleaned, [](char16_t c) {
    return base::IsUnicodeControl(c) || (c >= 0x202a && c <= 0x202e) ||
           (c >= 0x2066 && c <= 0x2069);
  });
  base::TrimWhitespace(cleaned, base::TRIM_ALL, &cleaned);
  return base::UTF16ToUTF8(cleaned);
}

}  // namespace krypton_agent
