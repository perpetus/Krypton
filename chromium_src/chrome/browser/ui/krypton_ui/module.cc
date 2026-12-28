// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/module.h"

#include <utility>

#include "base/base_paths.h"
#include "base/check.h"
#include "base/files/file_path.h"
#include "base/logging.h"
#include "base/path_service.h"
#include "base/strings/stringprintf.h"
#include "base/trace_event/trace_event.h"
#include "build/build_config.h"
#include "chrome/app/krypton_launch/launch_markers.h"
#include "chrome/browser/ui/krypton_ui/native_client.h"
#include "chrome/browser/ui/krypton_ui/runtime_contract.h"
#include "krypton_ui/abi.h"

#if BUILDFLAG(IS_WIN)
#include <windows.h>
#endif

#if BUILDFLAG(IS_LINUX)
#include "chrome/browser/ui/krypton_ui/linux_host.h"
#include "chrome/browser/ui/krypton_ui/linux_window.h"
#include "ui/ozone/public/ozone_platform.h"
#include "ui/platform_window/extensions/native_interface_extension.h"
#endif

namespace krypton_ui {
namespace {

// Where the module is, from the directory of the browser's own code.
base::FilePath LibraryPath(const base::FilePath& directory, bool legacy) {
#if BUILDFLAG(IS_WIN)
  return directory.Append(legacy ? FILE_PATH_LITERAL("ui_legacy.dll")
                                 : FILE_PATH_LITERAL("ui.dll"));
#elif BUILDFLAG(IS_MAC)
  return directory.Append("Libraries").Append("libkrypton_ui.dylib");
#else
  return directory.Append("libkrypton_ui.so");
#endif
}

base::NativeLibrary OpenLibrary(const base::FilePath& path,
                                std::string& error) {
#if BUILDFLAG(IS_WIN)
  // base::LoadNativeLibrary() retries with a wider search, which could load
  // the module's dependencies from another program's directory.
  const HMODULE library = ::LoadLibraryExW(
      path.value().c_str(), nullptr,
      LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
  if (!library) {
    error = base::StringPrintf(
        "Cannot load KryptonUI (Windows error %lu). Repair the installation "
        "and verify the Windows App Runtime prerequisite.",
        ::GetLastError());
  }
  return library;
#else
  base::NativeLibraryLoadError reason;
  const base::NativeLibrary library = base::LoadNativeLibrary(path, &reason);
  if (!library) {
    error = "Cannot load KryptonUI: " + reason.ToString();
  }
  return library;
#endif
}

// A module that is still running may use the browser's connection to the window
// system from its own threads, so the browser must not close it.
void KeepWindowSystemConnection() {
#if BUILDFLAG(IS_LINUX)
  ui::KeepNativeInterfaceConnection();
#endif
}

}  // namespace

Module::Module() = default;

Module::~Module() = default;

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

bool Module::DrawsWindows() {
#if BUILDFLAG(IS_WIN) && defined(ARCH_CPU_X86_64)
  return true;
#elif BUILDFLAG(IS_WIN) || BUILDFLAG(IS_MAC)
  return Initialize().has_value();
#else
  // The module draws in Wayland windows only.
  return ui::OzonePlatform::GetInstance()
             ->GetPlatformRuntimeProperties()
             .supports_native_interface &&
         Initialize().has_value();
#endif
}

std::string Module::Load(const base::FilePath& path) {
  std::string error;
  const base::NativeLibrary handle = OpenLibrary(path, error);
  if (!handle) {
    return error;
  }
  const auto find = [handle](const char* name) {
    return base::GetFunctionPointerFromNativeLibrary(handle, name);
  };
  const RuntimeExports exports{
      reinterpret_cast<KrUiIsSupportedFn>(find("kr_ui_is_supported")),
      reinterpret_cast<KrUiCreateFn>(find("kr_ui_create")),
      reinterpret_cast<KrUiPlatformNameFn>(find("kr_ui_platform_name")),
      reinterpret_cast<KrUiShutdownFn>(find("kr_ui_shutdown")),
  };
  error = ValidateExports(exports);
  if (error.empty()) {
    module_ = handle;
    exports_ = exports;
#if BUILDFLAG(IS_LINUX)
    linux_host_ = std::make_unique<LinuxHost>(
        reinterpret_cast<KrUiConnectLinuxFn>(find("kr_ui_connect_linux")));
#endif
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
      initialization_error_ = Load(LibraryPath(directory, legacy_));
#if BUILDFLAG(IS_WIN)
      // The other interface is better than a browser that can't open a window.
      if (!initialization_error_.empty() &&
          Load(LibraryPath(directory, !legacy_)).empty()) {
        legacy_ = !legacy_;
        initialization_error_.clear();
      }
#endif
    }
    krypton_launch::MarkLaunch(krypton_launch::kMarkUiLoadEnd);
    LOG_IF(ERROR, !initialization_error_.empty()) << initialization_error_;
  }
  if (!initialization_error_.empty()) {
    return base::unexpected(initialization_error_);
  }
  return base::ok();
}

base::expected<KrShellUI, std::string> Module::Create(
    void* window,
    const KrBrowser& browser,
    const KrTheme& initial_theme,
    bool hosted) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  TRACE_EVENT0("browser", "KryptonUI.Create");
  if (auto result = Initialize(); !result.has_value()) {
    return base::unexpected(std::move(result.error()));
  }
  if (!IsUsableNativeWindow(window)) {
    return base::unexpected(
        "KryptonUI requires the window's owning UI thread.");
  }
  uint32_t flags = hosted ? KR_CREATE_HOSTED_SHELL : 0u;
#if BUILDFLAG(IS_LINUX)
  // The module copies this description and borrows the objects it names.
  KrLinuxWindow description =
      DescribeLinuxWindow(InterfaceOf(window)->GetNativeInterfaceParent());
  window = &description;
  flags |= KR_CREATE_LINUX_WINDOW;
#endif
  const KrCreateParams params{sizeof(KrCreateParams),
                              KR_UI_ABI_VERSION,
                              window,
                              &browser,
                              &initial_theme,
                              flags};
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

#if BUILDFLAG(IS_LINUX)
const KrLinuxModule& Module::linux_services() const {
  static constexpr KrLinuxModule kNone{};
  return linux_host_ ? linux_host_->module() : kNone;
}
#endif

base::expected<void, std::string> Module::Shutdown() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  TRACE_EVENT0("browser", "KryptonUI.Shutdown");
  if (shutdown_) {
    return base::ok();
  }
  if (shell_count_ != 0) {
    KeepWindowSystemConnection();
    return base::unexpected("KryptonUI still has live browser windows.");
  }
  shutdown_ = true;
  const bool stopped = !module_ || !initialization_error_.empty() ||
                       exports_.shutdown() == KR_OK;
#if BUILDFLAG(IS_LINUX)
  // The module stops using it no later than this, and a late clipboard answer
  // or setting must not reach the module any more.
  linux_host_.reset();
#endif
  if (!stopped) {
    KeepWindowSystemConnection();
    return base::unexpected("KryptonUI could not shut down its UI runtime.");
  }
  return base::ok();
}

}  // namespace krypton_ui
