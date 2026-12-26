// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include <optional>
#include <string>
#include <utility>

#include "base/functional/callback.h"
#include "chrome/browser/ui/krypton_ui/system_hotkey.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/base/accelerators/global_accelerator_listener/global_accelerator_listener.h"

namespace krypton_ui {
namespace {

// macOS and X11 let a program take a shortcut. On Wayland the user assigns keys
// to a program's commands in the desktop's own settings, so registering fails.
class SystemHotkeyOther final : public SystemHotkey,
                                public ui::GlobalAcceleratorListener::Observer {
 public:
  explicit SystemHotkeyOther(base::RepeatingClosure pressed)
      : pressed_(std::move(pressed)) {}
  ~SystemHotkeyOther() override { Unregister(); }

  // SystemHotkey:
  bool Register(const ui::Accelerator& shortcut) override {
    auto* listener = ui::GlobalAcceleratorListener::GetInstance();
    if (!listener || listener->IsRegistrationHandledExternally() ||
        !listener->RegisterAccelerator(shortcut, this)) {
      return false;
    }
    registered_ = shortcut;
    return true;
  }
  void Unregister() override {
    if (const auto shortcut = std::exchange(registered_, std::nullopt)) {
      ui::GlobalAcceleratorListener::GetInstance()->UnregisterAccelerator(
          *shortcut, this);
    }
  }

  // ui::GlobalAcceleratorListener::Observer:
  void OnKeyPressed(const ui::Accelerator&) override { pressed_.Run(); }
  void ExecuteCommand(const std::string&, const std::string&) override {}

 private:
  const base::RepeatingClosure pressed_;
  std::optional<ui::Accelerator> registered_;
};

}  // namespace

std::unique_ptr<SystemHotkey> SystemHotkey::Create(
    base::RepeatingClosure pressed) {
  return std::make_unique<SystemHotkeyOther>(std::move(pressed));
}

}  // namespace krypton_ui
