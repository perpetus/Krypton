// Copyright 2026 Krypton Authors
// Use of this source code is governed by the license in the LICENSE file.
#ifndef CHROME_BROWSER_WIN_KRYPTON_UPDATE_VERDICT_H_
#define CHROME_BROWSER_WIN_KRYPTON_UPDATE_VERDICT_H_

#include <string>

#include "base/version.h"

namespace krypton {

// What a signed version file means for this installation.
struct UpdateVerdict {
  enum class Kind {
    // Not authentic, out of date, or behind a file accepted earlier.
    kUnusable,
    // Authentic, but names a version older than the installed one.
    kOlder,
    kCurrent,
    kNewer,
  };
  Kind kind = Kind::kUnusable;
  base::Version version;
};

// Compares `envelope` with the installed version, with `accepted` (the newest
// file this browser accepted, may be empty) and with the updater's own record.
// Reads files and the registry, so call it off the UI thread.
UpdateVerdict JudgeUpdateHead(const std::string& envelope,
                              const std::string& accepted);

}  // namespace krypton

#endif  // CHROME_BROWSER_WIN_KRYPTON_UPDATE_VERDICT_H_
