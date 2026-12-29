// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_MESSAGE_BOX_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_MESSAGE_BOX_H_

#include <string>

#include "base/functional/callback_forward.h"
#include "chrome/browser/ui/simple_message_box.h"
#include "ui/gfx/native_ui_types.h"

namespace krypton_ui {

struct MessageBoxText {
  std::u16string title;
  std::u16string message;
  std::u16string accept;
  std::u16string cancel;    // Empty when there's nothing to choose.
  std::u16string checkbox;  // Empty without one. It decides the answer then.
};

// Whether `parent` has an interface that draws message boxes.
[[nodiscard]] bool CanShowMessageBox(gfx::NativeWindow parent);

// Doesn't wait for the answer.
void ShowMessageBox(
    gfx::NativeWindow parent,
    MessageBoxText box,
    base::OnceCallback<void(chrome::MessageBoxResult)> answered);

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_MESSAGE_BOX_H_
