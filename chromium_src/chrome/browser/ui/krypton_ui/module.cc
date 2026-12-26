// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/module.h"

#include <windows.h>

#include <utility>

#include "base/base_paths.h"
#include "base/check.h"
#include "base/files/file_path.h"
#include "base/path_service.h"
#include "base/strings/stringprintf.h"
#include "base/trace_event/trace_event.h"
#include "chrome/app/krypton_launch/launch_markers.h"
#include "chrome/browser/ui/krypton_ui/runtime_contract.h"
#include "krypton_ui/abi.h"

namespace krypton_ui {

Module::Module() = default;

Module& Module::Get() {
  static base::NoDestructor<Module> module;
  return *module;
}

void Module::PreferLegacy(bool legacy) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!attempted_) {
    legacy_ = legacy;
  }
}

std::string Module::Load(const base::FilePath& path) {
  const HMODULE handle = ::LoadLibraryExW(
      path.value().c_str(), nullptr,
      LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
  if (!handle) {
    return base::StringPrintf(
        "Cannot load KryptonUI (Windows error %lu). Repair the installation "
        "and verify the Windows App Runtime prerequisite.",
        ::GetLastError());
  }
  const RuntimeExports exports{
      reinterpret_cast<KrUiIsSupportedFn>(
          ::GetProcAddress(handle, "kr_ui_is_supported")),
      reinterpret_cast<KrUiCreateFn>(::GetProcAddress(handle, "kr_ui_create")),
      reinterpret_cast<KrUiPlatformNameFn>(
          ::GetProcAddress(handle, "kr_ui_platform_name")),
      reinterpret_cast<KrUiShutdownFn>(
          ::GetProcAddress(handle, "kr_ui_shutdown")),
  };
  std::string error(ValidateExports(exports));
  if (error.empty()) {
    module_ = handle;
    exports_ = exports;
  }
  return error;
}

base::expected<void, std::string> Module::Initialize() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  TRACE_EVENT0("browser", "KryptonUI.Initialize");
  if (shutdown_) {
    return base::unexpected("KryptonUI has already shut down.");
  }
  if (!attempted_) {
    attempted_ = true;
    krypton_launch::MarkLaunch(krypton_launch::kMarkUiLoadBegin);
    base::FilePath directory;
    // DIR_MODULE is the directory of krypton.dll in an installed versioned
    // binary directory, and of the host executable in a static developer build.
    if (!base::PathService::Get(base::DIR_MODULE, &directory)) {
      initialization_error_ = "Cannot locate Krypton's binary directory.";
    } else {
      const auto path = [&directory](bool legacy) {
        return directory.Append(legacy ? FILE_PATH_LITERAL("ui_legacy.dll")
                                       : FILE_PATH_LITERAL("ui.dll"));
      };
      initialization_error_ = Load(path(legacy_));
      // The other interface is better than a browser that can't open a window.
      if (!initialization_error_.empty() && Load(path(!legacy_)).empty()) {
        legacy_ = !legacy_;
        initialization_error_.clear();
      }
    }
    krypton_launch::MarkLaunch(krypton_launch::kMarkUiLoadEnd);
  }
  if (!initialization_error_.empty()) {
    return base::unexpected(initialization_error_);
  }
  return base::ok();
}

base::expected<KrShellUI, std::string> Module::Create(
    HWND window,
    const KrBrowser& browser,
    const KrTheme& initial_theme,
    bool hosted) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  TRACE_EVENT0("browser", "KryptonUI.Create");
  if (auto result = Initialize(); !result.has_value()) {
    return base::unexpected(std::move(result.error()));
  }
  if (!::IsWindow(window) ||
      ::GetWindowThreadProcessId(window, nullptr) != ::GetCurrentThreadId()) {
    return base::unexpected(
        "KryptonUI requires the window's owning UI thread.");
  }
  const KrCreateParams params{sizeof(KrCreateParams),
                              KR_UI_ABI_VERSION,
                              window,
                              &browser,
                              &initial_theme,
                              hosted ? KR_CREATE_HOSTED_SHELL : 0u};
  KrShellUI shell{};
  shell.struct_size = sizeof(shell);
  krypton_launch::MarkLaunch(krypton_launch::kMarkUiCreateBegin);
  const auto result = exports_.create(&params, &shell);
  krypton_launch::MarkLaunch(krypton_launch::kMarkUiCreateEnd);
  if (result != KR_OK) {
    return base::unexpected(
        base::StringPrintf("KryptonUI could not create this window (error %u).",
                           static_cast<unsigned>(result)));
  }
  // A module without presentation would draw a second frame over the window.
  const bool presentable =
      !hosted ||
      (KR_HAS_SLOT(&shell, KrShellUI, set_presented) && shell.set_presented);
  if (const auto error =
          presentable ? ValidateShell(shell)
                      : std::string_view("KryptonUI cannot host this profile.");
      !error.empty()) {
    if (KR_HAS_SLOT(&shell, KrShellUI, destroy) && shell.destroy &&
        KR_HAS_SLOT(&shell, KrShellUI, self) && shell.self) {
      shell.destroy(shell.self);
    }
    return base::unexpected(std::string(error));
  }
  ++shell_count_;
  return shell;
}

void Module::Destroy(KrShellUI& shell) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  TRACE_EVENT0("browser", "KryptonUI.Destroy");
  if (!shell.self) {
    return;
  }
  CHECK_GT(shell_count_, 0u);
  // Clear the host's instance before calling out, including during reentrancy.
  const auto instance = std::exchange(shell, KrShellUI{});
  instance.destroy(instance.self);
  --shell_count_;
}

base::expected<void, std::string> Module::Shutdown() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  TRACE_EVENT0("browser", "KryptonUI.Shutdown");
  if (shutdown_) {
    return base::ok();
  }
  if (shell_count_ != 0) {
    return base::unexpected("KryptonUI still has live browser windows.");
  }
  shutdown_ = true;
  if (module_ && initialization_error_.empty() &&
      exports_.shutdown() != KR_OK) {
    return base::unexpected("KryptonUI could not shut down its UI runtime.");
  }
  return base::ok();
}

}  // namespace krypton_ui
