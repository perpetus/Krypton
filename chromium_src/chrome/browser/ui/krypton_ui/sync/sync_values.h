// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_SYNC_SYNC_VALUES_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_SYNC_SYNC_VALUES_H_

#include <string>
#include <string_view>
#include <vector>

#include "chrome/browser/ui/krypton_ui/sync/krypton_sync.h"
#include "chrome/browser/ui/krypton_ui/sync/sync_journal.h"
#include "chrome/browser/ui/krypton_ui/sync/sync_types.h"

// Between the browser's values and the ones that the sync module borrows.
namespace krypton_ui {

[[nodiscard]] KsBytes BorrowSyncBytes(std::string_view text);
[[nodiscard]] std::string CopySyncBytes(const KsBytes& bytes);

[[nodiscard]] SyncOffer CopySyncOffer(const KsApply& apply);
[[nodiscard]] SyncReport CopySyncReport(const KsReport& report);
[[nodiscard]] std::vector<SyncRecord> CopySyncRecords(const KsRecord* records,
                                                      size_t count);
[[nodiscard]] std::vector<std::string> CopySyncKeys(const KsBytes* keys,
                                                    size_t count);

// A browser's state the way the module reads it. Borrows from `browser`.
class BorrowedSyncBrowser {
 public:
  explicit BorrowedSyncBrowser(const SyncBrowser& browser);
  ~BorrowedSyncBrowser();
  BorrowedSyncBrowser(const BorrowedSyncBrowser&) = delete;
  BorrowedSyncBrowser& operator=(const BorrowedSyncBrowser&) = delete;

  [[nodiscard]] const KsBrowser& get() const { return browser_; }

 private:
  std::vector<std::vector<KsField>> fields_;
  std::vector<std::vector<KsItem>> items_;
  std::vector<KsList> lists_;
  KsBrowser browser_;
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_SYNC_SYNC_VALUES_H_
