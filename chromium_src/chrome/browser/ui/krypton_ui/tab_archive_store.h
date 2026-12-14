// Copyright 2026 The Krypton Authors
// Use of this source code is governed by GPL-3.0 license in LICENSE.
#ifndef CHROME_BROWSER_UI_KRYPTON_UI_TAB_ARCHIVE_STORE_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_TAB_ARCHIVE_STORE_H_

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/functional/function_ref.h"
#include "base/time/time.h"
#include "components/sessions/core/serialized_navigation_entry.h"
#include "url/gurl.h"

namespace krypton_ui {

inline constexpr base::TimeDelta kTabArchiveRetention = base::Days(30);

struct ArchivedTab {
  std::string id;
  uint64_t space = 0;
  std::string catalog;
  base::Time archived;
  base::Time last_active;
  int selected_navigation = 0;
  std::vector<sessions::SerializedNavigationEntry> navigations;
};

struct ArchivedTabSummary {
  std::string id;
  GURL url;
  std::u16string title;
  base::Time archived;
};

// File reads and writes are confined to the profile's archive worker sequence.
class TabArchiveStore {
 public:
  explicit TabArchiveStore(base::FilePath profile_directory);
  ~TabArchiveStore();

  std::vector<ArchivedTabSummary> Index() const;
  bool Add(ArchivedTab tab);
  bool Finalize(const std::string& id, bool closed);
  bool Erase(const std::string& id);
  bool Expire(base::Time now);
  bool Clear(base::Time begin, base::Time end);
  std::optional<ArchivedTab> Read(const std::string& id) const;

  // A missing value indicates that the archive could not be read reliably.
  std::optional<std::vector<std::string>> ReferencedPartitions() const;

 private:
  struct Record {
    ArchivedTab tab;
    std::string bytes;
  };

  bool Load();
  bool Write();
  bool EraseMatching(base::FunctionRef<bool(const ArchivedTab&)> predicate);

  const base::FilePath path_;
  std::vector<Record> records_;
  std::vector<Record> evicted_;
  bool readable_;
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_TAB_ARCHIVE_STORE_H_
