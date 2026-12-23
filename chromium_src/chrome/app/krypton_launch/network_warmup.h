// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_APP_KRYPTON_LAUNCH_NETWORK_WARMUP_H_
#define CHROME_APP_KRYPTON_LAUNCH_NETWORK_WARMUP_H_

namespace base {
class CommandLine;
}

namespace krypton_launch {

// While it starts, the browser asks Windows on its UI thread whether and how
// the computer is connected (net::NetworkChangeNotifierWin). Nearly all of that
// time goes to the first question in a process: loading the network location
// provider and connecting to its service.
//
// The launcher therefore asks the same question on a worker thread first and
// ignores the answer. The browser still asks for itself, so what it learns
// can't be early, stale or missing.
//
// Setting KRYPTON_NETWORK_WARMUP to 0 turns it off, to compare launches.

// Launcher only. Does nothing for launches that don't open a first window.
void StartNetworkWarmup(const base::CommandLine& command_line);

}  // namespace krypton_launch

#endif  // CHROME_APP_KRYPTON_LAUNCH_NETWORK_WARMUP_H_
