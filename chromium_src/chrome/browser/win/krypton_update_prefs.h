// Copyright 2026 Krypton Authors
// Use of this source code is governed by the license in the LICENSE file.
#ifndef CHROME_BROWSER_WIN_KRYPTON_UPDATE_PREFS_H_
#define CHROME_BROWSER_WIN_KRYPTON_UPDATE_PREFS_H_

namespace krypton {

// Local State dictionary: when the browser last looked for an update, when it
// looks next, and the newest signed version file it accepted.
inline constexpr char kUpdateCheckPref[] = "krypton.update_check";

}  // namespace krypton

#endif  // CHROME_BROWSER_WIN_KRYPTON_UPDATE_PREFS_H_
