// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_APP_KRYPTON_PROGRAM_NAMES_OLD_NAME_H_
#define CHROME_APP_KRYPTON_PROGRAM_NAMES_OLD_NAME_H_

#include <optional>

namespace krypton_program_names {

// Keeps old shortcuts working. When this program was started as chrome.exe,
// starts krypton.exe beside it with the same arguments, folder, window settings
// and inherited handles, and returns the exit code to leave with. Returns
// nothing when this is the browser, which goes on starting.
//
// For the browser process only, before it does anything else: until then no
// crash handler has started and the working folder is still the caller's. Uses
// plain Windows calls, because base isn't set up yet.
std::optional<int> StartBrowserFromOldName();

}  // namespace krypton_program_names

#endif  // CHROME_APP_KRYPTON_PROGRAM_NAMES_OLD_NAME_H_
