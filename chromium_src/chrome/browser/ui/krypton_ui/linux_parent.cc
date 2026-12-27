// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/linux_parent.h"

#include "base/functional/bind.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/ui/krypton_ui/linux_window.h"
#include "krypton_ui/abi/linux.h"

namespace krypton_ui {

// static
std::unique_ptr<LinuxParent> LinuxParent::Create(const void* window,
                                                 const KrShellUI& shell) {
  auto* interface = InterfaceOf(window);
  return interface ? std::make_unique<LinuxParent>(*interface, shell) : nullptr;
}

LinuxParent::LinuxParent(ui::NativeInterfaceExtension& window,
                         const KrShellUI& shell)
    : window_(&window), shell_(shell) {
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

void LinuxParent::NotifyKeyboardTaken(uint64_t generation) {
  // The module may have asked for the keyboard again in the meantime.
  if (shell_->self && !has_keyboard()) {
    shell_->linux_keyboard_taken(shell_->self, generation);
  }
}

}  // namespace krypton_ui
