// Copyright 2026 The Krypton Authors
// Use of this source code is governed by GPL-3.0 license in LICENSE.
#include "chrome/browser/ui/krypton_ui/library_history_query.h"

#include <algorithm>
#include <memory>
#include <queue>
#include <string_view>
#include <utility>

#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/i18n/string_search.h"
#include "base/location.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/ui/krypton_ui/include/krypton_ui/abi.h"
#include "components/history/core/browser/history_backend.h"
#include "components/history/core/browser/history_database.h"
#include "components/history/core/browser/history_db_task.h"
#include "components/history/core/browser/history_service.h"
#include "components/history/core/browser/history_types.h"
#include "components/history/core/browser/url_database.h"

namespace krypton_ui {
namespace {

std::string_view View(KrStr text) {
  return text.data ? std::string_view(text.data, text.size)
                   : std::string_view();
}

history::QueryOptions Options(const LibraryHistoryQuery& query) {
  history::QueryOptions options;
  options.begin_time = query.start;
  options.end_time = query.end;
  options.max_count = 1;
  return options;
}

struct VisitOrder {
  bool operator()(const LibraryHistoryVisit& a,
                  const LibraryHistoryVisit& b) const {
    if (sort == KR_LIBRARY_HISTORY_SORT_SITE && a.url.host() != b.url.host()) {
      return a.url.host() < b.url.host();
    }
    if (sort == KR_LIBRARY_HISTORY_SORT_MOST_VISITED &&
        a.visit_count != b.visit_count) {
      return a.visit_count > b.visit_count;
    }
    if ((sort == KR_LIBRARY_HISTORY_SORT_LAST_VISITED ||
         sort == KR_LIBRARY_HISTORY_SORT_MOST_VISITED) &&
        a.last_visit != b.last_visit) {
      return a.last_visit > b.last_visit;
    }
    return a.time != b.time ? a.time > b.time : a.url < b.url;
  }

  uint32_t sort;
};

class HistoryQueryTask final : public history::HistoryDBTask {
 public:
  HistoryQueryTask(LibraryHistoryQuery query,
                   size_t count,
                   std::optional<LibraryHistoryVisit> after,
                   base::OnceCallback<void(LibraryHistoryPage)> done)
      : query_(std::move(query)),
        count_(count),
        after_(std::move(after)),
        done_(std::move(done)) {}

  bool RunOnDBThread(history::HistoryBackend*,
                     history::HistoryDatabase* database) override {
    history::URLDatabase::URLEnumerator rows;
    if (!database || !database->InitURLEnumeratorForEverything(&rows)) {
      return true;
    }
    const auto options = Options(query_);
    const VisitOrder order{query_.sort};
    std::priority_queue<LibraryHistoryVisit, std::vector<LibraryHistoryVisit>,
                        VisitOrder>
        page(order);
    std::optional<base::i18n::FixedPatternStringSearchIgnoringCaseAndAccents>
        search;
    if (!query_.text.empty()) {
      search.emplace(query_.text);
    }
    history::URLRow row;
    history::VisitVector visits;
    while (rows.GetNextURL(&row)) {
      const auto& url = row.url();
      if (!url.is_valid() || row.hidden() ||
          (!query_.site.empty() && url.host() != query_.site)) {
        continue;
      }
      if (search && !search->Search(row.title(), nullptr, nullptr) &&
          !search->Search(base::UTF8ToUTF16(url.spec()), nullptr, nullptr)) {
        continue;
      }
      database->GetVisibleVisitsForURL(row.id(), options, &visits);
      if (visits.empty()) {
        continue;
      }
      LibraryHistoryVisit visit{url, row.title(), visits.front().visit_time,
                                row.last_visit(), row.visit_count()};
      if (after_ && !order(*after_, visit)) {
        continue;
      }
      // The heap retains the best page plus one candidate across all matches.
      if (page.size() <= count_ || order(visit, page.top())) {
        page.push(std::move(visit));
        if (page.size() > count_ + 1) {
          page.pop();
        }
      }
    }
    result_.has_more = page.size() > count_;
    if (result_.has_more) {
      page.pop();
    }
    result_.visits.reserve(page.size());
    while (!page.empty()) {
      result_.visits.push_back(page.top());
      page.pop();
    }
    std::ranges::reverse(result_.visits);
    return true;
  }

  void DoneRunOnMainThread() override {
    std::move(done_).Run(std::move(result_));
  }

 private:
  const LibraryHistoryQuery query_;
  const size_t count_;
  const std::optional<LibraryHistoryVisit> after_;
  base::OnceCallback<void(LibraryHistoryPage)> done_;
  LibraryHistoryPage result_;
};

}  // namespace

std::optional<LibraryHistoryQuery> CopyLibraryHistoryQuery(
    const KrLibraryHistoryQuery* input) {
  if (!input || !KR_HAS_FIELD(input, KrLibraryHistoryQuery, site) ||
      !input->generation || input->source > KR_LIBRARY_HISTORY_SOURCE_ARCHIVE ||
      input->sort > KR_LIBRARY_HISTORY_SORT_LAST_VISITED ||
      (input->source == KR_LIBRARY_HISTORY_SOURCE_ARCHIVE &&
       input->sort > KR_LIBRARY_HISTORY_SORT_SITE) ||
      input->text.size > 4096 || input->site.size > 253 ||
      (!input->text.data && input->text.size) ||
      (!input->site.data && input->site.size) ||
      !base::IsStringUTF8(View(input->text))) {
    return std::nullopt;
  }
  LibraryHistoryQuery query;
  query.generation = input->generation;
  query.source = input->source;
  query.sort = input->sort;
  query.text = base::UTF8ToUTF16(View(input->text));
  query.site = View(input->site);
  if (!query.site.empty()) {
    const GURL authority("https://" + query.site + "/");
    if (!authority.is_valid() || authority.host() != query.site) {
      return std::nullopt;
    }
  }
  if (input->start_time_ms) {
    query.start =
        base::Time::FromMillisecondsSinceUnixEpoch(input->start_time_ms);
  }
  if (input->end_time_ms) {
    query.end = base::Time::FromMillisecondsSinceUnixEpoch(input->end_time_ms);
  }
  if (!query.start.is_null() && !query.end.is_null() &&
      query.start >= query.end) {
    return std::nullopt;
  }
  return query;
}

void RunLibraryHistoryQuery(history::HistoryService& service,
                            const LibraryHistoryQuery& query,
                            size_t count,
                            std::optional<LibraryHistoryVisit> after,
                            base::CancelableTaskTracker& tasks,
                            base::OnceCallback<void(LibraryHistoryPage)> done) {
  service.ScheduleDBTask(FROM_HERE,
                         std::make_unique<HistoryQueryTask>(
                             query, count, std::move(after), std::move(done)),
                         &tasks);
}

void DeleteLibraryHistoryFromSite(history::HistoryService& service,
                                  std::string site) {
  if (site.empty()) {
    return;
  }
  service.ScheduleDBTaskForUI(base::BindOnce(
      [](std::string site, history::HistoryBackend* backend,
         history::URLDatabase* database) {
        std::vector<GURL> urls;
        {
          history::URLDatabase::URLEnumerator entries;
          if (!database ||
              !database->InitURLEnumeratorForEverything(&entries)) {
            return;
          }
          history::URLRow row;
          while (entries.GetNextURL(&row)) {
            if (row.url().host() == site) {
              urls.push_back(row.url());
            }
          }
        }
        if (!urls.empty()) {
          backend->DeleteURLs(urls);
        }
      },
      std::move(site)));
}

}  // namespace krypton_ui
