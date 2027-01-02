// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_LAYOUT_PREFS_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_LAYOUT_PREFS_H_

class PrefRegistrySimple;
class PrefService;
struct KrLayoutPrefs;
struct KrAppearancePrefs;

namespace user_prefs {
class PrefRegistrySyncable;
}

namespace krypton_ui {

// The shell layout belongs to the profile, so every window shows the same one.
inline constexpr char kLayoutFlagsPref[] = "krypton_ui.layout_flags";
inline constexpr char kExtensionOrderPref[] = "krypton_ui.extension_order";
inline constexpr char kSidebarWidthPref[] = "krypton_ui.sidebar_width";
inline constexpr char kColorSchemePref[] = "krypton_ui.appearance.color_scheme";
inline constexpr char kMenuMaterialPref[] =
    "krypton_ui.appearance.menu_material";
inline constexpr char kWindowMaterialPref[] =
    "krypton_ui.appearance.window_material";
inline constexpr char kAppearanceFlagsPref[] = "krypton_ui.appearance.flags";
// Whether the profile has its choice between the two new tab pages.
inline constexpr char kNewTabPageDecidedPref[] =
    "krypton_ui.appearance.new_tab_page_decided";
inline constexpr char kAgentChatNewTabOverridePref[] =
    "krypton_ui.appearance.agent_chat_new_tab_overridden";
inline constexpr char kIconPackPref[] = "krypton_ui.appearance.icon_pack";
inline constexpr char kGlassModePref[] = "krypton_ui.appearance.glass_mode";
inline constexpr char kInterfaceFontPref[] =
    "krypton_ui.appearance.interface_font";
inline constexpr char kCornerStylePref[] = "krypton_ui.appearance.corner_style";
inline constexpr char kRowHeightPref[] = "krypton_ui.appearance.row_height";
inline constexpr char kReduceMotionPref[] =
    "krypton_ui.appearance.reduce_motion";
inline constexpr char kAnimationSpeedPref[] =
    "krypton_ui.appearance.animation_speed";
inline constexpr char kInterfaceFontSizePref[] =
    "krypton_ui.appearance.interface_font_size";
inline constexpr char kChromeOpacityPref[] =
    "krypton_ui.appearance.chrome_opacity";
inline constexpr char kLibraryMediaEnabledPref[] =
    "krypton_ui.library.media_enabled";

inline constexpr char kShortcutOverridesPref[] =
    "krypton_ui.shortcut_overrides";
inline constexpr char kGlancePromptAnsweredPref[] =
    "krypton_ui.glance_cross_site_prompt_answered";
// Whether the bars over split pages show whole addresses.
inline constexpr char kSplitFullAddressPref[] = "krypton_ui.split.full_address";
inline constexpr char kQuickWindowIntroDismissedPref[] =
    "krypton_ui.quick_window.intro_dismissed";
inline constexpr char kQuickWindowWidthPref[] = "krypton_ui.quick_window.width";
inline constexpr char kQuickWindowHeightPref[] =
    "krypton_ui.quick_window.height";

void RegisterShortcutLocalState(PrefRegistrySimple* registry);
void RegisterProfilePrefs(user_prefs::PrefRegistrySyncable* registry);
void RegisterAppearanceProfilePrefs(user_prefs::PrefRegistrySyncable* registry);
void MigrateLayoutPrefs(PrefService& prefs);
// Profiles from before Krypton had a new tab page of its own keep the standard
// one.
void KeepStandardNewTabPage(PrefService& prefs, bool new_profile);
KrLayoutPrefs ReadLayoutPrefs(const PrefService& prefs);
void WriteLayoutPrefs(PrefService& prefs, const KrLayoutPrefs& layout);
KrAppearancePrefs ReadAppearancePrefs(const PrefService& prefs,
                                      bool agent_enabled = false);
bool WriteAppearancePrefs(PrefService& prefs,
                          const KrAppearancePrefs* appearance,
                          bool agent_enabled = false);

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_LAYOUT_PREFS_H_
