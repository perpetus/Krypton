// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include <windows.h>

#include <utility>

#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/win/message_window.h"
#include "chrome/browser/ui/krypton_ui/system_hotkey.h"
#include "ui/base/accelerators/accelerator.h"

namespace krypton_ui {
namespace {

class SystemHotkeyWin final : public SystemHotkey {
 public:
  explicit SystemHotkeyWin(base::RepeatingClosure pressed)
      : pressed_(std::move(pressed)) {}
  ~SystemHotkeyWin() override { Unregister(); }

  bool Register(const ui::Accelerator& shortcut, gfx::NativeWindow) override {
    int modifiers = MOD_NOREPEAT;
    modifiers |= shortcut.IsAltDown() ? MOD_ALT : 0;
    modifiers |= shortcut.IsCtrlDown() ? MOD_CONTROL : 0;
    modifiers |= shortcut.IsShiftDown() ? MOD_SHIFT : 0;
    modifiers |= shortcut.IsCmdDown() ? MOD_WIN : 0;
    if (!window_) {
      auto window = std::make_unique<base::win::MessageWindow>();
      if (window->Create(base::BindRepeating(&SystemHotkeyWin::OnMessage,
                                             base::Unretained(this)))) {
        window_ = std::move(window);
      }
    }
    registered_ = window_ && ::RegisterHotKey(window_->hwnd(), kId, modifiers,
                                              shortcut.key_code()) != FALSE;
    return registered_;
  }

  void Unregister() override {
    if (std::exchange(registered_, false)) {
      ::UnregisterHotKey(window_->hwnd(), kId);
    }
  }

 private:
  bool OnMessage(UINT message, WPARAM id, LPARAM, LRESULT* result) {
    if (message != WM_HOTKEY || id != kId || !registered_) {
      return false;
    }
    pressed_.Run();
    *result = 0;
    return true;
  }

  static constexpr int kId = 1;
  const base::RepeatingClosure pressed_;
  std::unique_ptr<base::win::MessageWindow> window_;
  bool registered_ = false;
};

}  // namespace

std::unique_ptr<SystemHotkey> SystemHotkey::Create(
    base::RepeatingClosure pressed) {
  return std::make_unique<SystemHotkeyWin>(std::move(pressed));
}

}  // namespace krypton_ui
