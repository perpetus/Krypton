// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_INTERFACE_THEME_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_INTERFACE_THEME_H_

#include <optional>
#include <string>

class PrefRegistrySimple;
class PrefService;
struct KrInterfaceTheme;

namespace krypton_ui {

// The look of the interface and the themes the user made. One preference holds
// both, so no window sees a new look with the old themes.
inline constexpr char kInterfaceThemePref[] =
    "krypton_ui.appearance.interface_theme";

struct InterfaceTheme {
  int look = 0;        // KrInterfaceLook; only the module interprets it.
  std::string themes;  // The module's own document.
};

void RegisterInterfaceThemePref(PrefRegistrySimple& registry);
// Empty for a record that must not be stored.
[[nodiscard]] std::optional<InterfaceTheme> CopyInterfaceTheme(
    const KrInterfaceTheme* record);
[[nodiscard]] InterfaceTheme ReadInterfaceTheme(const PrefService& prefs);
void WriteInterfaceTheme(PrefService& prefs, InterfaceTheme theme);

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_INTERFACE_THEME_H_
