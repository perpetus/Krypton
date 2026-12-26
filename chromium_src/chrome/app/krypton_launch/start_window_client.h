// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_APP_KRYPTON_LAUNCH_START_WINDOW_CLIENT_H_
#define CHROME_APP_KRYPTON_LAUNCH_START_WINDOW_CLIENT_H_

#include "build/build_config.h"

#if BUILDFLAG(IS_WIN)
#include <windows.h>

#include <cstdint>
#endif

namespace krypton_launch {

#if BUILDFLAG(IS_WIN)

// The browser's side of the start window (start_window.h). UI thread only.
// Every call is a no-op when this process shows none.

[[nodiscard]] bool HasStartWindow();
// The page colour in the drawing, 0xFFRRGGBB, or 0.
[[nodiscard]] uint32_t StartWindowPageColor();
// Puts the start window above `browser`, which should not be visible yet.
void AdoptStartWindow(HWND browser);
void StartWindowControlsReady();
void StartWindowPageReady();
void CancelStartWindow();

// Whether this process was launched the ordinary way: by the user, a link or
// the browser itself. Launches with any other switch, such as a separate user
// data folder, never show a start window and must not save one either.
[[nodiscard]] bool IsOrdinaryLaunch();

// Records that startup opened a browser window.
void StartupOpenedWindow();
// Startup is over. If it opened no browser window, as when it asks for a
// profile, a start window only misleads: this removes it, erases the record
// and keeps this process from saving another.
void FinishStartup();

// Whether this process may save its windows for the next launch.
[[nodiscard]] bool MayRecordWindows();

#else  // Only Windows has a start window.

inline void FinishStartup() {}

#endif  // BUILDFLAG(IS_WIN)

}  // namespace krypton_launch

#endif  // CHROME_APP_KRYPTON_LAUNCH_START_WINDOW_CLIENT_H_
