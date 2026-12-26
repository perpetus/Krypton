// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_START_WINDOW_RECORDER_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_START_WINDOW_RECORDER_H_

#include "build/build_config.h"

class BrowserView;

namespace krypton_ui {

#if BUILDFLAG(IS_WIN)
// Saves where a window is and a few of its colours, for the start window that
// the next launch shows (chrome/app/krypton_launch). Watches `view` until
// its widget goes away. Windows that must leave no trace, such as Incognito
// ones, and launches with unusual switches are ignored.
void RecordStartWindow(BrowserView& view);

// The user cleared browsing history: the last page's colour goes with it.
void ForgetStartWindowPage();
#else  // Only Windows has a start window.
inline void RecordStartWindow(BrowserView& view) {}
inline void ForgetStartWindowPage() {}
#endif

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_START_WINDOW_RECORDER_H_
