// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/early_start.h"

#include <algorithm>
#include <tuple>

#include "base/command_line.h"
#include "build/build_config.h"
#include "chrome/app/krypton_launch/launch_markers.h"
#include "chrome/browser/ui/krypton_ui/interface_prefs.h"
#include "chrome/browser/ui/krypton_ui/module.h"
#include "chrome/common/chrome_switches.h"
#include "components/prefs/pref_service.h"

namespace krypton_ui {

void StartEarly(bool headless, const PrefService& local_state) {
  krypton_launch::MarkLaunch(krypton_launch::kMarkMainLoopPreparing);
  Module::Get().PreferLegacy(local_state.GetBoolean(kLegacyInterfacePref));
  // Background starts, web apps and the installer's chores have no Krypton
  // window. If one opens later, it loads the module then.
  static constexpr const char* kNoWindow[] = {
      switches::kApp,
      switches::kAppId,
      switches::kMakeDefaultBrowser,
      switches::kNoStartupWindow,
#if BUILDFLAG(IS_WIN)
      switches::kHideIcons,
      switches::kShowIcons,
      switches::kUninstall,
#endif
  };
  const auto& command_line = *base::CommandLine::ForCurrentProcess();
  if (headless || krypton_launch::IsLaunchStepOff(L"KRYPTON_EARLY_UI_START") ||
      std::ranges::any_of(kNoWindow, [&command_line](const char* name) {
        return command_line.HasSwitch(name);
      })) {
    return;
  }
  std::ignore = Module::Get().Initialize();
}

}  // namespace krypton_ui
