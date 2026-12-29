// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_PROBLEM_DIALOGS_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_PROBLEM_DIALOGS_H_

class BrowserWindowInterface;

namespace krypton_ui {

// Says that the interface failed and offers a restart. `interface_closed`
// means that the window has lost its controls. `browser` must have a live
// window. Call it outside the interface's callbacks.
void ShowProblemAlert(BrowserWindowInterface& browser, bool interface_closed);

// Shows the window that offers to send the crash dumps.
using CrashDumpOffer = void (*)(BrowserWindowInterface* browser);

// Offers what the last run left behind, one window after another: first to
// report an interface problem on GitHub, then `offer_dumps`. Does its work once
// per run.
void ShowLastRunReports(BrowserWindowInterface& browser,
                        bool crashed,
                        CrashDumpOffer offer_dumps);

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_PROBLEM_DIALOGS_H_
