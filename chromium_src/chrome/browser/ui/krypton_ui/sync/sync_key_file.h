// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_SYNC_SYNC_KEY_FILE_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_SYNC_SYNC_KEY_FILE_H_

#include "crypto/process_bound_string.h"

namespace base {
class FilePath;
}

namespace krypton_ui {

enum class SyncKeyFile {
  kSaved,
  kFailed,
  // Nothing was written. Whoever can read the synced data could probably read
  // the file too, and then open the data with it.
  kBesideData,
};

// Writes `text`, which has the recovery key in it, to `path`. `data` is the
// folder that the synced data is in. Blocks.
[[nodiscard]] SyncKeyFile SaveSyncKey(const base::FilePath& path,
                                      const base::FilePath& data,
                                      const crypto::SecureString& text);

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_SYNC_SYNC_KEY_FILE_H_
