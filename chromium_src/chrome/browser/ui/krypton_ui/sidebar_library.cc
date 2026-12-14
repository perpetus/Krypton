#include "chrome/browser/ui/krypton_ui/sidebar_library.h"

#include <algorithm>
#include <array>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "base/containers/flat_map.h"
#include "base/containers/flat_set.h"
#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/i18n/string_search.h"
#include "base/i18n/time_formatting.h"
#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/cancelable_task_tracker.h"
#include "chrome/browser/history/history_service_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sessions/tab_restore_service_factory.h"
#include "chrome/browser/ui/browser_live_tab_context.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/krypton_ui/browser_adapter.h"
#include "chrome/browser/ui/krypton_ui/layout_prefs.h"
#include "chrome/browser/ui/krypton_ui/library_favicons.h"
#include "chrome/browser/ui/krypton_ui/library_history_query.h"
#include "chrome/browser/ui/krypton_ui/sidebar_downloads.h"
#include "chrome/browser/ui/krypton_ui/site_customization.h"
#include "chrome/browser/ui/krypton_ui/tab_archive.h"
#include "chrome/browser/ui/krypton_ui/tab_archive_store.h"
#include "chrome/browser/ui/krypton_ui/window_session.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/grit/generated_resources.h"
#include "components/history/core/browser/history_service.h"
#include "components/history/core/browser/history_service_observer.h"
#include "components/history/core/browser/history_types.h"
#include "components/history/core/common/pref_names.h"
#include "components/keyed_service/core/service_access_type.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/prefs/pref_service.h"
#include "components/sessions/core/tab_restore_service.h"
#include "components/sessions/core/tab_restore_service_observer.h"
#include "components/sessions/core/tab_restore_types.h"
#include "components/strings/grit/components_strings.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/menus/simple_menu_model.h"

