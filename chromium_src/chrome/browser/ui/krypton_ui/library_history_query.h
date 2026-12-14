// Copyright 2026 The Krypton Authors
// Use of this source code is governed by GPL-3.0 license in LICENSE.
#ifndef CHROME_BROWSER_UI_KRYPTON_UI_LIBRARY_HISTORY_QUERY_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_LIBRARY_HISTORY_QUERY_H_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "base/functional/callback_forward.h"
#include "base/time/time.h"
#include "url/gurl.h"

namespace base {
class CancelableTaskTracker;
}
namespace history {
class HistoryService;
}
struct KrLibraryHistoryQuery;

namespace krypton_ui {

struct LibraryHistoryQuery {
  uint64_t generation = 0;
  uint32_t source = 0;
  uint32_t sort = 0;
  base::Time start;
  base::Time end;
  std::u16string text;
  std::string site;
};

struct LibraryHistoryVisit {
  GURL url;
  std::u16string title;
  base::Time time;
  base::Time last_visit;
  int visit_count = 0;
};

struct LibraryHistoryPage {
  std::vector<LibraryHistoryVisit> visits;
  bool has_more = false;
};

std::optional<LibraryHistoryQuery> CopyLibraryHistoryQuery(
    const KrLibraryHistoryQuery* input);
void RunLibraryHistoryQuery(history::HistoryService& service,
                            const LibraryHistoryQuery& query,
                            size_t count,
                            std::optional<LibraryHistoryVisit> after,
                            base::CancelableTaskTracker& tasks,
                            base::OnceCallback<void(LibraryHistoryPage)> done);
void DeleteLibraryHistoryFromSite(history::HistoryService& service,
                                  std::string site);

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_LIBRARY_HISTORY_QUERY_H_
