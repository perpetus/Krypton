// Copyright 2026 The Krypton Authors
// Use of this source code is governed by GPL-3.0 license in LICENSE.
#include "chrome/browser/ui/krypton_ui/tab_archive.h"

#include <algorithm>
#include <array>
#include <map>
#include <utility>

#include "base/containers/flat_map.h"
#include "base/containers/flat_set.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/ptr_util.h"
#include "base/memory/raw_ptr.h"
#include "base/scoped_multi_source_observation.h"
#include "base/scoped_observation.h"
#include "base/task/sequenced_task_runner.h"
#include "base/threading/sequence_bound.h"
#include "base/timer/wall_clock_timer.h"
#include "base/uuid.h"
#include "brave/components/containers/content/browser/storage_partition_utils.h"
#include "chrome/browser/media/webrtc/media_capture_devices_dispatcher.h"
#include "chrome/browser/media/webrtc/media_stream_capture_indicator.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_observer.h"
#include "chrome/browser/ui/browser_tabrestore.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/krypton_ui/browser_adapter.h"
#include "chrome/browser/ui/krypton_ui/multi_page_controller.h"
#include "chrome/browser/ui/krypton_ui/quick_window.h"
#include "chrome/browser/ui/krypton_ui/start_window_recorder.h"
#include "chrome/browser/ui/krypton_ui/tab_archive_history.h"
#include "chrome/browser/ui/krypton_ui/tab_archive_prefs.h"
#include "chrome/browser/ui/krypton_ui/tab_archive_references.h"
#include "chrome/browser/ui/krypton_ui/tab_archive_store.h"
#include "chrome/browser/ui/krypton_ui/workspace_session.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/download/public/common/download_item.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/prefs/pref_service.h"
#include "components/sessions/content/content_serialized_navigation_builder.h"
#include "components/sessions/core/serialized_user_agent_override.h"
#include "components/sessions/core/tab_restore_types.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/download_item_utils.h"
#include "content/public/browser/download_manager.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/security_principal.h"
#include "content/public/browser/site_instance.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"

namespace krypton_ui {
namespace {

constexpr char kArchiveUserDataKey[] = "krypton_ui.tab_archive";
constexpr auto kPeriods = std::to_array<base::TimeDelta>(
    {base::TimeDelta(), base::Hours(12), base::Days(1), base::Days(7),
     base::Days(30)});

class TabActivity final : public content::WebContentsObserver {
 public:
  TabActivity(content::WebContents& contents, base::RepeatingClosure changed)
      : WebContentsObserver(&contents), changed_(std::move(changed)) {}
  void OnVisibilityChanged(content::Visibility) override { changed_.Run(); }
  void OnAudioStateChanged(bool) override { changed_.Run(); }
  void MediaPictureInPictureChanged(bool) override { changed_.Run(); }
  void PrimaryPageChanged(content::Page&) override { changed_.Run(); }
  void DidStopLoading() override { changed_.Run(); }
  void WebContentsDestroyed() override { changed_.Run(); }

