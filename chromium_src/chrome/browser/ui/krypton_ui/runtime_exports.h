// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_RUNTIME_EXPORTS_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_RUNTIME_EXPORTS_H_

#include "krypton_ui/abi/ui.h"

namespace krypton_ui {

struct RuntimeExports {
  KrUiIsSupportedFn is_supported = nullptr;
  KrUiCreateFn create = nullptr;
  KrUiPlatformNameFn platform_name = nullptr;
  KrUiShutdownFn shutdown = nullptr;
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_RUNTIME_EXPORTS_H_
