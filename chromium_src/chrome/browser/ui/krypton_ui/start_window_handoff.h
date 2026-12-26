// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_START_WINDOW_HANDOFF_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_START_WINDOW_HANDOFF_H_

#include "build/build_config.h"

class BrowserView;

namespace krypton_ui {

// Replaces the launcher's start window (chrome/app/krypton_launch) with
// the first real browser window: the drawing stays above it until its controls
// are on screen, then fades. Call this for every ordinary window once Chromium
// has set it up and before it shows; only the first one in a process counts.
//
// It never activates, focuses, moves or shows a window.
#if BUILDFLAG(IS_WIN)
void HandOffStartWindow(BrowserView& view);
#else
inline void HandOffStartWindow(BrowserView& view) {}
#endif

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_START_WINDOW_HANDOFF_H_