 private:
  base::RepeatingClosure changed_;
};

}  // namespace

class TabArchive::Impl final : public content::DownloadManager::Observer,
                               public download::DownloadItem::Observer,
                               public MediaStreamCaptureIndicator::Observer,
                               public ProfileObserver {
 public:
  explicit Impl(Profile& profile)
      : profile_(profile),
        store_(GetTabArchiveTaskRunner(profile), profile.GetPath()) {
    prefs_.Init(profile.GetPrefs());
    profile_observation_.Observe(&profile);
    prefs_.Add(
        kArchiveInactiveTabsPref,
        base::BindRepeating(&Impl::PreferenceChanged, weak_.GetWeakPtr()));
    store_.AsyncCall(&TabArchiveStore::Expire)
        .WithArgs(base::Time::Now())
        .Then(base::BindOnce(&Impl::StoreChanged, weak_.GetWeakPtr()));
    PreferenceChanged();
  }

  void AddWindow(BrowserAdapter& adapter) {
    if (!IsQuickWindow(*adapter.browser_)) {
      windows_.insert(&adapter);
      TabsChanged();
    }
  }

  void RemoveWindow(BrowserAdapter& adapter) {
    windows_.erase(&adapter);
    TabsChanged();
  }

  void TabsChanged() {
    rescan_ = true;
    Schedule();
  }

  void Schedule() {
    if (scheduled_ || shutting_down_) {
      return;
    }
    scheduled_ = true;
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&Impl::Reschedule, weak_.GetWeakPtr()));
  }

  void IndexReady(std::vector<ArchivedTabSummary> entries) {
    entries_ = std::move(entries);
    loading_ = false;
    changed_.Notify();
    Schedule();
  }

  void StoreChanged(bool success) {
    if (success || loading_) {
      store_.AsyncCall(&TabArchiveStore::Index)
          .Then(base::BindOnce(&Impl::IndexReady, weak_.GetWeakPtr()));
    }
  }

  void Remove(std::string id) {
    reopening_.erase(id);
    store_.AsyncCall(&TabArchiveStore::Erase)
        .WithArgs(std::move(id))
        .Then(base::BindOnce(&Impl::StoreChanged, weak_.GetWeakPtr()));
  }

  void Reopen(std::string id,
              base::WeakPtr<BrowserWindowInterface> window,
              bool background) {
    if (!reopening_.insert(id).second) {
      return;
    }
    store_.AsyncCall(&TabArchiveStore::Read)
        .WithArgs(id)
        .Then(base::BindOnce(&Impl::Restore, weak_.GetWeakPtr(), std::move(id),
                             std::move(window), clear_generation_, background));
  }

  bool ReopenClosedTabInBackground(const sessions::tab_restore::Tab& tab,
                                   BrowserWindowInterface& window) {
    const auto workspace = DecodeWorkspaceSessionData(tab.extra_data);
    return RestoreRecord(tab.navigations, tab.normalized_navigation_index(),
                         workspace.workspace, workspace.catalog, window,
                         /*background=*/true, tab.extension_app_id, tab.pinned,
                         tab.user_agent_override);
  }

  void Clear(base::Time begin,
             base::Time end,
             base::OnceCallback<void(bool)> done) {
    ++clear_generation_;
    store_.AsyncCall(&TabArchiveStore::Clear)
        .WithArgs(begin, end)
        .Then(base::BindOnce(
            [](base::WeakPtr<Impl> self, base::OnceCallback<void(bool)> done,
               bool success) {
              if (self) {
                self->StoreChanged(success);
              }
              std::move(done).Run(success);
            },
            weak_.GetWeakPtr(), std::move(done)));
  }

  const std::vector<ArchivedTabSummary>& entries() const { return entries_; }
  base::CallbackListSubscription Observe(base::RepeatingClosure changed) {
    return changed_.Add(std::move(changed));
  }
  bool loading() const { return loading_; }

 private:
  struct Candidate {
    base::WeakPtr<BrowserAdapter> owner;
    base::WeakPtr<content::WebContents> contents;
    base::Time last_active;
    int navigation_id = 0;
    KrSpaceId space = 0;
    std::string catalog;
  };
  struct ObservedDownload {
    base::WeakPtr<content::WebContents> contents;
    bool blocks_archive;
  };

  static bool DownloadBlocksArchive(const download::DownloadItem& item) {
    return item.GetState() == download::DownloadItem::IN_PROGRESS ||
           item.IsPaused();
  }

  void PreferenceChanged() {
    failed_.clear();
    const int value =
        profile_->GetPrefs()->GetInteger(kArchiveInactiveTabsPref);
    period_ = value > 0 && static_cast<size_t>(value) < kPeriods.size()
                  ? kPeriods[value]
                  : base::TimeDelta();
    if (period_.is_zero()) {
      capture_observation_.Reset();
      capture_.reset();
      download_observations_.RemoveAllObservations();
      download_manager_.Reset();
      downloads_.clear();
      tab_activity_.clear();
    } else if (!download_manager_.IsObserving()) {
      capture_ = MediaCaptureDevicesDispatcher::GetInstance()
                     ->GetMediaStreamCaptureIndicator();
      if (capture_) {
        capture_observation_.Observe(capture_.get());
      }
      download_manager_.Observe(profile_->GetDownloadManager());
      ScanDownloads();
    }
    TabsChanged();
  }

  void OnProfileWillBeDestroyed(Profile*) override {
    shutting_down_ = true;
    weak_.InvalidateWeakPtrs();
    timer_.Stop();
    prefs_.RemoveAll();
    capture_observation_.Reset();
    capture_.reset();
    download_observations_.RemoveAllObservations();
    download_manager_.Reset();
    downloads_.clear();
    tab_activity_.clear();
    profile_observation_.Reset();
  }

  void ScanDownloads() {
    content::DownloadManager::DownloadVector items;
    download_manager_.GetSource()->GetAllDownloads(&items);
    for (const auto& item : items) {
      TrackDownload(*item);
    }
    Schedule();
  }

  void TrackDownload(download::DownloadItem& item) {
    if (item.GetState() != download::DownloadItem::IN_PROGRESS &&
        !item.CanResume()) {
      return;
    }
    if (!download_observations_.IsObservingSource(&item)) {
      download_observations_.AddObservation(&item);
    }
    if (auto* contents = content::DownloadItemUtils::GetWebContents(&item)) {
      downloads_.insert_or_assign(
          &item, ObservedDownload{contents->GetWeakPtr(),
                                  DownloadBlocksArchive(item)});
    }
  }

  void OnManagerInitialized() override { ScanDownloads(); }
  void OnDownloadCreated(content::DownloadManager*,
                         download::DownloadItem* item) override {
    TrackDownload(*item);
    Schedule();
  }
  void ManagerGoingDown(content::DownloadManager*) override {
    download_observations_.RemoveAllObservations();
    download_manager_.Reset();
    downloads_.clear();
    Schedule();
  }
  void OnDownloadUpdated(download::DownloadItem* item) override {
    if (item->GetState() != download::DownloadItem::IN_PROGRESS &&
        !item->CanResume()) {
      OnDownloadDestroyed(item);
      return;
    }
    const auto found = downloads_.find(item);
    const bool blocks = DownloadBlocksArchive(*item);
    if (found != downloads_.end() && found->second.blocks_archive != blocks) {
      found->second.blocks_archive = blocks;
      Schedule();
    }
  }
  void OnDownloadDestroyed(download::DownloadItem* item) override {
    if (download_observations_.IsObservingSource(item)) {
      download_observations_.RemoveObservation(item);
    }
    if (downloads_.erase(item)) {
      Schedule();
    }
  }

  void CaptureChanged(content::WebContents* contents) {
    if (contents && contents->GetBrowserContext() == &*profile_) {
      Schedule();
    }
  }
  void OnIsCapturingVideoChanged(content::WebContents* c, bool) override {
    CaptureChanged(c);
  }
  void OnIsCapturingAudioChanged(content::WebContents* c, bool) override {
    CaptureChanged(c);
  }
  void OnIsCapturingTabChanged(content::WebContents* c, bool) override {
    CaptureChanged(c);
  }
  void OnIsCapturingWindowChanged(content::WebContents* c, bool) override {
    CaptureChanged(c);
  }
  void OnIsCapturingDisplayChanged(content::WebContents* c, bool) override {
    CaptureChanged(c);
  }

  bool Eligible(BrowserAdapter& owner, tabs::TabInterface& tab) const {
    auto* model = owner.browser_->GetTabStripModel();
    auto* contents = tab.GetContents();
    if (!model || model->closing_all() || model->count() <= 1 || !contents ||
        tab.IsActivated() || tab.IsPinned() || tab.GetGroup() ||
        tab.GetSplit() || EssentialForTab(contents) || FolderForTab(contents) ||
        (owner.multi_page_ && owner.multi_page_->ProtectsFromArchive(
                                  BrowserAdapter::Identity(tab))) ||
        contents->IsCurrentlyAudible() || contents->IsBeingCaptured() ||
        contents->HasPictureInPictureVideo() ||
        contents->HasPictureInPictureDocument() ||
        contents->NeedToFireBeforeUnloadOrUnloadEvents() ||
        contents->GetController().GetPendingEntry() ||
        contents->GetController().GetLastCommittedEntryIndex() < 0) {
      return false;
    }
    const auto& partition = contents->GetSiteInstance()
                                ->GetSecurityPrincipal()
                                .GetStoragePartitionConfig();
    if (!partition.is_default() &&
        (partition.in_memory() ||
         partition.partition_domain() !=
             containers::kContainersStoragePartitionDomain)) {
      return false;
    }
    if (capture_ && (capture_->IsCapturingUserMedia(contents) ||
                     capture_->IsCapturingTab(contents) ||
                     capture_->IsCapturingWindow(contents) ||
                     capture_->IsCapturingDisplay(contents))) {
      return false;
    }
    return std::ranges::none_of(downloads_, [contents](const auto& entry) {
      return entry.second.blocks_archive &&
             entry.second.contents.get() == contents;
    });
  }

  void ObserveTabs() {
    rescan_ = false;
    base::flat_set<content::WebContents*> live;
    for (const auto& owner : windows_) {
      if (!owner->closed_) {
        for (auto* tab : *owner->browser_->GetTabStripModel()) {
          live.insert(tab->GetContents());
        }
      }
    }
    base::EraseIf(tab_activity_, [&live](const auto& entry) {
      return !live.contains(entry.first);
    });
    base::EraseIf(failed_, [&live](const auto& entry) {
      return !entry.second.contents || !live.contains(entry.first);
    });
    for (auto* contents : live) {
      if (contents && !tab_activity_.contains(contents)) {
        tab_activity_.emplace(
            contents, std::make_unique<TabActivity>(
                          *contents, base::BindRepeating(&Impl::Schedule,
                                                         weak_.GetWeakPtr())));
      }
    }
  }

  void Reschedule() {
    scheduled_ = false;
    timer_.Stop();
    if (rescan_ && !period_.is_zero()) {
      ObserveTabs();
    }
    if (saving_ || expiring_) {
      return;
    }
    const auto now = base::Time::Now();
    base::Time expiry = base::Time::Max();
    for (const auto& entry : entries_) {
      expiry = std::min(expiry, entry.archived + kTabArchiveRetention);
    }
    if (expiry <= now) {
      expiring_ = true;
      store_.AsyncCall(&TabArchiveStore::Expire)
          .WithArgs(now)
          .Then(base::BindOnce(&Impl::Expired, weak_.GetWeakPtr()));
      return;
    }
    auto deadline = expiry;
    Candidate next;
    if (!period_.is_zero()) {
      for (const auto& owner : windows_) {
        if (owner->closed_) {
          continue;
        }
        for (auto* tab : *owner->browser_->GetTabStripModel()) {
          auto* contents = tab->GetContents();
          if (!contents) {
            continue;
          }
          const auto last_active = contents->GetLastActiveTime();
          const auto failure = failed_.find(contents);
          if (!last_active.is_null() && last_active + period_ < deadline &&
              (failure == failed_.end() ||
               failure->second.last_active != last_active) &&
              Eligible(*owner, *tab)) {
            deadline = last_active + period_;
            next = {owner->weak_factory_.GetWeakPtr(), contents->GetWeakPtr(),
                    last_active};
          }
        }
      }
    }
    if (deadline <= now && next.contents) {
      Archive(std::move(next), now);
    } else if (!deadline.is_max()) {
      timer_.Start(FROM_HERE, deadline, this, &Impl::Reschedule);
    }
  }

  void Expired(bool) {
    expiring_ = false;
    // Expired rows disappear even if the volume prevented compaction.
    StoreChanged(/*success=*/true);
  }

  void Archive(Candidate candidate, base::Time now) {
    auto* contents = candidate.contents.get();
    auto& controller = contents->GetController();
    ArchivedTab record;
    record.id = base::Uuid::GenerateRandomV4().AsLowercaseString();
    record.space = WorkspaceForTab(contents);
    record.catalog = WorkspaceCatalogForTab(contents);
    record.archived = now;
    record.last_active = candidate.last_active;
    record.selected_navigation = controller.GetLastCommittedEntryIndex();
    candidate.navigation_id = controller.GetLastCommittedEntry()->GetUniqueID();
    candidate.space = record.space;
    candidate.catalog = record.catalog;
    const auto& partition = contents->GetSiteInstance()
                                ->GetSecurityPrincipal()
                                .GetStoragePartitionConfig();
    for (int i = 0; i < controller.GetEntryCount(); ++i) {
      auto navigation =
          sessions::ContentSerializedNavigationBuilder::FromNavigationEntry(
              i, controller.GetEntryAtIndex(i));
      if (!partition.is_default()) {
        navigation.set_storage_partition_key(
            {partition.partition_domain(), partition.partition_name()});
      }
      record.navigations.push_back(std::move(navigation));
    }
    const auto id = record.id;
    saving_ = true;
    store_.AsyncCall(&TabArchiveStore::Add)
        .WithArgs(std::move(record))
        .Then(base::BindOnce(&Impl::Saved, weak_.GetWeakPtr(),
                             std::move(candidate), id, clear_generation_));
  }

  void Saved(Candidate candidate,
             const std::string& id,
             uint64_t generation,
             bool success) {
    auto* owner = candidate.owner.get();
    auto* contents = candidate.contents.get();
    bool closed = false;
    bool attempted_close = false;
    const auto* navigation =
        contents ? contents->GetController().GetLastCommittedEntry() : nullptr;
    if (success && generation == clear_generation_ && owner && contents &&
        windows_.contains(owner) && !owner->closed_ && !period_.is_zero() &&
        candidate.last_active == contents->GetLastActiveTime() &&
        candidate.last_active + period_ <= base::Time::Now() && navigation &&
        navigation->GetUniqueID() == candidate.navigation_id &&
        WorkspaceForTab(contents) == candidate.space &&
        WorkspaceCatalogForTab(contents) == candidate.catalog) {
      auto* model = owner->browser_->GetTabStripModel();
      const auto index = model->GetIndexOfWebContents(contents);
      if (model->ContainsIndex(index) &&
          Eligible(*owner, *model->GetTabAtIndex(index))) {
        attempted_close = true;
        model->CloseWebContentsAt(index, TabCloseTypes::CLOSE_NONE);
        closed = !candidate.contents;
        if (auto* live_owner = candidate.owner.get();
            !closed && live_owner && !live_owner->closed_) {
          closed =
              live_owner->browser_->GetTabStripModel()->GetIndexOfWebContents(
                  candidate.contents.get()) == TabStripModel::kNoTab;
        }
      }
    }
    if ((!success || (attempted_close && !closed)) && candidate.contents) {
      failed_.insert_or_assign(candidate.contents.get(), std::move(candidate));
    }
    if (success) {
      store_.AsyncCall(&TabArchiveStore::Finalize)
          .WithArgs(id, closed)
          .Then(base::BindOnce(&Impl::Finalized, weak_.GetWeakPtr()));
      return;
    }
    Finalized(false);
  }

  void Finalized(bool success) {
    saving_ = false;
    StoreChanged(success);
    Schedule();
  }

  void Restore(const std::string& id,
               base::WeakPtr<BrowserWindowInterface> requested,
               uint64_t generation,
               bool background,
               std::optional<ArchivedTab> record) {
    if (!reopening_.erase(id) || !requested || !record ||
        generation != clear_generation_) {
      return;
    }
    if (RestoreRecord(record->navigations, record->selected_navigation,
                      record->space, record->catalog, *requested, background,
                      /*extension_app_id=*/{}, /*pinned=*/false, {})) {
      Remove(id);
    }
  }

  bool RestoreRecord(base::span<const sessions::SerializedNavigationEntry> nav,
                     int selected_navigation,
                     KrSpaceId recorded_space,
                     const std::string& recorded_catalog,
                     BrowserWindowInterface& requested,
                     bool background,
                     const std::string& extension_app_id,
                     bool pinned,
                     const sessions::SerializedUserAgentOverride& user_agent) {
    if (nav.empty() || selected_navigation < 0 ||
        static_cast<size_t>(selected_navigation) >= nav.size()) {
      return false;
    }
    BrowserAdapter* target = nullptr;
    auto matches_catalog = [this, &recorded_catalog](BrowserAdapter& owner) {
      const auto& catalog = owner.CatalogProfile();
      return recorded_catalog.empty()
                 ? &catalog == &*profile_
                 : catalog.GetPath().BaseName().AsUTF8Unsafe() ==
                       recorded_catalog;
    };
    for (const auto& owner : windows_) {
      if (owner->closed_ || !owner->GetLiveWindow() ||
          owner->browser_->GetProfile() != &*profile_ ||
          !owner->browser_->GetTabStripModel() ||
          owner->browser_->GetTabStripModel()->closing_all()) {
        continue;
      }
      if (&*owner->browser_ == &requested) {
        target = owner.get();
      }
      if (matches_catalog(*owner) && owner->HostsSpace(recorded_space)) {
        target = owner.get();
        break;
      }
    }
    if (!target) {
      return false;
    }
    const auto space =
        target->HostsSpace(recorded_space) && matches_catalog(*target)
            ? recorded_space
        : target->HostsSpace(target->active_space_) ? target->active_space_
                                                    : target->FallbackSpace();
    if (!space || !target->GetLiveWindow() ||
        target->browser_->GetProfile() != &*profile_ ||
        !target->browser_->GetTabStripModel() ||
        target->browser_->GetTabStripModel()->closing_all()) {
      return false;
    }
    const std::string catalog =
        &target->CatalogProfile() == &*profile_
            ? std::string()
            : target->CatalogProfile().GetPath().BaseName().AsUTF8Unsafe();
    std::map<std::string, std::string> extra;
    EncodeWorkspaceSessionData({.workspace = space, .catalog = catalog}, extra);
    const auto owner = target->GetWeakPtr();
    if (chrome::AddRestoredTab(
            &*target->browser_, nav,
            target->browser_->GetTabStripModel()->count(), selected_navigation,
            extension_app_id, std::nullopt, !background, pinned, {}, {},
            /*storage_namespace=*/nullptr, user_agent, extra,
            /*from_session_restore=*/false, std::nullopt,
            background ? chrome::RestoredTabLoadPolicy::kDeferUntilActivation
                       : chrome::RestoredTabLoadPolicy::kLoadIfVisible)) {
      if (!background && owner && !owner->closed_ &&
          owner->active_space_ != space) {
        owner->SwitchWorkspace(space);
      }
      return true;
    }
    return false;
  }

  const raw_ref<Profile> profile_;
  base::SequenceBound<TabArchiveStore> store_;
  base::flat_set<raw_ptr<BrowserAdapter>> windows_;
  base::flat_map<content::WebContents*, std::unique_ptr<TabActivity>>
      tab_activity_;
  base::flat_map<download::DownloadItem*, ObservedDownload> downloads_;
  scoped_refptr<MediaStreamCaptureIndicator> capture_;
  base::ScopedObservation<MediaStreamCaptureIndicator,
                          MediaStreamCaptureIndicator::Observer>
      capture_observation_{this};
  base::ScopedObservation<content::DownloadManager,
                          content::DownloadManager::Observer>
      download_manager_{this};
  base::ScopedMultiSourceObservation<download::DownloadItem,
                                     download::DownloadItem::Observer>
      download_observations_{this};
  PrefChangeRegistrar prefs_;
  base::ScopedObservation<Profile, ProfileObserver> profile_observation_{this};
  base::WallClockTimer timer_;
  base::TimeDelta period_;
  std::vector<ArchivedTabSummary> entries_;
  base::flat_set<std::string> reopening_;
  base::RepeatingClosureList changed_;
  base::flat_map<content::WebContents*, Candidate> failed_;
  uint64_t clear_generation_ = 0;
  bool loading_ = true;
  bool scheduled_ = false;
  bool saving_ = false;
  bool expiring_ = false;
  bool rescan_ = false;
  bool shutting_down_ = false;
  base::WeakPtrFactory<Impl> weak_{this};
};

