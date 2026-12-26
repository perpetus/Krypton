// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_APP_KRYPTON_LAUNCH_GRAPHICS_WARMUP_H_
#define CHROME_APP_KRYPTON_LAUNCH_GRAPHICS_WARMUP_H_

#include "build/build_config.h"

namespace base {
class CommandLine;
}

namespace krypton_launch {

// The first Direct3D 11 device in a process loads and starts the graphics
// driver, which takes some drivers a quarter of a second of processor time.
// The interface and Windows' own title bar both need a device before the first
// window can show, and Direct3D makes every caller wait for that first load.
//
// The launcher therefore creates a device of its own on a worker thread, before
// it even reads krypton.dll, and keeps it so the driver stays loaded. Nothing
// waits for it or uses it, and a failure changes nothing.
//
// Setting KRYPTON_GRAPHICS_WARMUP to 0 turns it off, to compare launches.

// Launcher only. Does nothing for child processes and for launches that open
// no window or hand over to a running browser.
void StartGraphicsWarmup(const base::CommandLine& command_line);

// Launcher only. Whether the worker still loads the driver or holds its device.
// Unloading modules underneath it isn't safe, so a process that leaves this
// early must end without running their exit code.
[[nodiscard]] bool IsGraphicsWarmupActive();

// Browser only. Startup is over: the first window has devices of its own, or
// there is none. Lets the worker release its device and end.
#if BUILDFLAG(IS_WIN)
void ReleaseGraphicsWarmup();
#else
inline void ReleaseGraphicsWarmup() {}
#endif

}  // namespace krypton_launch

#endif  // CHROME_APP_KRYPTON_LAUNCH_GRAPHICS_WARMUP_H_
