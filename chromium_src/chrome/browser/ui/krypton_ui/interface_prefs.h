// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_INTERFACE_PREFS_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_INTERFACE_PREFS_H_

namespace krypton_ui {

// Local State, because one interface serves the whole browser and has to be
// chosen before any profile loads. Applies at the next start.
inline constexpr char kLegacyInterfacePref[] = "krypton_ui.legacy_interface";

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_INTERFACE_PREFS_H_
