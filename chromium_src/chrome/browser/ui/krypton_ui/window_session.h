// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_WINDOW_SESSION_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_WINDOW_SESSION_H_

#include <memory>
#include <optional>
#include <string>

#include "base/memory/raw_ptr_exclusion.h"
#include "base/memory/raw_ref.h"
#include "base/types/expected.h"
#include "build/build_config.h"
#include "chrome/browser/ui/krypton_ui/deferred_commands.h"
#include "chrome/browser/ui/krypton_ui/window_geometry.h"
#include "krypton_ui/abi/core/window.h"
#include "krypton_ui/abi/ui.h"

namespace krypton_ui {

class LinuxParent;
class Module;

// One browser window's native UI lifetime. Its browser callback context must
// outlive this object. Close before destroying the parent window or observers.
class WindowSession {
 public:
  WindowSession(Module& module,
                scoped_refptr<base::SequencedTaskRunner> task_runner);
  ~WindowSession();
  WindowSession(const WindowSession&) = delete;
  WindowSession& operator=(const WindowSession&) = delete;

  [[nodiscard]] base::expected<void, std::string> Initialize(
      void* parent,
      const KrBrowser& browser,
      const KrTheme& initial_theme,
      bool hosted = false);
  void Close();
  // Shows or hides this shell over a frame shared by several profiles.
  void SetPresented(bool presented);
  [[nodiscard]] bool Defer(base::OnceClosure command);
  [[nodiscard]] base::expected<bool, std::string> UpdateWindowState(
      uint32_t flags);

  [[nodiscard]] const KrShellUI* api() const {
    return state_ == State::kActive ? &ui_ : nullptr;
  }
#if BUILDFLAG(IS_LINUX)
  // The window as the module's borrowed parent. Null before Initialize() and
  // after Close().
  [[nodiscard]] LinuxParent* linux_parent() const {
    return linux_parent_.get();
  }
#endif
  [[nodiscard]] WindowGeometry& geometry() { return geometry_; }
  [[nodiscard]] const WindowGeometry& geometry() const { return geometry_; }
  [[nodiscard]] base::WeakPtr<WindowSession> GetWeakPtr() {
    return weak_factory_.GetWeakPtr();
  }

 private:
  enum class State { kNew, kActive, kClosed };

  const raw_ref<Module> module_;
  DeferredCommands commands_;
  // A window handle rather than memory on Windows, so never a raw_ptr.
  RAW_PTR_EXCLUSION void* parent_ = nullptr;
  KrShellUI ui_{};
#if BUILDFLAG(IS_LINUX)
  std::unique_ptr<LinuxParent> linux_parent_;  // Reads `ui_`.
#endif
  State state_ = State::kNew;
  WindowGeometry geometry_;
  std::optional<KrWindowState> previous_state_;
  SEQUENCE_CHECKER(sequence_checker_);
  base::WeakPtrFactory<WindowSession> weak_factory_{this};
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_WINDOW_SESSION_H_
