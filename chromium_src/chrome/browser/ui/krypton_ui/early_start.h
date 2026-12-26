// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_EARLY_START_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_EARLY_START_H_

class PrefService;

namespace krypton_ui {

// Loads KryptonUI as soon as the browser's threads run, while profiles and
// services are still starting. The module begins its graphics start-up on
// threads of its own when it loads, so the first window finds that work done
// or under way instead of waiting for all of it. Launches that open no
// browser window skip it. Local State says which interface to load, for a
// later load too.
//
// A failure isn't reported here: Module keeps it, and the first window shows
// it as before.
void StartEarly(bool headless, const PrefService& local_state);

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_EARLY_START_H_
