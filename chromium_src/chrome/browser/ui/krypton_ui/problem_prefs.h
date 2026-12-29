// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_PROBLEM_PREFS_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_PROBLEM_PREFS_H_

namespace krypton_ui {

// Interface problems the user doesn't want to hear about again, by source
// location. Local State, because one interface serves every profile.
inline constexpr char kMutedProblemsPref[] = "krypton_ui.muted_problems";

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_PROBLEM_PREFS_H_
