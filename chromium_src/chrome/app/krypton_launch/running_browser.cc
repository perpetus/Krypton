// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/app/krypton_launch/running_browser.h"

#include <windows.h>

#include <algorithm>

#include "base/command_line.h"
#include "chrome/browser/policy/policy_path_parser.h"
#include "chrome/browser/win/chrome_process_finder.h"
#include "chrome/common/chrome_paths_internal.h"
#include "chrome/common/chrome_switches.h"

namespace krypton_launch {

base::FilePath LaunchUserDataDir(const base::CommandLine& command_line) {
  base::FilePath directory =
      command_line.GetSwitchValuePath(switches::kUserDataDir);
  if (directory.empty() && !chrome::GetDefaultUserDataDirectory(&directory)) {
    return base::FilePath();
  }
  policy::path_parser::CheckUserDataDirPolicy(&directory);
  return directory;
}

bool IsBrowserRunning(const base::FilePath& user_data_dir) {
  return !user_data_dir.empty() && FindRunningChromeWindow(user_data_dir);
}

bool OpensFirstWindow(const base::CommandLine& command_line) {
  static constexpr const char* kNoWindow[] = {
      // switches::kProcessType and switches::kHeadless, whose libraries the
      // launcher doesn't link.
      "type",
      "headless",
      switches::kHideIcons,
      switches::kMakeDefaultBrowser,
      switches::kNoStartupWindow,
      switches::kShowIcons,
      switches::kUninstall,
  };
  return std::ranges::none_of(kNoWindow,
                              [&command_line](const char* name) {
                                return command_line.HasSwitch(name);
                              }) &&
         !IsBrowserRunning(LaunchUserDataDir(command_line));
}

}  // namespace krypton_launch
