// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_APP_KRYPTON_LAUNCH_START_WINDOW_H_
#define CHROME_APP_KRYPTON_LAUNCH_START_WINDOW_H_

namespace base {
class CommandLine;
}

namespace krypton_launch {

// Shows a drawing of the last browser window while the browser loads, if one
// was saved and still fits this launch. Returns at once: a thread of its own
// reads the record, draws and later hands over to the real window.
//
// Call it once, before loading the browser. It does nothing for child
// processes, when a browser already runs, and for any launch that isn't plain:
// other switches, links and files can all open something else.
void ShowStartWindow(const base::CommandLine& command_line);

// The browser returned, perhaps without ever opening a window: another copy may
// have taken over, or an update restarted it. That is not a crash, so the next
// launch keeps its start window.
void EndStartWindow();

}  // namespace krypton_launch

#endif  // CHROME_APP_KRYPTON_LAUNCH_START_WINDOW_H_
