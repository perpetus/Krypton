// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/app/krypton_launch/start_window_client.h"

#include <algorithm>
#include <string>
#include <string_view>

#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/no_destructor.h"
#include "base/task/thread_pool.h"
#include "chrome/app/krypton_launch/start_window_messages.h"
#include "chrome/app/krypton_launch/start_window_record.h"
#include "chrome/common/chrome_switches.h"

namespace krypton_launch {
namespace {

bool g_startup_opened_window = false;
bool g_may_record = true;

HWND FindStartWindow() {
  HWND window = nullptr;
  while ((window = ::FindWindowExW(nullptr, window, kStartWindowClass,
                                   nullptr)) != nullptr) {
    DWORD process = 0;
    if (::GetWindowThreadProcessId(window, &process) &&
        process == ::GetCurrentProcessId()) {
      return window;
    }
  }
  return nullptr;
}

// Never waits: the start window's thread may be busy, and it must not matter.
void Post(UINT message, WPARAM wparam = 0) {
  if (const HWND window = FindStartWindow()) {
    ::PostMessageW(window, message, wparam, 0);
  }
}

// The launch as Windows received it. The browser appends its own switches to
// base::CommandLine::ForCurrentProcess() while it starts.
const base::CommandLine& LaunchCommandLine() {
  static const base::NoDestructor<base::CommandLine> command_line(
      base::CommandLine::FromString(::GetCommandLineW()));
  return *command_line;
}

}  // namespace

bool HasStartWindow() {
  return FindStartWindow() != nullptr;
}

uint32_t StartWindowPageColor() {
  const HWND window = FindStartWindow();
  return window ? static_cast<uint32_t>(reinterpret_cast<uintptr_t>(
                      ::GetPropW(window, kStartWindowPageColor)))
                : 0;
}

void AdoptStartWindow(HWND browser) {
  Post(kStartWindowAdopt, reinterpret_cast<WPARAM>(browser));
}

void StartWindowControlsReady() {
  Post(kStartWindowControlsReady);
}

void StartWindowPageReady() {
  Post(kStartWindowPageReady);
}

void CancelStartWindow() {
  Post(kStartWindowCancel);
}

bool IsOrdinaryLaunch() {
  // Switches from shortcuts, links, startup entries, the installer and the
  // browser's own restarts. They change neither the user data folder nor how
  // windows look.
  static constexpr std::string_view kOrdinary[] = {
      switches::kFromInstaller,        switches::kNoStartupWindow,
      switches::kProfileDirectory,     switches::kRestart,
      switches::kRestoreLastSession,   switches::kSourceShortcutLocation,
      switches::kSourceSingleArgument, switches::kStartupForegroundLaunch,
      switches::kWaitForParentHandle,  switches::kWinJumplistAction,
  };
  static const bool ordinary = std::ranges::all_of(
      LaunchCommandLine().GetSwitches(), [](const auto& entry) {
        // Startup entries also carry Windows' own /prefetch:N.
        return std::ranges::contains(kOrdinary,
                                     std::string_view(entry.first)) ||
               entry.first.starts_with("prefetch:");
      });
  return ordinary;
}

void StartupOpenedWindow() {
  g_startup_opened_window = true;
}

void FinishStartup() {
  if (g_startup_opened_window) {
    return;
  }
  CancelStartWindow();
  // Background starts have no window by design and say nothing about the next
  // launch, and unusual ones may not touch the record at all.
  if (IsOrdinaryLaunch() &&
      !LaunchCommandLine().HasSwitch(switches::kNoStartupWindow)) {
    g_may_record = false;
    base::ThreadPool::PostTask(
        FROM_HERE,
        {base::MayBlock(), base::TaskShutdownBehavior::BLOCK_SHUTDOWN},
        base::BindOnce(&EraseRecord));
  }
}

bool MayRecordWindows() {
  return g_may_record && IsOrdinaryLaunch();
}

}  // namespace krypton_launch
