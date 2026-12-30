// Copyright 2026 Krypton Authors
// Use of this source code is governed by the license in the LICENSE file.
#ifndef CHROME_BROWSER_WIN_KRYPTON_UPDATE_PATHS_H_
#define CHROME_BROWSER_WIN_KRYPTON_UPDATE_PATHS_H_

#include <optional>

#include "base/files/file_path.h"

namespace krypton {

// The folder with the updater's records. Nothing for a browser that
// KryptonSetup didn't install, such as one started from a build folder.
std::optional<base::FilePath> UpdateDirectory();

// The updater program that belongs to the running version.
std::optional<base::FilePath> UpdaterProgram();

// True when this browser is installed and its updater is there. Looks at the
// disk, so call it off the UI thread.
bool CanUpdateItself();

}  // namespace krypton

#endif  // CHROME_BROWSER_WIN_KRYPTON_UPDATE_PATHS_H_
