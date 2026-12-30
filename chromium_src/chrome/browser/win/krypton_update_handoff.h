// Copyright 2026 Krypton Authors
// Use of this source code is governed by the license in the LICENSE file.
#ifndef CHROME_BROWSER_WIN_KRYPTON_UPDATE_HANDOFF_H_
#define CHROME_BROWSER_WIN_KRYPTON_UPDATE_HANDOFF_H_

#include <string>

namespace krypton {

enum class HandoffResult {
  // The updater took the version file and downloads the update by itself.
  kAccepted,
  // The updater already knows a newer file than this one.
  kRejected,
  // Another updater is working with its records. Worth another try soon.
  kBusy,
  kFailed,
};

// Gives the signed version file to the installed updater, which checks it again
// and downloads the update in the background. `automatic` lets the updater run
// at low priority and skip metered connections. Checks the updater's signature,
// writes a file and waits for a short-lived process: call it off the UI thread,
// where waiting is allowed.
HandoffResult HandOffUpdate(const std::string& envelope, bool automatic);

// Starts the updater without a version file. It then looks for an update by
// itself, in the way that also finds releases published without such a file.
// The same rules as for HandOffUpdate() apply.
bool LetUpdaterLook(bool automatic);

// True while an updater is downloading an update or waits for the browser to
// close. Cheap enough for any thread.
bool IsUpdaterRunning();

// Asks a waiting updater to open the browser again once it has finished. False
// when none is waiting.
bool RequestRelaunchAfterUpdate();

}  // namespace krypton

#endif  // CHROME_BROWSER_WIN_KRYPTON_UPDATE_HANDOFF_H_