namespace krypton_ui {
namespace {
constexpr size_t kHistoryPageSize = 64;

KrStr Borrow(std::string_view text) {
  return {text.data(), text.size()};
}
std::string Day(base::Time time) {
  return time.is_null() ? std::string{}
                        : base::UTF16ToUTF8(base::TimeFormatShortDate(time));
}
int64_t UnixMilliseconds(base::Time time) {
  return time.is_null() ? 0 : time.InMillisecondsSinceUnixEpoch();
}
}  // namespace
class SidebarLibrary::Impl final : public history::HistoryServiceObserver,
                                   public sessions::TabRestoreServiceObserver {
 public:
  Impl(BrowserWindowInterface& browser,
       WindowSession& session,
       SidebarDownloads& downloads,
       LibraryFavicons& favicons)
      : browser_(browser),
        session_(session),
        downloads_(downloads),
        favicons_(favicons) {}
  ~Impl() override {
    for (const auto& [key, row] : entries_) {
      favicons_->Remove(row.id);
    }
  }
  void Initialize() {
    const auto* api = Api();
    if (!api) {
      return;
    }
    if (!KR_HAS_SLOT(api, KrShellUI, set_library_history_state) ||
        !api->set_library_history_state) {
      first_page_size_ = 200;
      page_limit_ = first_page_size_;
    }
    const bool private_window = browser_->GetProfile()->IsOffTheRecord();
    prefs_.Init(browser_->GetProfile()->GetPrefs());
    prefs_.Add(kLibraryMediaEnabledPref,
               base::BindRepeating(&Impl::MediaChoiceChanged,
                                   weak_factory_.GetWeakPtr()));
    SetSection(KR_LIBRARY_MEDIA,
               MediaEnabled() ? KR_LIBRARY_SECTION_ENABLED : 0);
    SetSection(KR_LIBRARY_DOWNLOADS, KR_LIBRARY_SECTION_ENABLED);
    SetSection(KR_LIBRARY_BOOSTS, KR_LIBRARY_SECTION_ENABLED);
    SetSection(KR_LIBRARY_ROUTING, private_window ? KR_LIBRARY_SECTION_HIDDEN
                                                  : KR_LIBRARY_SECTION_ENABLED);
    SetSection(KR_LIBRARY_SPACES, private_window ? KR_LIBRARY_SECTION_HIDDEN
                                                 : KR_LIBRARY_SECTION_ENABLED);
    SetSection(KR_LIBRARY_HISTORY, private_window ? KR_LIBRARY_SECTION_HIDDEN
                                                  : KR_LIBRARY_SECTION_ENABLED);
    downloads_->SetLibraryChanged(base::BindRepeating(
        &Impl::DownloadsChanged, weak_factory_.GetWeakPtr()));
  }
  void Visibility(uint32_t section, bool visible) {
    if (section > KR_LIBRARY_ROUTING || !Api()) {
      return;
    }
    if (visible &&
        (section == KR_LIBRARY_DOWNLOADS || section == KR_LIBRARY_MEDIA)) {
      downloads_->CheckForHistoryFilesRemoval();
    }
    visible_[section] = visible;
    if (section == KR_LIBRARY_BOOSTS || section == KR_LIBRARY_ROUTING) {
      if (auto* features = Customization()) {
        features->LibraryVisibility(section, visible);
      }
    }
    if (section == KR_LIBRARY_MEDIA && visible && MediaEnabled()) {
      RefreshMedia();
    }
    if (section != KR_LIBRARY_HISTORY) {
      return;
    }
    ResetHistoryObservers();
    if (!visible || browser_->GetProfile()->IsOffTheRecord()) {
      page_limit_ = first_page_size_;
      history_rows_.clear();
      history_visits_.clear();
      return;
    }
    ObserveHistorySource();
    QueryHistory();
  }
  KrResult SetHistoryQuery(const KrLibraryHistoryQuery* input) {
    auto query = CopyLibraryHistoryQuery(input);
    if (!query || query->generation <= query_.generation ||
        browser_->GetProfile()->IsOffTheRecord()) {
      return KR_ERR_INVALID_ARGUMENT;
    }
    const bool switched = query_.source != query->source;
    query_ = std::move(*query);
    if (switched && visible_[KR_LIBRARY_HISTORY]) {
      ResetHistoryObservers();
      ObserveHistorySource();
    }
    InvalidateHistory();
    return KR_OK;
  }
  KrResult LoadMoreHistory(uint64_t generation) {
    if (!visible_[KR_LIBRARY_HISTORY] || generation != query_.generation ||
        loading_ || page_scheduled_ || !HistoryHasMore()) {
      return KR_ERR_INVALID_ARGUMENT;
    }
    page_scheduled_ = session_->Defer(base::BindOnce(
        [](base::WeakPtr<Impl> self, uint64_t generation) {
          if (!self) {
            return;
          }
          self->page_scheduled_ = false;
          if (self->query_.generation == generation &&
              self->visible_[KR_LIBRARY_HISTORY] && !self->loading_) {
            if (self->query_.source == KR_LIBRARY_HISTORY_SOURCE_ARCHIVE) {
              self->page_limit_ += kHistoryPageSize;
              self->PublishHistory();
            } else {
              self->StartHistoryPage(/*append=*/true);
            }
          }
        },
        weak_factory_.GetWeakPtr(), generation));
    return page_scheduled_ ? KR_OK : KR_ERR_UNSUPPORTED;
  }
  void Command(uint32_t section, uint64_t id, uint32_t command) {
    if (section == KR_LIBRARY_BOOSTS || section == KR_LIBRARY_ROUTING) {
      if (auto* features = Customization()) {
        features->LibraryCommand(section, id, command);
      }
      return;
    }

    if (section > KR_LIBRARY_HISTORY || !Api()) {
      return;
    }
    if (section == KR_LIBRARY_DOWNLOADS &&
        command == KR_LIBRARY_CLEAR_DOWNLOADS && !id) {
      downloads_->ClearFinished();
      return;
    }
    if (section == KR_LIBRARY_MEDIA && command == KR_LIBRARY_ENABLE &&
        id == 0) {
      browser_->GetProfile()->GetPrefs()->SetBoolean(kLibraryMediaEnabledPref,
                                                     true);
      MediaChoiceChanged();
      return;
    }
    auto* entry = Find(id);
    // Native menu execution is deferred until after popup dismissal. Visibility
    // controls data subscriptions, not whether that captured command may run.
    if (!entry || entry->section != section ||
        (section == KR_LIBRARY_MEDIA && !MediaEnabled())) {
      return;
    }
    if (section == KR_LIBRARY_HISTORY &&
        (command == KR_LIBRARY_REMOVE || command == KR_LIBRARY_FORGET_SITE) &&
        !CanDeleteHistory()) {
      return;
    }
    if (entry->section == KR_LIBRARY_HISTORY && entry->archive) {
      ArchiveCommand(*entry, command);
      return;
    }
    if (command == KR_LIBRARY_OPEN || (command == KR_LIBRARY_OPEN_BACKGROUND &&
                                       section == KR_LIBRARY_HISTORY)) {
      if (section == KR_LIBRARY_MEDIA) {
        downloads_->Command(entry->download, KR_DOWNLOAD_OPEN);
        return;
      }
      if (!CanOpenTab()) {
        return;
      }
      NavigateParams params(&*browser_, entry->url, ui::PAGE_TRANSITION_LINK);
      params.disposition = command == KR_LIBRARY_OPEN_BACKGROUND
                               ? WindowOpenDisposition::kNewBackgroundTab
                               : WindowOpenDisposition::kNewForegroundTab;
      Navigate(&params);
    } else if (command == KR_LIBRARY_REMOVE && section == KR_LIBRARY_HISTORY) {
      if (auto* history = History()) {
        history->DeleteURLs({entry->url});
      }
    } else if (section == KR_LIBRARY_HISTORY &&
               command == KR_LIBRARY_MORE_FROM_SITE && entry->url.has_host()) {
      query_.site = entry->url.host();
      InvalidateHistory();
    } else if (section == KR_LIBRARY_HISTORY &&
               command == KR_LIBRARY_FORGET_SITE && entry->url.has_host()) {
      if (auto* history = History()) {
        DeleteLibraryHistoryFromSite(*history, std::string(entry->url.host()));
      }
    }
  }
  std::unique_ptr<ui::MenuModel> CreateMenu(uint64_t id) {
    if ((id >> 60) == 0xc) {
      if (auto* features = Customization()) {
        return features->RoutingMenu(id);
      }
    }
    if ((id >> 60) == 0xb) {
      if (auto* features = Customization()) {
        return features->BoostMenu(id);
      }
    }

    auto* entry = Find(id);
    if (!entry) {
      return nullptr;
    }
    if (entry->section == KR_LIBRARY_MEDIA) {
      return downloads_->CreateMenu(entry->download);
    }
    if (entry->section == KR_LIBRARY_HISTORY) {
      return std::make_unique<HistoryMenu>(weak_factory_.GetWeakPtr(), *entry);
    }
    return nullptr;
  }

 private:
  SiteCustomization* Customization() {
    auto* view = BrowserView::GetBrowserViewForBrowser(&*browser_);
    return view && view->krypton_ui() ? view->krypton_ui()->site_customization()
                                      : nullptr;
  }

  struct Entry {
    uint64_t id = 0, download = 0;
    uint64_t before = 0;
    uint32_t section = 0, flags = 0;
    bool archive = false;
    SessionID closed_tab = SessionID::InvalidValue();
    KrImageId image = 0;
    GURL url;
    base::Time time;
    std::string key, title, subtitle, group, archive_id, folder, folder_name;
    bool SameData(const Entry& other) const {
      return download == other.download && section == other.section &&
             flags == other.flags && url == other.url && time == other.time &&
             title == other.title && subtitle == other.subtitle &&
             group == other.group && folder == other.folder &&
             folder_name == other.folder_name;
    }
  };
  class HistoryMenu final : public ui::SimpleMenuModel,
                            public ui::SimpleMenuModel::Delegate {
   public:
    HistoryMenu(base::WeakPtr<Impl> owner, const Entry& item)
        : ui::SimpleMenuModel(this), owner_(owner), item_(item.id) {
      AddItem(kOpen, l10n_util::GetStringUTF16(IDS_HISTORY_OPEN));
      AddItem(kRemove, l10n_util::GetStringUTF16(IDS_HISTORY_DELETE));
      if (!item.archive && item.url.has_host()) {
        AddItem(kMore, l10n_util::GetStringUTF16(IDS_HISTORY_MORE_FROM_SITE));
        AddItem(kRemoveSite, u"Delete history from this site");
      }
    }
    bool IsCommandIdEnabled(int command) const override {
      return owner_ && owner_->Find(item_) &&
             ((command != kRemove && command != kRemoveSite) ||
              owner_->CanDeleteHistory());
    }
    void ExecuteCommand(int command, int) override {
      if (!owner_ || !owner_->Find(item_)) {
        return;
      }
      switch (command) {
        case kOpen:
          owner_->Command(KR_LIBRARY_HISTORY, item_, KR_LIBRARY_OPEN);
          break;
        case kRemove:
          owner_->Confirm(item_, KR_LIBRARY_REMOVE);
          break;
        case kMore:
          owner_->Command(KR_LIBRARY_HISTORY, item_, KR_LIBRARY_MORE_FROM_SITE);
          break;
        case kRemoveSite:
          owner_->Confirm(item_, KR_LIBRARY_FORGET_SITE);
          break;
      }
    }

   private:
    static constexpr int kOpen = 1, kRemove = 2, kMore = 3, kRemoveSite = 4;
    base::WeakPtr<Impl> owner_;
    uint64_t item_;
  };
  const KrShellUI* Api() const {
    const auto* api = session_->api();
    return api && KR_HAS_SLOT(api, KrShellUI, upsert_library_item) &&
                   api->upsert_library_item &&
                   KR_HAS_SLOT(api, KrShellUI, remove_library_item) &&
                   api->remove_library_item &&
                   KR_HAS_SLOT(api, KrShellUI, set_library_section) &&
                   api->set_library_section
               ? api
               : nullptr;
  }
  bool MediaEnabled() const {
    return browser_->GetProfile()->GetPrefs()->GetBoolean(
        kLibraryMediaEnabledPref);
  }
  bool CanDeleteHistory() const {
    return browser_->GetProfile()->GetPrefs()->GetBoolean(
        prefs::kAllowDeletingBrowserHistory);
  }
  bool CanOpenTab() const {
    return browser_->GetProfile() &&
           !browser_->GetProfile()->IsOffTheRecord() &&
           !browser_->IsDeleteScheduled() && browser_->GetWindow() &&
           browser_->GetTabStripModel() &&
           !browser_->GetTabStripModel()->closing_all();
  }
  history::HistoryService* History() const {
    return browser_->GetProfile()->IsOffTheRecord()
               ? nullptr
               : HistoryServiceFactory::GetForProfile(
                     browser_->GetProfile(),
                     ServiceAccessType::EXPLICIT_ACCESS);
  }
  void Confirm(KrLibraryItemId id, uint32_t command) {
    const auto* api = Api();
    if (CanDeleteHistory() && api &&
        KR_HAS_SLOT(api, KrShellUI, confirm_library_command) &&
        api->confirm_library_command) {
      api->confirm_library_command(api->self, KR_LIBRARY_HISTORY, id, command);
    }
  }
  void ResetHistoryObservers() {
    history_tasks_.TryCancelAll();
    page_loading_ = false;
    history_observation_.Reset();
    restore_observation_.Reset();
    archive_subscription_ = {};
  }
  void ObserveHistorySource() {
    if (query_.source == KR_LIBRARY_HISTORY_SOURCE_HISTORY) {
      if (auto* service = History()) {
        history_observation_.Observe(service);
      }
      return;
    }
    if (auto* restore =
            TabRestoreServiceFactory::GetForProfile(browser_->GetProfile())) {
      restore_observation_.Observe(restore);
      restore->LoadTabsFromLastSession();
    }
    if (auto* archive = TabArchive::ForProfile(*browser_->GetProfile())) {
      archive_subscription_ = archive->Observe(
          base::BindRepeating(&Impl::QueryHistory, weak_factory_.GetWeakPtr()));
    }
  }
  void ArchiveCommand(const Entry& entry, uint32_t command) {
    const bool background = command == KR_LIBRARY_OPEN_BACKGROUND;
    if (command != KR_LIBRARY_OPEN && !background &&
        command != KR_LIBRARY_REMOVE) {
      return;
    }
    if (command != KR_LIBRARY_REMOVE && !CanOpenTab()) {
      return;
    }
    if (!entry.archive_id.empty()) {
      if (auto* archive = TabArchive::ForProfile(*browser_->GetProfile())) {
        if (command == KR_LIBRARY_REMOVE) {
          archive->Remove(entry.archive_id);
        } else {
          archive->Reopen(entry.archive_id, browser_->GetWeakPtr(), background);
        }
      }
      return;
    }
    auto* restore = TabRestoreServiceFactory::GetForProfileIfExisting(
        browser_->GetProfile());
    if (!restore || !entry.closed_tab.is_valid()) {
      return;
    }
    if (command == KR_LIBRARY_REMOVE) {
      restore->RemoveEntryById(entry.closed_tab);
    } else if (background) {
      const auto id = entry.closed_tab;
      for (const auto& closed : restore->entries()) {
        if (closed->id != id || closed->type != sessions::tab_restore::TAB) {
          continue;
        }
        auto* archive = TabArchive::ForProfile(*browser_->GetProfile());
        const auto window = browser_->GetWeakPtr();
        if (archive &&
            archive->ReopenClosedTabInBackground(
                static_cast<const sessions::tab_restore::Tab&>(*closed),
                *browser_) &&
            window) {
          if (auto* live = TabRestoreServiceFactory::GetForProfileIfExisting(
                  window->GetProfile())) {
            live->RemoveEntryById(id);
          }
        }
        return;
      }
    } else if (auto* context = BrowserLiveTabContext::From(&*browser_)) {
      std::ignore = restore->RestoreEntryById(
          context, entry.closed_tab, WindowOpenDisposition::kNewForegroundTab);
    }
  }
  void SetSection(uint32_t section, uint32_t flags) {
    if (const auto* api = Api()) {
      const KrLibrarySectionState state{sizeof(state), section, flags};
      api->set_library_section(api->self, &state);
    }
  }
  void MediaChoiceChanged() {
    SetSection(KR_LIBRARY_MEDIA,
               MediaEnabled() ? KR_LIBRARY_SECTION_ENABLED : 0);
    if (visible_[KR_LIBRARY_MEDIA] && MediaEnabled()) {
      RefreshMedia();
    }
  }
  void DownloadsChanged() {
    if (visible_[KR_LIBRARY_MEDIA] && MediaEnabled()) {
      RefreshMedia();
    }
  }
  void RefreshMedia() {
    std::vector<Entry> entries;
    for (const auto& [id, item] : downloads_->items()) {
      const auto mime = item->GetMimeType();
      if (item->GetState() != download::DownloadItem::COMPLETE ||
          item->GetFileExternallyRemoved() ||
          !(mime.starts_with("image/") || mime.starts_with("video/"))) {
        continue;
      }
      const auto time = item->GetEndTime().is_null() ? item->GetStartTime()
                                                     : item->GetEndTime();
      Entry entry;
      entry.download = id;
      entry.section = KR_LIBRARY_MEDIA;
      entry.flags = KR_LIBRARY_ITEM_FILE |
                    (mime.starts_with("video/") ? KR_LIBRARY_ITEM_VIDEO : 0);
      entry.key = "media:" + base::NumberToString(id);
      entry.title = item->GetFileNameToReportUser().AsUTF8Unsafe();
      entry.subtitle = item->GetOriginalUrl().host();
      entry.group = Day(time);
      entry.time = time;
      const auto folder = item->GetTargetFilePath().DirName();
      if (folder.IsAbsolute()) {
        const auto key =
            media_folders_.try_emplace(folder, media_folders_.size() + 1)
                .first->second;
        entry.folder = base::NumberToString(key);
        entry.folder_name = folder.BaseName().AsUTF8Unsafe();
      }
      entries.push_back(std::move(entry));
    }
    Reconcile(KR_LIBRARY_MEDIA, std::move(entries));
  }
  void QueryHistory() {
    if (!visible_[KR_LIBRARY_HISTORY] || history_scheduled_) {
      return;
    }
    history_scheduled_ = true;
    std::ignore = session_->Defer(
        base::BindOnce(&Impl::StartHistoryQuery, weak_factory_.GetWeakPtr()));
  }
  void InvalidateHistory() {
    ++history_epoch_;
    history_tasks_.TryCancelAll();
    page_limit_ = first_page_size_;
    history_rows_.clear();
    history_visits_.clear();
    clear_history_rows_ = true;
    QueryHistory();
  }
  void ResetHistoryRows() { Reconcile(KR_LIBRARY_HISTORY, {}); }
  void SetHistoryState(uint32_t flags) {
    loading_ = flags & KR_LIBRARY_HISTORY_LOADING;
    SetSection(KR_LIBRARY_HISTORY,
               KR_LIBRARY_SECTION_ENABLED |
                   (loading_ ? KR_LIBRARY_SECTION_LOADING : 0u));
    const auto* api = Api();
    if (api && KR_HAS_SLOT(api, KrShellUI, set_library_history_state) &&
        api->set_library_history_state) {
      const KrLibraryHistoryState state{sizeof(state), query_.generation, flags,
                                        Borrow(query_.site)};
      api->set_library_history_state(api->self, &state);
    }
  }
  void StartHistoryQuery() {
    history_scheduled_ = false;
    if (!visible_[KR_LIBRARY_HISTORY]) {
      return;
    }
    history_tasks_.TryCancelAll();
    if (std::exchange(clear_history_rows_, false)) {
      ResetHistoryRows();
    }
    if (query_.source == KR_LIBRARY_HISTORY_SOURCE_ARCHIVE) {
      BuildArchiveRows();
      return;
    }
    StartHistoryPage(/*append=*/false);
  }
  void StartHistoryPage(bool append) {
    auto* service = History();
    if (!service) {
      SetHistoryState(KR_LIBRARY_HISTORY_QUERY_FAILED);
      return;
    }
    if (!append) {
      history_has_more_ = false;
      SetHistoryState(KR_LIBRARY_HISTORY_LOADING);
    } else if (history_visits_.empty() || !history_has_more_) {
      return;
    }
    page_loading_ = true;
    const auto count = append ? kHistoryPageSize : first_page_size_;
    RunLibraryHistoryQuery(
        *service, query_, count,
        append ? std::optional(history_visits_.back()) : std::nullopt,
        history_tasks_,
        base::BindOnce(&Impl::HistoryResult, weak_factory_.GetWeakPtr(),
                       ++history_epoch_, append));
  }
  void HistoryResult(uint64_t epoch, bool append, LibraryHistoryPage result) {
    if (!visible_[KR_LIBRARY_HISTORY] || epoch != history_epoch_) {
      return;
    }
    page_loading_ = false;
    history_has_more_ = result.has_more;
    if (append) {
      history_visits_.insert(history_visits_.end(),
                             std::make_move_iterator(result.visits.begin()),
                             std::make_move_iterator(result.visits.end()));
    } else {
      history_visits_ = std::move(result.visits);
    }
    PublishHistory();
  }
  Entry MakeHistoryRow(std::string key,
                       GURL url,
                       const std::u16string& title,
                       base::Time time) const {
    Entry entry;
    entry.key = std::move(key);
    entry.section = KR_LIBRARY_HISTORY;
    entry.url = std::move(url);
    entry.time = time;
    entry.title = title.empty() ? entry.url.spec() : base::UTF16ToUTF8(title);
    entry.subtitle = entry.url.spec();
    entry.group = query_.sort == KR_LIBRARY_HISTORY_SORT_SITE ? entry.url.host()
                                                              : Day(time);
    return entry;
  }
  bool MatchesArchive(const GURL& url,
                      const std::u16string& title,
                      base::Time time) const {
    return (query_.site.empty() || url.host() == query_.site) &&
           (query_.start.is_null() || time >= query_.start) &&
           (query_.end.is_null() || time < query_.end) &&
           (query_.text.empty() ||
            base::i18n::StringSearchIgnoringCaseAndAccents(query_.text, title,
                                                           nullptr, nullptr) ||
            base::i18n::StringSearchIgnoringCaseAndAccents(
                query_.text, base::UTF8ToUTF16(url.spec()), nullptr, nullptr));
  }
  void BuildArchiveRows() {
    auto* restore = restore_observation_.GetSource();
    auto* archive = TabArchive::ForProfile(*browser_->GetProfile());
    if ((restore && !restore->IsLoaded()) || (archive && archive->loading())) {
      SetHistoryState(KR_LIBRARY_HISTORY_LOADING);
      return;
    }
    history_rows_.clear();
    if (restore) {
      for (const auto& source : restore->entries()) {
        if (source->type != sessions::tab_restore::TAB) {
          continue;
        }
        const auto& tab =
            static_cast<const sessions::tab_restore::Tab&>(*source);
        if (tab.navigations.empty()) {
          continue;
        }
        const auto& nav = tab.navigations[tab.normalized_navigation_index()];
        if (!MatchesArchive(nav.virtual_url(), nav.title(), tab.timestamp)) {
          continue;
        }
        auto row =
            MakeHistoryRow("closed:" + base::NumberToString(tab.id.id()),
                           nav.virtual_url(), nav.title(), tab.timestamp);
        row.archive = true;
        row.closed_tab = tab.id;
        history_rows_.push_back(std::move(row));
      }
    }
    if (archive) {
      for (const auto& saved : archive->entries()) {
        if (!MatchesArchive(saved.url, saved.title, saved.archived)) {
          continue;
        }
        auto row = MakeHistoryRow("archive:" + saved.id, saved.url, saved.title,
                                  saved.archived);
        row.archive = true;
        row.archive_id = saved.id;
        history_rows_.push_back(std::move(row));
      }
    }
    std::ranges::sort(
        history_rows_, [sort = query_.sort](const Entry& a, const Entry& b) {
          if (sort == KR_LIBRARY_HISTORY_SORT_SITE && a.group != b.group) {
            return a.group < b.group;
          }
          return a.time != b.time ? a.time > b.time : a.key < b.key;
        });
    PublishHistory();
  }
  bool HistoryHasMore() const {
    return query_.source == KR_LIBRARY_HISTORY_SOURCE_ARCHIVE
               ? page_limit_ < history_rows_.size()
               : history_has_more_ && !page_loading_;
  }
  void PublishHistory() {
    if (query_.source == KR_LIBRARY_HISTORY_SOURCE_ARCHIVE) {
      const auto count = std::min(history_rows_.size(), page_limit_);
      Reconcile(KR_LIBRARY_HISTORY,
                {history_rows_.begin(), history_rows_.begin() + count});
    } else {
      std::vector<Entry> rows;
      rows.reserve(history_visits_.size());
      for (const auto& visit : history_visits_) {
        rows.push_back(MakeHistoryRow(
            "history:" + visit.url.spec(), visit.url, visit.title,
            query_.sort == KR_LIBRARY_HISTORY_SORT_LAST_VISITED
                ? visit.last_visit
                : visit.time));
      }
      Reconcile(KR_LIBRARY_HISTORY, std::move(rows));
    }
    SetHistoryState(HistoryHasMore() ? KR_LIBRARY_HISTORY_HAS_MORE : 0u);
  }
  bool SendRow(const Entry& row) {
    if (const auto* api = Api()) {
      const KrLibraryItem value{sizeof(value),
                                row.id,
                                row.section,
                                row.flags,
                                Borrow(row.title),
                                Borrow(row.subtitle),
                                Borrow(row.group),
                                row.image,
                                UnixMilliseconds(row.time),
                                Borrow(row.url.host()),
                                Borrow(row.folder),
                                Borrow(row.folder_name)};
      return api->upsert_library_item(api->self, &value, row.before) == KR_OK;
    }
    return false;
  }
  void FaviconReady(KrLibraryItemId id, KrImageId image) {
    if (auto* row = Find(id)) {
      const auto previous = row->image;
      row->image = image;
      if (!SendRow(*row)) {
        row->image = previous;
        order_needs_replay_[row->section] = true;
      }
    }
  }
  void Reconcile(uint32_t section, std::vector<Entry> next) {
    const auto* api = Api();
    if (!api) {
      return;
    }
    base::flat_set<std::string> live;
    for (const auto& entry : next) {
      live.insert(entry.key);
    }
    for (auto it = entries_.begin(); it != entries_.end();) {
      if (it->second.section == section && !live.contains(it->first)) {
        if (api->remove_library_item(api->self, it->second.id) != KR_OK) {
          order_needs_replay_[section] = true;
          return;
        }
        favicons_->Remove(it->second.id);
        it = entries_.erase(it);
      } else {
        ++it;
      }
    }
    if (section == KR_LIBRARY_MEDIA) {
      std::ranges::sort(next, [](const auto& a, const auto& b) {
        return a.time != b.time ? a.time < b.time : a.key < b.key;
      });
    }
    auto& previous = published_order_[section];
    std::vector<std::string> order;
    std::vector<std::string> retained;
    order.reserve(next.size());
    retained.reserve(next.size());
    for (const auto& entry : next) {
      order.push_back(entry.key);
      if (entries_.contains(entry.key)) {
        retained.push_back(entry.key);
      }
    }
    std::erase_if(previous,
                  [&live](const auto& key) { return !live.contains(key); });
    const bool reordered = order_needs_replay_[section] || previous != retained;

    KrLibraryItemId before = 0;
    for (auto it = next.rbegin(); it != next.rend(); ++it) {
      auto& entry = *it;
      const auto existing = entries_.find(entry.key);
      entry.id = existing != entries_.end() ? existing->second.id : next_id_++;
      entry.before = before;
      if (section == KR_LIBRARY_HISTORY) {
        entry.image =
            favicons_->Track(entry.id, entry.url,
                             base::BindRepeating(&Impl::FaviconReady,
                                                 weak_factory_.GetWeakPtr()));
      }
      if (!reordered && existing != entries_.end() &&
          existing->second.SameData(entry) &&
          existing->second.image == entry.image) {
        existing->second.before = before;
        before = entry.id;
        continue;
      }
      const auto key = entry.key;
      if (!SendRow(entry)) {
        if (existing == entries_.end()) {
          favicons_->Remove(entry.id);
        }
        order_needs_replay_[section] = true;
        return;
      }
      auto& stored = entries_[key];
      stored = std::move(entry);
      before = stored.id;
    }
    previous = std::move(order);
    order_needs_replay_[section] = false;
  }
  Entry* Find(uint64_t id) {
    for (auto& [key, entry] : entries_) {
      if (entry.id == id) {
        return &entry;
      }
    }
    return nullptr;
  }
  void OnURLVisited(history::HistoryService*,
                    const history::VisitedURLInfo&) override {
    QueryHistory();
  }
  void OnURLsModified(history::HistoryService*,
                      const history::URLRows&) override {
    QueryHistory();
  }
  void OnHistoryDeletions(history::HistoryService*,
                          const history::DeletionInfo&) override {
    QueryHistory();
  }
  void HistoryServiceBeingDeleted(history::HistoryService*) override {
    history_tasks_.TryCancelAll();
    history_observation_.Reset();
  }
  void TabRestoreServiceChanged(sessions::TabRestoreService*) override {
    QueryHistory();
  }
  void TabRestoreServiceLoaded(sessions::TabRestoreService*) override {
    QueryHistory();
  }
  void TabRestoreServiceDestroyed(sessions::TabRestoreService*) override {
    restore_observation_.Reset();
    QueryHistory();
  }
  const raw_ref<BrowserWindowInterface> browser_;
  const raw_ref<WindowSession> session_;
  const raw_ref<SidebarDownloads> downloads_;
  const raw_ref<LibraryFavicons> favicons_;
  PrefChangeRegistrar prefs_;
  base::ScopedObservation<history::HistoryService,
                          history::HistoryServiceObserver>
      history_observation_{this};
  base::CancelableTaskTracker history_tasks_;
  base::ScopedObservation<sessions::TabRestoreService,
                          sessions::TabRestoreServiceObserver>
      restore_observation_{this};
  base::CallbackListSubscription archive_subscription_;
  std::array<bool, KR_LIBRARY_ROUTING + 1> visible_{};
  base::flat_map<std::string, Entry> entries_;
  base::flat_map<base::FilePath, size_t> media_folders_;
  std::array<std::vector<std::string>, KR_LIBRARY_HISTORY + 1> published_order_;
  std::array<bool, KR_LIBRARY_HISTORY + 1> order_needs_replay_{};
  LibraryHistoryQuery query_;
  std::vector<Entry> history_rows_;
  std::vector<LibraryHistoryVisit> history_visits_;
  size_t first_page_size_ = kHistoryPageSize;
  size_t page_limit_ = kHistoryPageSize;
  uint64_t history_epoch_ = 0;
  uint64_t next_id_ = 1;
  bool history_scheduled_ = false;
  bool page_scheduled_ = false;
  bool page_loading_ = false;
  bool history_has_more_ = false;
  bool loading_ = false;
  bool clear_history_rows_ = false;
  base::WeakPtrFactory<Impl> weak_factory_{this};
};
SidebarLibrary::SidebarLibrary(BrowserWindowInterface& browser,
                               WindowSession& session,
                               SidebarDownloads& downloads,
                               LibraryFavicons& favicons)
    : impl_(std::make_unique<Impl>(browser, session, downloads, favicons)) {}
SidebarLibrary::~SidebarLibrary() = default;
void SidebarLibrary::Initialize() {
  impl_->Initialize();
}
void SidebarLibrary::Visibility(uint32_t section, bool visible) {
  impl_->Visibility(section, visible);
}
void SidebarLibrary::Command(uint32_t section,
                             uint64_t item,
                             uint32_t command) {
  impl_->Command(section, item, command);
}
std::unique_ptr<ui::MenuModel> SidebarLibrary::CreateMenu(uint64_t item) {
  return impl_->CreateMenu(item);
}
KrResult SidebarLibrary::SetHistoryQuery(const KrLibraryHistoryQuery* query) {
  return impl_->SetHistoryQuery(query);
}
KrResult SidebarLibrary::LoadMoreHistory(uint64_t generation) {
  return impl_->LoadMoreHistory(generation);
}
}  // namespace krypton_ui
