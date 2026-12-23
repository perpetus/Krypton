// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_APP_KRYPTON_LAUNCH_RUNNING_BROWSER_H_
#define CHROME_APP_KRYPTON_LAUNCH_RUNNING_BROWSER_H_

#include "base/files/file_path.h"

namespace base {
class CommandLine;
}

namespace krypton_launch {

// The user data folder this launch asks for, after policy. Empty if unknown.
[[nodiscard]] base::FilePath LaunchUserDataDir(
    const base::CommandLine& command_line);

// Whether a browser already runs with that folder. This launch then only
// passes its command line on and exits, so preparing a window is wasted work.
// A miss is harmless: the browser itself makes the decision that counts.
[[nodiscard]] bool IsBrowserRunning(const base::FilePath& user_data_dir);

// Whether this process is about to open the browser's first window, so that
// preparing for one is worth it: not a child process, not a launch without a
// window, and no running browser to hand over to.
[[nodiscard]] bool OpensFirstWindow(const base::CommandLine& command_line);

}  // namespace krypton_launch

#endif  // CHROME_APP_KRYPTON_LAUNCH_RUNNING_BROWSER_H_
