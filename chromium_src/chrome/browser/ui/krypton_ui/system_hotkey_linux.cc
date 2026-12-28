// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include <memory>
#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/stringprintf.h"
#include "base/values.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/ui/krypton_ui/system_hotkey.h"
#include "chrome/grit/generated_resources.h"
#include "components/prefs/pref_service.h"
#include "extensions/browser/pref_names.h"
#include "ui/aura/window.h"
#include "ui/aura/window_tree_host.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/base/accelerators/command.h"
#include "ui/base/accelerators/global_accelerator_listener/global_accelerator_listener.h"
#include "ui/base/l10n/l10n_util.h"

namespace krypton_ui {
namespace {

constexpr char kGroup[] = "krypton_quick_window";

// What the user answered for each shortcut. The desktop keeps one list for the
// whole program, so extension shortcuts share this preference.
class SavedAnswers final : public ui::GlobalAcceleratorListener::StateStore {
 public:
  base::DictValue Load() override {
    PrefService* prefs = Prefs();
    return prefs ? prefs->GetDict(kPref).Clone() : base::DictValue();
  }
  void Save(base::DictValue state) override {
    if (PrefService* prefs = Prefs()) {
      prefs->SetDict(kPref, std::move(state));
    }
  }

 private:
  static constexpr const char* kPref =
      extensions::pref_names::kGlobalShortcutsPortalState;

  // The listener outlives local state.
  static PrefService* Prefs() {
    return g_browser_process ? g_browser_process->local_state() : nullptr;
  }
};

// On Wayland the desktop owns the keys: the program offers a named command, and
// the user accepts or changes its keys in the desktop's own window.
class SystemHotkeyLinux final : public SystemHotkey {
 public:
  explicit SystemHotkeyLinux(base::RepeatingClosure pressed)
      : pressed_(std::move(pressed)) {}
  ~SystemHotkeyLinux() override {
    weak_factory_.InvalidateWeakPtrs();
    if (registered_) {
      ui::GlobalAcceleratorListener::GetInstance()->PruneStaleCommands();
    }
  }

  // SystemHotkey:
  bool Register(const ui::Accelerator& shortcut,
                gfx::NativeWindow window) override {
    auto* listener = ui::GlobalAcceleratorListener::GetInstance();
    if (!listener || !listener->IsRegistrationHandledExternally()) {
      return false;
    }
    // Only the first store counts, and it has to come before any command.
    listener->SetStateStore(std::make_unique<SavedAnswers>());
    // The desktop remembers the keys under this name, so other keys need
    // another name to be offered.
    const std::string name = base::StringPrintf(
        "quick-window-%d-%d", shortcut.key_code(), shortcut.modifiers());
    ui::Command command(
        name, l10n_util::GetStringUTF16(IDS_KRYPTON_SHORTCUT_QUICK_WINDOW),
        /*global=*/true);
    command.set_accelerator(shortcut);
    auto* host = window ? window->GetHost() : nullptr;
    listener->OnCommandsChanged(
        kGroup, /*profile_id=*/std::string(), {{name, command}},
        host ? host->GetAcceleratedWidget() : gfx::kNullAcceleratedWidget,
        base::BindRepeating(&SystemHotkeyLinux::OnCommand,
                            weak_factory_.GetWeakPtr()));
    registered_ = true;
    return true;
  }
  void Unregister() override {
    if (std::exchange(registered_, false)) {
      ui::GlobalAcceleratorListener::GetInstance()->OnAcceleratorGroupRemoved(
          kGroup, /*profile_id=*/std::string());
    }
  }

 private:
  void OnCommand(const std::string&, const std::string&) { pressed_.Run(); }

  const base::RepeatingClosure pressed_;
  bool registered_ = false;
  base::WeakPtrFactory<SystemHotkeyLinux> weak_factory_{this};
};

}  // namespace

std::unique_ptr<SystemHotkey> SystemHotkey::Create(
    base::RepeatingClosure pressed) {
  return std::make_unique<SystemHotkeyLinux>(std::move(pressed));
}

}  // namespace krypton_ui
