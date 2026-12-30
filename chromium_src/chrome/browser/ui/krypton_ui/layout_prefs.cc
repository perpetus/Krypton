// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/layout_prefs.h"

#include <cmath>
#include <cstdint>

#include "build/build_config.h"
#include "chrome/browser/ui/krypton_ui/essential_prefs.h"
#include "chrome/browser/ui/krypton_ui/interface_theme.h"
#include "chrome/browser/ui/krypton_ui/sync/sync_prefs.h"
#include "chrome/browser/ui/krypton_ui/workspace_prefs.h"
#include "components/pref_registry/pref_registry_syncable.h"
#include "components/prefs/pref_service.h"
#include "krypton_ui/abi.h"

namespace krypton_ui {
namespace {
constexpr char kWorkspaceSwipeDefaultsVersionPref[] =
    "krypton_ui.workspace_swipe_defaults_version";
constexpr int kWorkspaceSwipeDefaultsVersion = 1;
constexpr char kFramelessMigratedPref[] = "krypton_ui.frameless_migrated";
// Linux desktops ask the user before a program gets a system-wide shortcut.
// That question should come from turning the shortcut on, not from the first
// start.
constexpr int kDefaultLayoutFlags =
    KR_LAYOUT_WORKSPACE_SWIPE | KR_LAYOUT_MINIMAL_MARGINS |
    (BUILDFLAG(IS_LINUX) ? KR_LAYOUT_QUICK_WINDOW_GLOBAL_SHORTCUT_OFF : 0);
}  // namespace

void RegisterShortcutLocalState(PrefRegistrySimple* registry) {
  registry->RegisterDictionaryPref(kShortcutOverridesPref);
}

void RegisterProfilePrefs(user_prefs::PrefRegistrySyncable* registry) {
  RegisterWorkspacePrefs(registry);
  RegisterEssentialPrefs(registry);
  RegisterAppearanceProfilePrefs(registry);
  RegisterInterfaceThemePref(*registry);
  RegisterSyncPrefs(*registry);
  registry->RegisterListPref(kExtensionOrderPref);
  registry->RegisterBooleanPref(kLibraryMediaEnabledPref, false);
  registry->RegisterBooleanPref(kQuickWindowIntroDismissedPref, false);
  registry->RegisterBooleanPref(kGlancePromptAnsweredPref, false);
  registry->RegisterBooleanPref(kSplitFullAddressPref, false);
  registry->RegisterIntegerPref(kQuickWindowWidthPref, 1200);
  registry->RegisterIntegerPref(kQuickWindowHeightPref, 800);
  registry->RegisterIntegerPref(kLayoutFlagsPref, kDefaultLayoutFlags);
  registry->RegisterIntegerPref(kWorkspaceSwipeDefaultsVersionPref, 0);
  registry->RegisterBooleanPref(kFramelessMigratedPref, false);
  // Zero leaves the width to KryptonUI's default.
  registry->RegisterDoublePref(kSidebarWidthPref, 0);
}

void MigrateLayoutPrefs(PrefService& prefs) {
  if (!prefs.FindPreference(kLayoutFlagsPref)->IsUserModifiable()) {
    return;
  }
  const int flags = prefs.GetInteger(kLayoutFlagsPref);
  int migrated = flags;
  const bool migrate_swipes =
      prefs.GetInteger(kWorkspaceSwipeDefaultsVersionPref) <
      kWorkspaceSwipeDefaultsVersion;
  const bool migrate_frameless = !prefs.GetBoolean(kFramelessMigratedPref);
  if (migrate_swipes) {
    // An unset bit cannot distinguish the old default from an explicit choice.
    migrated |= KR_LAYOUT_WORKSPACE_SWIPE;
  }
  if (migrate_frameless && (flags & KR_LAYOUT_COMPACT_MODE)) {
    migrated |= KR_LAYOUT_FRAMELESS_MODE;
  }
  if (migrated != flags) {
    prefs.SetInteger(kLayoutFlagsPref, migrated);
  }
  if (migrate_swipes) {
    prefs.SetInteger(kWorkspaceSwipeDefaultsVersionPref,
                     kWorkspaceSwipeDefaultsVersion);
  }
  if (migrate_frameless) {
    prefs.SetBoolean(kFramelessMigratedPref, true);
  }
}

KrLayoutPrefs ReadLayoutPrefs(const PrefService& prefs) {
  return {sizeof(KrLayoutPrefs),
          static_cast<uint32_t>(prefs.GetInteger(kLayoutFlagsPref)),
          static_cast<float>(prefs.GetDouble(kSidebarWidthPref))};
}

void WriteLayoutPrefs(PrefService& prefs, const KrLayoutPrefs& layout) {
  if ((ReadLayoutPrefs(prefs).flags ^ layout.flags) &
      KR_LAYOUT_GLANCE_CROSS_SITE_OFF) {
    prefs.SetBoolean(kGlancePromptAnsweredPref, true);
  }
  prefs.SetInteger(kLayoutFlagsPref, static_cast<int>(layout.flags));
  if (std::isfinite(layout.sidebar_width) && layout.sidebar_width >= 0) {
    prefs.SetDouble(kSidebarWidthPref, layout.sidebar_width);
  }
}

}  // namespace krypton_ui
