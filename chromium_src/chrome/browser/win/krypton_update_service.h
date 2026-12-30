// Copyright 2026 Krypton Authors
// Use of this source code is governed by the license in the LICENSE file.
#ifndef CHROME_BROWSER_WIN_KRYPTON_UPDATE_SERVICE_H_
#define CHROME_BROWSER_WIN_KRYPTON_UPDATE_SERVICE_H_

namespace krypton {
// Starts looking for updates now and then, a while after the browser started.
// The updater is a program of its own. It runs only when there is an update,
// downloads it and waits for the browser to close before installing it.
void MaybeStartSignedUpdater();
// Returns true when the verified helper owns a pending update and will reopen
// the browser after applying it. The browser should then exit without its own
// immediate relaunch, so executable locks can actually be released.
bool PrepareSignedUpdateRelaunch();
}  // namespace krypton

#endif  // CHROME_BROWSER_WIN_KRYPTON_UPDATE_SERVICE_H_