TabArchive* TabArchive::ForProfile(Profile& profile) {
  if (!profile.IsRegularProfile() || profile.IsOffTheRecord()) {
    return nullptr;
  }
  auto* service =
      static_cast<TabArchive*>(profile.GetUserData(kArchiveUserDataKey));
  if (!service) {
    auto created = base::WrapUnique(new TabArchive(profile));
    service = created.get();
    profile.SetUserData(kArchiveUserDataKey, std::move(created));
  }
  return service;
}

TabArchive::TabArchive(Profile& profile)
    : impl_(std::make_unique<Impl>(profile)) {}
TabArchive::~TabArchive() = default;
void TabArchive::AddWindow(BrowserAdapter& adapter) {
  impl_->AddWindow(adapter);
}
void TabArchive::RemoveWindow(BrowserAdapter& adapter) {
  impl_->RemoveWindow(adapter);
}
void TabArchive::TabsChanged() {
  impl_->TabsChanged();
}
base::CallbackListSubscription TabArchive::Observe(base::RepeatingClosure cb) {
  return impl_->Observe(std::move(cb));
}
const std::vector<ArchivedTabSummary>& TabArchive::entries() const {
  return impl_->entries();
}
bool TabArchive::loading() const {
  return impl_->loading();
}
void TabArchive::Remove(std::string id) {
  impl_->Remove(std::move(id));
}
void TabArchive::Reopen(std::string id,
                        base::WeakPtr<BrowserWindowInterface> window,
                        bool background) {
  impl_->Reopen(std::move(id), std::move(window), background);
}
bool TabArchive::ReopenClosedTabInBackground(
    const sessions::tab_restore::Tab& tab,
    BrowserWindowInterface& window) {
  return impl_->ReopenClosedTabInBackground(tab, window);
}
void TabArchive::Clear(base::Time begin,
                       base::Time end,
                       base::OnceCallback<void(bool)> done) {
  impl_->Clear(begin, end, std::move(done));
}

void ClearTabArchiveHistory(Profile& profile,
                            base::Time begin,
                            base::Time end,
                            base::OnceCallback<void(bool)> done) {
  ForgetStartWindowPage();
  if (auto* archive = TabArchive::ForProfile(profile)) {
    archive->Clear(begin, end, std::move(done));
  } else {
    std::move(done).Run(true);
  }
}

}  // namespace krypton_ui
