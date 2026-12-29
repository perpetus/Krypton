// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_VOICE_PACK_PROMPT_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_VOICE_PACK_PROMPT_H_

#include <string>

#include "base/functional/callback_forward.h"

class BrowserWindowInterface;
namespace krypton_voice {
struct ModelPack;
}

namespace krypton_ui {

// Asks which voice pack to download for voice typing, with `suggested` chosen.
// `download` gets the pack's id, and doesn't run if the user declines.
void ShowVoicePackPrompt(BrowserWindowInterface& browser,
                         const krypton_voice::ModelPack* suggested,
                         base::OnceCallback<void(std::string id)> download);

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_VOICE_PACK_PROMPT_H_
