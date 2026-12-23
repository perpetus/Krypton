// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/app/krypton_program_names/old_name.h"

#include <windows.h>

#include <string>
#include <string_view>

#include "base/files/file_path.h"
#include "chrome/app/krypton_launch/launch_markers.h"
#include "chrome/app/krypton_program_names/buildflags.h"
#include "chrome/chrome_elf/chrome_elf_main.h"
#include "chrome/common/chrome_constants.h"

namespace krypton_program_names {
namespace {

constexpr wchar_t kOldName[] = L"chrome.exe";

base::FilePath OwnPath() {
  std::wstring path(32768, L'\0');
  const DWORD length = ::GetModuleFileNameW(nullptr, path.data(),
                                            static_cast<DWORD>(path.size()));
  path.resize(length < path.size() ? length : 0);
  return base::FilePath(path);
}

// The arguments exactly as they were given. Windows ends the program name at
// the next quote if it starts with one, and otherwise at the first space.
std::wstring_view Arguments(std::wstring_view command_line) {
  const bool quoted = command_line.starts_with(L'"');
  const size_t end =
      quoted ? command_line.find(L'"', 1) : command_line.find_first_of(L" \t");
  return end == std::wstring_view::npos
             ? std::wstring_view()
             : command_line.substr(quoted ? end + 1 : end);
}

}  // namespace

std::optional<int> StartBrowserFromOldName() {
  if constexpr (!BUILDFLAG(KRYPTON_PROGRAM_NAMES)) {
    return std::nullopt;
  }
  const base::FilePath self = OwnPath();
  if (!base::FilePath::CompareEqualIgnoreCase(self.BaseName().value(),
                                              kOldName)) {
    return std::nullopt;
  }
  krypton_launch::MarkLaunch("old-name-begin");

  // chrome_elf.dll noted in the registry that it began to set up the blocking
  // of third-party libraries. Left there, that would read as a crash, and
  // krypton.exe would start without the blocking.
  ::SignalChromeElf();

  const base::FilePath browser =
      self.DirName().Append(chrome::kBrowserProcessExecutableName);
  std::wstring command_line = L"\"" + browser.value() + L"\"";
  command_line += Arguments(::GetCommandLineW());

  // Also carries the shortcut that was used and how its window should open. The
  // reserved fields are only valid for this process.
  STARTUPINFOW startup{.cb = sizeof(startup)};
  ::GetStartupInfoW(&startup);
  startup.lpReserved = nullptr;
  startup.cbReserved2 = 0;
  startup.lpReserved2 = nullptr;

  PROCESS_INFORMATION process{};
  if (!::CreateProcessW(browser.value().c_str(), command_line.data(), nullptr,
                        nullptr, /*bInheritHandles=*/TRUE, 0, nullptr, nullptr,
                        &startup, &process)) {
    // Going on as chrome.exe would start renderers without the rule that only
    // allows Microsoft-signed libraries, which looks at the program's name.
    return static_cast<int>(::GetLastError());
  }
  ::AllowSetForegroundWindow(process.dwProcessId);
  ::CloseHandle(process.hThread);
  ::CloseHandle(process.hProcess);
  krypton_launch::MarkLaunch("old-name-end");
  return 0;
}

}  // namespace krypton_program_names
