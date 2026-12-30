// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_SYNC_SYNC_MODULE_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_SYNC_SYNC_MODULE_H_

#include "chrome/browser/ui/krypton_ui/sync/krypton_sync.h"

namespace krypton_ui {

// Both functions read the disk, so never call them on the UI thread.

// Whether this copy of Krypton comes with the sync module.
[[nodiscard]] bool HasSyncModule();

// The module's functions, or null if it can't be used. The first call loads it,
// and nothing ever unloads it.
[[nodiscard]] const KsApi* LoadSyncModule();

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_SYNC_SYNC_MODULE_H_
