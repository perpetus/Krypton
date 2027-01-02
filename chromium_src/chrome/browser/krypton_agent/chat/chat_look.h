#ifndef CHROME_BROWSER_KRYPTON_AGENT_CHAT_CHAT_LOOK_H_
#define CHROME_BROWSER_KRYPTON_AGENT_CHAT_CHAT_LOOK_H_

#include <optional>

#include "third_party/skia/include/core/SkColor.h"

namespace krypton_agent {

// The colors of the native controls around a transcript. They are opaque.
struct ChatColors {
  SkColor background = SK_ColorWHITE;
  SkColor border = SK_ColorLTGRAY;
  SkColor text = SK_ColorBLACK;
  SkColor accent = SK_ColorBLUE;
  SkColor accent_text = SK_ColorWHITE;

  friend bool operator==(const ChatColors&, const ChatColors&) = default;
};

struct ChatLook {
  bool dark = false;
  // The transcript has colors of its own for light and dark without them.
  std::optional<ChatColors> colors;

  friend bool operator==(const ChatLook&, const ChatLook&) = default;
};

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_CHAT_CHAT_LOOK_H_
