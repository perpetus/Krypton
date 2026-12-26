// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_APP_KRYPTON_LAUNCH_LAUNCH_MARKERS_H_
#define CHROME_APP_KRYPTON_LAUNCH_LAUNCH_MARKERS_H_

#include "build/build_config.h"

namespace krypton_launch {

// Startup milestones for timing a launch from outside the browser. Set
// KRYPTON_LAUNCH_MARKERS to the absolute path of a file; each marker appends
// one line: process ID, milliseconds since the process was created, name.
// Without the variable a marker is one comparison.
//
// Child processes inherit the variable, so mark only from browser-process code.
//
// To compare launches in one build, these variables turn a step off when 0:
// KRYPTON_GRAPHICS_WARMUP, KRYPTON_NETWORK_WARMUP, KRYPTON_EARLY_UI_START and
// KRYPTON_START_WINDOW.
//
// Only Windows has markers and launch steps to turn off.
inline constexpr char kMarkGraphicsBegin[] = "graphics-warmup-begin";
inline constexpr char kMarkGraphicsEnd[] = "graphics-warmup-end";
inline constexpr char kMarkNetworkBegin[] = "network-warmup-begin";
inline constexpr char kMarkNetworkEnd[] = "network-warmup-end";
inline constexpr char kMarkStartWindowShown[] = "start-window-shown";
inline constexpr char kMarkStartWindowGone[] = "start-window-gone";
inline constexpr char kMarkMainLoopPreparing[] = "main-loop-preparing";
inline constexpr char kMarkUiLoadBegin[] = "ui-load-begin";
inline constexpr char kMarkUiLoadEnd[] = "ui-load-end";
inline constexpr char kMarkUiCreateBegin[] = "ui-create-begin";
inline constexpr char kMarkUiCreateEnd[] = "ui-create-end";
inline constexpr char kMarkWindowShown[] = "window-shown";
inline constexpr char kMarkWindowPresented[] = "window-presented";
inline constexpr char kMarkControlsReady[] = "controls-ready";
inline constexpr char kMarkPagePainted[] = "page-painted";

#if BUILDFLAG(IS_WIN)
[[nodiscard]] bool LaunchMarkersEnabled();
void MarkLaunch(const char* name);

[[nodiscard]] bool IsLaunchStepOff(const wchar_t* variable);
#else
[[nodiscard]] inline bool LaunchMarkersEnabled() {
  return false;
}
inline void MarkLaunch(const char* name) {}

[[nodiscard]] inline bool IsLaunchStepOff(const wchar_t* variable) {
  return false;
}
#endif

}  // namespace krypton_launch

#endif  // CHROME_APP_KRYPTON_LAUNCH_LAUNCH_MARKERS_H_
