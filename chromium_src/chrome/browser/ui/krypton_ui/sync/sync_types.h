// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_SYNC_SYNC_TYPES_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_SYNC_SYNC_TYPES_H_

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "chrome/browser/ui/krypton_ui/sync/krypton_sync.h"
#include "crypto/process_bound_string.h"

// What the browser and the sync module tell each other, as values that can move
// between sequences. The fields mean the same as in krypton_sync.h.
namespace krypton_ui {

struct SyncItem {
  uint64_t id = 0;
  std::map<uint32_t, std::string> fields;
  bool operator==(const SyncItem&) const = default;
};

struct SyncList {
  uint64_t next_id = 0;
  std::vector<SyncItem> items;
};

using SyncLists = std::map<KsKind, SyncList>;

struct SyncBrowser {
  uint64_t revision = 0;
  uint64_t applied = 0;
  SyncLists lists;
};

struct SyncOffer {
  uint64_t number = 0;
  uint64_t expects = 0;
  uint64_t revision = 0;
  SyncLists lists;
};

struct SyncDevice {
  std::string id;
  std::string name;
  bool is_me = false;
};

struct SyncReport {
  uint32_t phase = KS_SETTING_UP;
  uint32_t problem = KS_NO_PROBLEM;
  std::string code;
  bool is_current = false;
  bool needs_key = false;
  crypto::SecureString recovery_key;
  std::vector<SyncDevice> devices;
};

// Where the data is, or would go, in a folder that the user picked.
struct SyncFolder {
  base::FilePath path;
  bool has_data = false;
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_SYNC_SYNC_TYPES_H_
