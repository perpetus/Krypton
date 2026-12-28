// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_SYSTEM_HOTKEY_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_SYSTEM_HOTKEY_H_

#include <memory>

#include "base/functional/callback_forward.h"
#include "ui/gfx/native_ui_types.h"

namespace ui {
class Accelerator;
}

namespace krypton_ui {

// One shortcut that works while another program is in front. Each platform has
// its own system_hotkey file. UI thread only.
class SystemHotkey {
 public:
  static std::unique_ptr<SystemHotkey> Create(base::RepeatingClosure pressed);
  virtual ~SystemHotkey() = default;

  // Returns false if the system refused it, usually because another program
  // has it. Unregister the previous shortcut first. A desktop that asks the
  // user does so over `window`, which may be null.
  [[nodiscard]] virtual bool Register(const ui::Accelerator& shortcut,
                                      gfx::NativeWindow window) = 0;
  virtual void Unregister() = 0;
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_SYSTEM_HOTKEY_H_
