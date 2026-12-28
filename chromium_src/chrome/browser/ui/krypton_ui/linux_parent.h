// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_LINUX_PARENT_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_LINUX_PARENT_H_

#include <cstdint>
#include <memory>
#include <optional>

#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "krypton_ui/abi/ui.h"
#include "ui/platform_window/extensions/native_interface_extension.h"

namespace krypton_ui {

class Module;

// One shell's hold on the Wayland window it draws in. Tells the module when the
// window comes, changes and goes, and passes on what the module asks of it.
// Several shells can hold the same window.
class LinuxParent final : public ui::NativeInterfaceExtension::Observer {
 public:
  // `shell` is empty until the module has filled it in, and again once the
  // module has destroyed it. Null when `window` can't hold the module.
  [[nodiscard]] static std::unique_ptr<LinuxParent>
  Create(const void* window, const KrShellUI& shell, const Module& module);
  LinuxParent(ui::NativeInterfaceExtension& window,
              const KrShellUI& shell,
              const Module& module);
  LinuxParent(const LinuxParent&) = delete;
  LinuxParent& operator=(const LinuxParent&) = delete;
  // Returns the keyboard to the page if this shell has it.
  ~LinuxParent() override;

  // KrBrowser.request_linux_parent_commit and linux_keyboard_changed.
  void RequestCommit(uint64_t generation);
  void SetKeyboard(uint64_t generation, uint32_t flags);
  [[nodiscard]] bool has_keyboard() const;

  // ui::NativeInterfaceExtension::Observer:
  void OnNativeInterfaceParentChanged(
      const ui::NativeInterfaceParent* parent) override;
  void OnNativeInterfaceKeyboardTaken(uint64_t generation) override;
  void OnNativeInterfaceDestroying() override;
  bool OnNativeInterfaceKey(const ui::KeyEvent& event) override;
  std::optional<gfx::Vector2dF> FindNativeInterfaceSurface(
      wl_surface* surface) override;

 private:
  void NotifyKeyboardTaken(uint64_t generation);

  raw_ptr<ui::NativeInterfaceExtension> window_;
  const raw_ref<const KrShellUI> shell_;
  const raw_ref<const Module> module_;
  base::WeakPtrFactory<LinuxParent> weak_factory_{this};
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_LINUX_PARENT_H_
