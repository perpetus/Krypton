// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_MODULE_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_MODULE_H_

#include <cstddef>
#include <string>

#include "base/native_library.h"
#include "base/no_destructor.h"
#include "base/sequence_checker.h"
#include "base/types/expected.h"
#include "chrome/browser/ui/krypton_ui/runtime_exports.h"

namespace base {
class FilePath;
}

namespace krypton_ui {

// Process-lifetime loader. The interface owns process-global objects whose code
// must remain mapped even after the last browser window closes.
class Module {
 public:
  static Module& Get();
  Module(const Module&) = delete;
  Module& operator=(const Module&) = delete;

  // Whether ordinary windows use KryptonUI. Always true on Windows x64, where
  // a module that doesn't load is an error the user must see. The others are
  // still being ported: a window that the module can't draw there keeps
  // Chromium's own controls.
  [[nodiscard]] bool DrawsWindows();

  // Picks the interface that Initialize() loads. Has no effect afterwards: a
  // process keeps the one it started with.
  void PreferLegacy(bool legacy);
  // Whether the loaded interface is the legacy one. It can differ from the
  // preferred one, which Initialize() replaces when it can't be used.
  [[nodiscard]] bool legacy() const { return legacy_; }

  [[nodiscard]] base::expected<void, std::string> Initialize();
  [[nodiscard]] base::expected<KrShellUI, std::string> Create(
      void* window,
      const KrBrowser& browser,
      const KrTheme& initial_theme,
      bool hosted = false);
  void Destroy(KrShellUI& shell);

  // Terminal; call once at UI-thread shutdown, never on an ordinary close.
  [[nodiscard]] base::expected<void, std::string> Shutdown();

 private:
  friend class base::NoDestructor<Module>;
  friend class ModuleTest;
  Module();
  ~Module() = default;

  // Returns an error, or an empty string once the module's exports are ready.
  [[nodiscard]] std::string Load(const base::FilePath& path);

  // Intentionally not ScopedNativeLibrary: this module cannot be unloaded.
  base::NativeLibrary module_ = nullptr;
  RuntimeExports exports_;
  std::string initialization_error_;
  size_t shell_count_ = 0;
  bool legacy_ = false;
  bool attempted_ = false;
  bool shutdown_ = false;
  SEQUENCE_CHECKER(sequence_checker_);
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_MODULE_H_
