// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/linux_parent.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/ui/krypton_ui/linux_window.h"
#include "chrome/browser/ui/krypton_ui/module.h"
#include "krypton_ui/abi/linux.h"
#include "ui/events/event.h"
#include "ui/events/event_constants.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/events/types/event_type.h"

namespace krypton_ui {
namespace {

// Empty for the keys that never act on the window.
std::optional<KrLinuxWindowKey> WindowKeyOf(ui::KeyboardCode code) {
  switch (code) {
    case ui::VKEY_CONTROL:
    case ui::VKEY_LCONTROL:
    case ui::VKEY_RCONTROL:
      return KR_LINUX_WINDOW_KEY_CONTROL;
    case ui::VKEY_TAB:
      return KR_LINUX_WINDOW_KEY_TAB;
    case ui::VKEY_RETURN:
      return KR_LINUX_WINDOW_KEY_ENTER;
    case ui::VKEY_ESCAPE:
      return KR_LINUX_WINDOW_KEY_ESCAPE;
    case ui::VKEY_F6:
      return KR_LINUX_WINDOW_KEY_F6;
    case ui::VKEY_LEFT:
      return KR_LINUX_WINDOW_KEY_LEFT;
    case ui::VKEY_RIGHT:
      return KR_LINUX_WINDOW_KEY_RIGHT;
    case ui::VKEY_UP:
      return KR_LINUX_WINDOW_KEY_UP;
    case ui::VKEY_DOWN:
      return KR_LINUX_WINDOW_KEY_DOWN;
    default:
      return std::nullopt;
  }
}

uint32_t KeyFlagsOf(int event_flags) {
  uint32_t flags = 0;
  for (const auto& [event_flag, flag] :
       {std::pair(ui::EF_SHIFT_DOWN, KR_LINUX_KEY_SHIFT),
        std::pair(ui::EF_CONTROL_DOWN, KR_LINUX_KEY_CONTROL),
        std::pair(ui::EF_ALT_DOWN, KR_LINUX_KEY_ALT),
        std::pair(ui::EF_COMMAND_DOWN, KR_LINUX_KEY_SUPER),
        std::pair(ui::EF_ALTGR_DOWN, KR_LINUX_KEY_ALT_GRAPH),
        std::pair(ui::EF_IS_REPEAT, KR_LINUX_KEY_REPEAT)}) {
    if (event_flags & event_flag) {
      flags |= flag;
    }
  }
  return flags;
}

}  // namespace

// static
std::unique_ptr<LinuxParent> LinuxParent::Create(const void* window,
                                                 const KrShellUI& shell,
                                                 const Module& module) {
  auto* interface = InterfaceOf(window);
  return interface ? std::make_unique<LinuxParent>(*interface, shell, module)
                   : nullptr;
}

LinuxParent::LinuxParent(ui::NativeInterfaceExtension& window,
                         const KrShellUI& shell,
                         const Module& module)
    : window_(&window), shell_(shell), module_(module) {
  window_->AddNativeInterfaceObserver(this);
}

LinuxParent::~LinuxParent() {
  if (window_) {
    window_->RemoveNativeInterfaceObserver(this);
  }
}

void LinuxParent::RequestCommit(uint64_t generation) {
  if (window_) {
    window_->RequestNativeInterfaceCommit(generation);
  }
}

void LinuxParent::SetKeyboard(uint64_t generation, uint32_t flags) {
  // Page text input rests whenever the module has the keyboard, so
  // KR_LINUX_KEYBOARD_TEXT_INPUT changes nothing here.
  if (window_) {
    window_->SetNativeInterfaceKeyboard(
        this, generation,
        flags & KR_LINUX_KEYBOARD_CHROME
            ? ui::NativeInterfaceKeyboard::kInterface
            : ui::NativeInterfaceKeyboard::kPage);
  }
}

bool LinuxParent::has_keyboard() const {
  return window_ && window_->HasNativeInterfaceKeyboard(this);
}

void LinuxParent::OnNativeInterfaceParentChanged(
    const ui::NativeInterfaceParent* parent) {
  if (!shell_->self) {
    return;
  }
  if (!parent) {
    shell_->set_linux_window(shell_->self, nullptr);
    return;
  }
  const KrLinuxWindow window = DescribeLinuxWindow(*parent);
  if (const KrResult result = shell_->set_linux_window(shell_->self, &window);
      result != KR_OK) {
    // The module keeps drawing in what it had, or stays hidden.
    LOG(ERROR) << "KryptonUI can't use this window (error "
               << static_cast<unsigned>(result) << ").";
  }
}

void LinuxParent::OnNativeInterfaceKeyboardTaken(uint64_t generation) {
  // The browser can take the keyboard while the module is calling it.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&LinuxParent::NotifyKeyboardTaken,
                                weak_factory_.GetWeakPtr(), generation));
}

void LinuxParent::OnNativeInterfaceDestroying() {
  window_ = nullptr;
}

bool LinuxParent::OnNativeInterfaceKey(const ui::KeyEvent& event) {
  const auto key = WindowKeyOf(event.key_code());
  const auto window_key = module_->linux_services().window_key;
  return key && window_key && shell_->self &&
         window_key(shell_->self, *key, KeyFlagsOf(event.flags()),
                    event.type() == ui::EventType::kKeyPressed);
}

std::optional<gfx::Vector2dF> LinuxParent::FindNativeInterfaceSurface(
    wl_surface* surface) {
  const auto surface_origin = module_->linux_services().surface_origin;
  float x = 0;
  float y = 0;
  if (!surface_origin || !shell_->self ||
      !surface_origin(shell_->self, surface, &x, &y)) {
    return std::nullopt;
  }
  return gfx::Vector2dF(x, y);
}

void LinuxParent::NotifyKeyboardTaken(uint64_t generation) {
  // The module may have asked for the keyboard again in the meantime.
  if (shell_->self && !has_keyboard()) {
    shell_->linux_keyboard_taken(shell_->self, generation);
  }
}

}  // namespace krypton_ui
