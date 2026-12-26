// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.
#ifndef CHROME_BROWSER_UI_KRYPTON_UI_SYSTEM_ENERGY_SAVER_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_SYSTEM_ENERGY_SAVER_H_

#include "build/build_config.h"
#include "chrome/browser/performance_manager/public/user_tuning/battery_saver_mode_manager.h"

namespace krypton_ui {

// Whether the system's own energy saver asks apps to pause background work.
// Only Windows reports one; the browser's battery saver is separate.
inline bool IsSystemEnergySaverActive(
    const performance_manager::user_tuning::BatterySaverModeManager& manager) {
#if BUILDFLAG(IS_WIN)
  return manager.IsWindowsEnergySaverActive();
#else
  return false;
#endif
}

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_SYSTEM_ENERGY_SAVER_H_
