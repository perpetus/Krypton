// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.
#include "chrome/browser/ui/krypton_ui/browser_containers.h"

#include <algorithm>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "base/auto_reset.h"
#include "base/containers/flat_set.h"
#include "base/feature_list.h"
#include "base/functional/bind.h"
#include "base/scoped_observation.h"
#include "base/strings/string_util.h"
#include "base/uuid.h"
#include "brave/browser/containers/container_specifier_utils.h"
#include "brave/browser/containers/containers_service_factory.h"
#include "brave/components/containers/content/browser/storage_partition_utils.h"
#include "brave/components/containers/core/browser/containers_service.h"
#include "brave/components/containers/core/browser/containers_settings_handler.h"
#include "brave/components/containers/core/browser/pref_names.h"
#include "brave/components/containers/core/browser/prefs.h"
#include "brave/components/containers/core/browser/unknown_container.h"
#include "brave/components/containers/core/common/features.h"
#include "brave/components/containers/core/mojom/containers.mojom.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/profiles/profile_observer.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/krypton_ui/browser_adapter.h"
#include "chrome/browser/ui/krypton_ui/browser_service_model.h"
#include "chrome/browser/ui/krypton_ui/container_navigation.h"
#include "chrome/browser/ui/krypton_ui/container_open_menu.h"
#include "chrome/browser/ui/krypton_ui/include/krypton_ui/abi.h"
#include "chrome/browser/ui/krypton_ui/quick_window.h"
#include "chrome/browser/ui/krypton_ui/space_profiles.h"
#include "chrome/browser/ui/krypton_ui/workspace_container_prefs.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "components/tabs/public/tab_interface.h"

namespace krypton_ui {
namespace {

using Container = containers::mojom::Container;
using Catalog = std::vector<containers::mojom::ContainerPtr>;

KrStr Borrow(std::string_view text) {
  return {text.data(), text.size()};
}

std::string_view Read(KrStr text) {
  return text.data ? std::string_view(text.data, text.size)
                   : std::string_view();
}

KrContainer View(const Container& container) {
  return {sizeof(KrContainer), Borrow(container.id), Borrow(container.name),
          static_cast<uint32_t>(container.icon), container.background_color};
}

containers::ContainersService* GetService(Profile& profile) {
  return profile.IsOffTheRecord()
             ? nullptr
             : ContainersServiceFactory::GetForProfile(&profile);
}

bool Editable(Profile& profile, std::string_view id) {
  auto* service = GetService(profile);
  return service && service->ShouldShowContainerControls() &&
         containers::GetContainerFromPrefs(*profile.GetPrefs(), id);
}

std::optional<content::StoragePartitionConfig> Partition(Profile& profile,
                                                         std::string_view id) {
  if (id.empty() || !Editable(profile, id)) {
    return std::nullopt;
  }
  return containers::GetStoragePartitionConfigForContainerSpecifier(
      &profile, containers::ContainerId(std::string(id)));
}

void PublishSnapshot(const KrShellUI& api,
                     KrProfileId id,
                     bool available,
                     const Catalog& catalog) {
  std::vector<KrContainer> rows;
  rows.reserve(catalog.size());
  for (const auto& container : catalog) {
    rows.push_back(View(*container));
  }
  const KrContainerCatalog view{sizeof(view),
                                id,
                                available ? KR_CONTAINER_CATALOG_AVAILABLE : 0u,
                                rows.data(),
                                rows.size(),
                                sizeof(KrContainer)};
  std::ignore = api.set_containers(api.self, &view);
}

}  // namespace

struct BrowserContainers::ProfileState final
    : containers::ContainersServiceObserver,
      ProfileObserver {
  ProfileState(BrowserContainers& owner, Profile& profile)
      : owner(owner),
        profile(profile),
        id(SpaceProfileIdFor(profile.GetPath())) {
    profile_observation.Observe(&profile);
    if (auto* service = GetService(profile)) {
      service_observation.Observe(service);
      prefs.Init(profile.GetPrefs());
      prefs.Add(containers::prefs::kContainersEnabled,
                base::BindRepeating(&ProfileState::OnContainersListChanged,
                                    base::Unretained(this)));
    }
  }

  void OnContainersListChanged() override {
    owner->PublishCatalogChange(*this, /*snapshot=*/false);
  }
  void OnProfileWillBeDestroyed(Profile*) override { owner->RemoveProfile(id); }

  const raw_ref<BrowserContainers> owner;
  const raw_ref<Profile> profile;
  const KrProfileId id;
  Catalog catalog;
  std::optional<bool> available;
  std::string_view moving;
  base::ScopedObservation<Profile, ProfileObserver> profile_observation{this};
  base::ScopedObservation<containers::ContainersService,
                          containers::ContainersServiceObserver>
      service_observation{this};
  PrefChangeRegistrar prefs;
};

BrowserContainers::BrowserContainers(BrowserAdapter& owner) : owner_(owner) {}
BrowserContainers::~BrowserContainers() = default;

void BrowserContainers::Bind(KrBrowser& host) {
  host.request_containers = [](void* self, KrProfileId profile) noexcept {
    auto& containers = static_cast<BrowserAdapter*>(self)->containers_;
    return containers ? containers->RequestCatalog(profile)
                      : KR_ERR_UNSUPPORTED;
  };
  host.edit_container = [](void* self, const KrContainerEdit* edit) noexcept {
    auto& containers = static_cast<BrowserAdapter*>(self)->containers_;
    return containers ? containers->Edit(edit) : KR_ERR_UNSUPPORTED;
  };
  host.new_tab_in_container = [](void* self, KrSpaceId space,
                                 KrProfileId profile, KrStr id) noexcept {
    auto& containers = static_cast<BrowserAdapter*>(self)->containers_;
    return containers ? containers->NewTab(space, profile, id)
                      : KR_ERR_UNSUPPORTED;
  };
  host.set_next_tab_container = [](void* self, KrSpaceId space,
                                   KrProfileId profile, KrStr id) noexcept {
    auto& containers = static_cast<BrowserAdapter*>(self)->containers_;
    if (!containers) {
      return KR_ERR_UNSUPPORTED;
    }
    containers->next_tab_.reset();
    const auto result = containers->CheckNewTab(space, profile, id);
    if (result == KR_OK) {
      containers->next_tab_.emplace(Read(id));
    }
    return result;
  };
  host.request_space_default_container = [](void* self,
                                            KrSpaceId space) noexcept {
    auto& containers = static_cast<BrowserAdapter*>(self)->containers_;
    return containers ? containers->RequestSpaceDefault(space)
                      : KR_ERR_UNSUPPORTED;
  };
  host.set_space_default_container =
      [](void* self, KrSpaceId space, KrProfileId profile, KrStr id) noexcept {
        auto& containers = static_cast<BrowserAdapter*>(self)->containers_;
        return containers ? containers->SetSpaceDefault(space, profile, id)
                          : KR_ERR_UNSUPPORTED;
      };
}

bool BrowserContainers::CanPublish() const {
  const auto* api = owner_->session_.api();
  return !owner_->closed_ && owner_->browser_->GetWindow() &&
         !owner_->browser_->IsDeleteScheduled() &&
         !IsQuickWindow(*owner_->browser_) && api &&
         KR_HAS_SLOT(api, KrShellUI, set_containers) && api->set_containers;
}

void BrowserContainers::Start() {
  if (!CanPublish() || owner_->browser_->GetProfile()->IsOffTheRecord()) {
    return;
  }
  workspace_prefs_.Init(&owner_->WindowPrefs());
  workspace_prefs_.Add(
      kWorkspaceContainersPref,
      base::BindRepeating(&BrowserContainers::PublishSpaceDefaults,
                          weak_factory_.GetWeakPtr()));
  PublishCatalogChange(Observe(*owner_->browser_->GetProfile()),
                       /*snapshot=*/true);
  // The Spaces were published before the window could take their defaults.
  SpaceProfilesPublished();
}

std::optional<base::FilePath> BrowserContainers::ProfilePath(
    KrProfileId id) const {
  const auto path = SpaceProfilePath(id);
  auto& owner = owner_->CatalogProfile();
  if (!path || owner.IsOffTheRecord()) {
    return std::nullopt;
  }
  if (*path == owner.GetPath()) {
    return path;
  }
  const auto choices = ListSpaceProfiles(owner);
  return std::ranges::contains(choices, *path, &SpaceProfileChoice::path)
             ? path
             : std::nullopt;
}

std::optional<base::FilePath> BrowserContainers::SpacePath(
    KrSpaceId space) const {
  const auto* value = owner_->FindSpace(space);
  if (!value || owner_->CatalogProfile().IsOffTheRecord()) {
    return std::nullopt;
  }
  auto resolved = ResolveSpaceProfile(owner_->CatalogProfile(), *value);
  if (resolved.status == SpaceProfileStatus::kOwner ||
      resolved.status == SpaceProfileStatus::kAvailable) {
    return std::move(resolved.path);
  }
  return std::nullopt;
}

Profile* BrowserContainers::LoadedProfile(const base::FilePath& path) const {
  auto* current = owner_->browser_->GetProfile();
  if (path == current->GetPath()) {
    return current;
  }
  auto* manager =
      g_browser_process ? g_browser_process->profile_manager() : nullptr;
  return manager ? manager->GetProfileByPath(path) : nullptr;
}

BrowserContainers::ProfileState& BrowserContainers::Observe(Profile& profile) {
  const auto id = SpaceProfileIdFor(profile.GetPath());
  auto& state = profiles_[id];
  if (!state) {
    state = std::make_unique<ProfileState>(*this, profile);
  }
  return *state;
}

void BrowserContainers::RemoveProfile(KrProfileId id) {
  profiles_.erase(id);
  if (CanPublish()) {
    PublishSnapshot(*owner_->session_.api(), id, false, {});
  }
}

KrResult BrowserContainers::RequestCatalog(KrProfileId id) {
  if (!CanPublish() || !owner_->GetLiveWindow()) {
    return KR_ERR_UNSUPPORTED;
  }
  if (!id) {
    return KR_ERR_INVALID_ARGUMENT;
  }
  const auto path = ProfilePath(id);
  if (auto* profile = path ? LoadedProfile(*path) : nullptr) {
    PublishRequestedCatalog(id, profile);
    return KR_OK;
  }
  auto* manager =
      g_browser_process ? g_browser_process->profile_manager() : nullptr;
  if (!path ||
      !base::FeatureList::IsEnabled(containers::features::kContainers) ||
      !manager ||
      !manager->LoadProfileByPath(
          *path, /*incognito=*/false,
          base::BindOnce(&BrowserContainers::PublishRequestedCatalog,
                         weak_factory_.GetWeakPtr(), id))) {
    PublishRequestedCatalog(id, nullptr);
  }
  return KR_OK;
}

void BrowserContainers::PublishRequestedCatalog(KrProfileId id,
                                                Profile* profile) {
  if (!CanPublish() || !owner_->GetLiveWindow()) {
    return;
  }
  if (profile && ProfilePath(id) == profile->GetPath()) {
    PublishCatalogChange(Observe(*profile), /*snapshot=*/true);
  } else {
    PublishSnapshot(*owner_->session_.api(), id, false, {});
  }
}

void BrowserContainers::PublishCatalogChange(ProfileState& state,
                                             bool snapshot) {
  if (!CanPublish()) {
    return;
  }
  const auto& api = *owner_->session_.api();
  const auto* service = GetService(*state.profile);
  const bool available = service && service->ShouldShowContainerControls();
  Catalog current = available ? service->GetContainers() : Catalog();
  base::flat_set<std::string> ids;
  for (const auto& item : current) {
    ids.insert(item->id);
  }
  if (snapshot || state.available != available ||
      !KR_HAS_SLOT(&api, KrShellUI, container_removed) ||
      !api.container_inserted || !api.container_updated ||
      !api.container_moved || !api.container_removed) {
    PublishSnapshot(api, state.id, available, current);
  } else {
    std::vector<std::string_view> order;
    for (const auto& old : state.catalog) {
      if (ids.contains(old->id)) {
        order.push_back(old->id);
      } else {
        std::ignore =
            api.container_removed(api.self, state.id, Borrow(old->id));
        if (&state.profile.get() == owner_->browser_->GetProfile() &&
            live_containers_.contains(old->id) &&
            KR_HAS_SLOT(&api, KrShellUI, upsert_runtime_container) &&
            api.upsert_runtime_container) {
          const auto view = View(*old);
          std::ignore = api.upsert_runtime_container(api.self, state.id, &view);
        }
      }
    }
    auto move = [&](size_t from, size_t to) {
      const auto id = order[from];
      order.erase(order.begin() + from);
      order.insert(order.begin() + to, id);
      std::ignore = api.container_moved(api.self, state.id, Borrow(id), to);
    };
    if (!state.moving.empty() && order.size() == current.size()) {
      const auto from = std::ranges::find(order, state.moving);
      const auto to = std::ranges::find(current, state.moving, &Container::id);
      if (from != order.end() && to != current.end()) {
        move(from - order.begin(), to - current.begin());
      }
    }
    for (size_t index = 0; index < current.size(); ++index) {
      const auto& item = current[index];
      const auto old =
          std::ranges::find(state.catalog, item->id, &Container::id);
      const auto view = View(*item);
      if (old == state.catalog.end()) {
        order.insert(order.begin() + index, item->id);
        std::ignore = api.container_inserted(api.self, state.id, index, &view);
        continue;
      }
      const auto found = std::ranges::find(order, item->id);
      if (static_cast<size_t>(found - order.begin()) != index) {
        move(found - order.begin(), index);
      }
      if (**old != *item) {
        std::ignore = api.container_updated(api.self, state.id, &view);
      }
    }
  }
  state.available = available;
  state.catalog = std::move(current);
  if (available) {
    if (auto& draft = owner_->space_draft_;
        draft && !draft->committed &&
        &state.profile.get() == &owner_->CatalogProfile() &&
        !ids.contains(draft->container)) {
      draft->container.clear();
    }
    PruneWorkspaceContainers(owner_->WindowPrefs(),
                             state.profile->GetBaseName().AsUTF8Unsafe(), ids);
  }
  PublishSpaceDefaults();
}

KrResult BrowserContainers::Edit(const KrContainerEdit* edit) {
  if (!CanPublish() || !owner_->GetLiveWindow()) {
    return KR_ERR_UNSUPPORTED;
  }
  if (!edit || !KR_HAS_FIELD(edit, KrContainerEdit, index) ||
      (edit->id.size && !edit->id.data) ||
      (edit->name.size && !edit->name.data)) {
    return KR_ERR_INVALID_ARGUMENT;
  }
  const auto path = ProfilePath(edit->profile);
  auto* profile = path ? LoadedProfile(*path) : nullptr;
  auto* service = profile ? GetService(*profile) : nullptr;
  if (!service || !service->ShouldShowContainerControls()) {
    return KR_ERR_UNSUPPORTED;
  }
  auto current = service->GetContainers();
  const auto found = std::ranges::find(current, Read(edit->id), &Container::id);
  if (edit->kind == KR_CONTAINER_CREATE || edit->kind == KR_CONTAINER_UPDATE) {
    const bool create = edit->kind == KR_CONTAINER_CREATE;
    const auto name = Read(edit->name);
    if ((create ? !Read(edit->id).empty() : found == current.end()) ||
        !base::IsStringUTF8(name) || name.contains('\0') ||
        edit->icon > KR_CONTAINER_ICON_MESSAGING) {
      return KR_ERR_INVALID_ARGUMENT;
    }
    auto item = Container::New(
        create ? base::Uuid::GenerateRandomV4().AsLowercaseString()
               : (*found)->id,
        std::string(name), static_cast<containers::mojom::Icon>(edit->icon),
        edit->color);
    if (containers::ContainersSettingsHandler::
            ValidateEditableContainerProperties(item)) {
      return KR_ERR_INVALID_ARGUMENT;
    }
    if (create) {
      current.push_back(std::move(item));
    } else {
      *found = std::move(item);
    }
  } else if (found == current.end()) {
    return KR_ERR_INVALID_ARGUMENT;
  } else if (edit->kind == KR_CONTAINER_REMOVE) {
    current.erase(found);
  } else if (edit->kind == KR_CONTAINER_MOVE && edit->index < current.size()) {
    if (static_cast<size_t>(found - current.begin()) == edit->index) {
      return KR_OK;
    }
    auto item = std::move(*found);
    current.erase(found);
    current.insert(current.begin() + edit->index, std::move(item));
  } else {
    return KR_ERR_INVALID_ARGUMENT;
  }
  auto& state = Observe(*profile);
  base::AutoReset moving(&state.moving, edit->kind == KR_CONTAINER_MOVE
                                            ? Read(edit->id)
                                            : std::string_view());
  containers::SetContainersToPrefs(current, *profile->GetPrefs());
  return KR_OK;
}

void BrowserContainers::PublishTab(tabs::TabInterface& tab) {
  if (tab.GetBrowserWindowInterface() != &*owner_->browser_ || !CanPublish() ||
      !base::FeatureList::IsEnabled(containers::features::kContainers)) {
    return;
  }
  const auto& api = *owner_->session_.api();
  if (!KR_HAS_SLOT(&api, KrShellUI, set_tab_container) ||
      !api.set_tab_container) {
    return;
  }
  auto& profile = *owner_->browser_->GetProfile();
  auto* service = GetService(profile);
  if (!service) {
    return;
  }
  const auto tab_id = BrowserAdapter::Identity(tab);
  auto id = containers::GetContainerIdForWebContents(tab.GetContents());
  const auto previous = tabs_.find(tab_id);
  if (previous != tabs_.end() ? previous->second == id : id.empty()) {
    return;
  }
  const auto profile_id = SpaceProfileIdFor(profile.GetPath());
  if (!id.empty() && !live_containers_.contains(id) && !Editable(profile, id) &&
      KR_HAS_SLOT(&api, KrShellUI, upsert_runtime_container) &&
      api.upsert_runtime_container) {
    auto container = service->GetRuntimeContainerById(id);
    if (!container) {
      container = containers::CreateUnknownContainer(id);
    }
    const auto view = View(*container);
    if (api.upsert_runtime_container(api.self, profile_id, &view) != KR_OK) {
      return;
    }
  }
  if (api.set_tab_container(api.self, tab_id, profile_id, Borrow(id)) !=
      KR_OK) {
    return;
  }
  RemoveTab(tab_id);
  if (!id.empty()) {
    ++live_containers_[id];
    tabs_.emplace(tab_id, std::move(id));
  }
}

void BrowserContainers::RemoveTab(KrTabId tab) {
  const auto found = tabs_.find(tab);
  if (found == tabs_.end()) {
    return;
  }
  const auto count = live_containers_.find(found->second);
  if (--count->second == 0) {
    live_containers_.erase(count);
  }
  tabs_.erase(found);
}

void BrowserContainers::SpaceProfilesPublished() {
  if (!CanPublish()) {
    return;
  }
  published_space_profiles_.clear();
  for (const auto& space : owner_->workspaces_.spaces) {
    if (const auto path = SpacePath(space.id)) {
      published_space_profiles_.emplace(space.id, SpaceProfileIdFor(*path));
    }
  }
  if (owner_->space_draft_) {
    published_space_profiles_.insert_or_assign(
        owner_->space_draft_->space.id,
        SpaceProfileIdFor(owner_->CatalogProfile().GetPath()));
  }
  PublishSpaceDefaults();
}

void BrowserContainers::PublishSpaceDefaults() {
  if (!CanPublish() || !workspace_prefs_.prefs()) {
    return;
  }
  base::EraseIf(defaults_, [&](const auto& entry) {
    return !owner_->workspaces_.Contains(entry.first);
  });
  for (const auto& space : owner_->workspaces_.spaces) {
    if (const auto path = SpacePath(space.id)) {
      PublishSpaceDefault(space.id, *path, /*force=*/false);
    } else {
      defaults_.erase(space.id);
    }
  }
  if (owner_->space_draft_ &&
      !owner_->workspaces_.Contains(owner_->space_draft_->space.id)) {
    PublishSpaceDefault(owner_->space_draft_->space.id,
                        owner_->CatalogProfile().GetPath(), /*force=*/false);
  }
}

void BrowserContainers::PublishSpaceDefault(KrSpaceId space,
                                            const base::FilePath& path,
                                            bool force) {
  const auto& api = *owner_->session_.api();
  if (!KR_HAS_SLOT(&api, KrShellUI, set_space_default_container) ||
      !api.set_space_default_container) {
    return;
  }
  const auto profile_id = SpaceProfileIdFor(path);
  const auto published = published_space_profiles_.find(space);
  if (published == published_space_profiles_.end() ||
      published->second != profile_id) {
    return;
  }
  const bool draft =
      owner_->space_draft_ && owner_->space_draft_->space.id == space;
  auto id = draft ? owner_->space_draft_->container
                  : ReadWorkspaceContainer(owner_->WindowPrefs(), space,
                                           path.BaseName().AsUTF8Unsafe());
  if (auto* profile = LoadedProfile(path);
      profile && !id.empty() && !Editable(*profile, id)) {
    id.clear();
  }
  const auto previous = defaults_.find(space);
  if (!force && previous != defaults_.end() &&
      previous->second.first == profile_id && previous->second.second == id) {
    return;
  }
  if (api.set_space_default_container(api.self, space, profile_id,
                                      Borrow(id)) == KR_OK) {
    defaults_.insert_or_assign(space, std::pair(profile_id, std::move(id)));
  }
}

KrResult BrowserContainers::RequestSpaceDefault(KrSpaceId space) {
  if (!CanPublish() || !owner_->GetLiveWindow()) {
    return KR_ERR_UNSUPPORTED;
  }
  if (owner_->space_draft_ && owner_->space_draft_->space.id == space) {
    PublishSpaceDefault(space, owner_->CatalogProfile().GetPath(),
                        /*force=*/true);
    return KR_OK;
  }
  const auto path = SpacePath(space);
  if (!path) {
    return KR_ERR_INVALID_ARGUMENT;
  }
  PublishSpaceDefault(space, *path, /*force=*/true);
  return KR_OK;
}

KrResult BrowserContainers::SetSpaceDefault(KrSpaceId space,
                                            KrProfileId profile,
                                            KrStr id) {
  if (!CanPublish() || !owner_->GetLiveWindow()) {
    return KR_ERR_UNSUPPORTED;
  }
  if (owner_->space_draft_ && owner_->space_draft_->space.id == space) {
    auto& draft = *owner_->space_draft_;
    if (!owner_->CanEditSpaceDraft() || draft.committed) {
      return KR_ERR_UNSUPPORTED;
    }
    const auto& path = owner_->CatalogProfile().GetPath();
    draft.container_valid = SpaceProfileIdFor(path) == profile &&
                            (!id.size || id.data) &&
                            CanUseDraftContainer(Read(id));
    if (!draft.container_valid) {
      return KR_ERR_INVALID_ARGUMENT;
    }
    draft.container = Read(id);
    PublishSpaceDefault(space, path, /*force=*/false);
    return KR_OK;
  }
  const auto path = SpacePath(space);
  if (!path || SpaceProfileIdFor(*path) != profile || (id.size && !id.data)) {
    return KR_ERR_INVALID_ARGUMENT;
  }
  const auto value = Read(id);
  auto* target = LoadedProfile(*path);
  if (!value.empty() && (!target || !Editable(*target, value))) {
    return KR_ERR_INVALID_ARGUMENT;
  }
  WriteWorkspaceContainer(owner_->WindowPrefs(), space,
                          path->BaseName().AsUTF8Unsafe(), value);
  PublishSpaceDefault(space, *path, /*force=*/false);
  return KR_OK;
}

bool BrowserContainers::CanUseDraftContainer(std::string_view id) const {
  return id.empty() || Editable(owner_->CatalogProfile(), id);
}

KrResult BrowserContainers::CheckNewTab(KrSpaceId space,
                                        KrProfileId profile,
                                        KrStr id) const {
  if (!CanPublish() || !owner_->GetLiveWindow() || !owner_->presented_) {
    return KR_ERR_UNSUPPORTED;
  }
  const auto path = SpacePath(space);
  auto& current = *owner_->browser_->GetProfile();
  if (!path || *path != current.GetPath() ||
      SpaceProfileIdFor(*path) != profile || owner_->active_space_ != space ||
      (id.size && (!id.data || !Editable(current, Read(id))))) {
    return KR_ERR_INVALID_ARGUMENT;
  }
  return KR_OK;
}

KrResult BrowserContainers::NewTab(KrSpaceId space,
                                   KrProfileId profile,
                                   KrStr id) {
  if (const auto result = CheckNewTab(space, profile, id); result != KR_OK) {
    return result;
  }
  return owner_->session_.Defer(base::BindOnce(
             &BrowserContainers::OpenTab, weak_factory_.GetWeakPtr(), space,
             owner_->browser_->GetProfile()->GetPath(), std::string(Read(id))))
             ? KR_OK
             : KR_ERR_UNSUPPORTED;
}

base::OnceClosure BrowserAdapter::InChosenContainer(base::OnceClosure open) {
  return containers_ ? containers_->InChosenContainer(std::move(open))
                     : std::move(open);
}

base::OnceClosure BrowserContainers::InChosenContainer(base::OnceClosure open) {
  auto id = std::exchange(next_tab_, std::nullopt);
  if (!id || !open) {
    return open;
  }
  return base::BindOnce(
      [](base::WeakPtr<BrowserContainers> self, std::string id,
         base::OnceClosure open) {
        if (!self || !self->owner_->GetLiveWindow() ||
            (!id.empty() &&
             !Editable(*self->owner_->browser_->GetProfile(), id))) {
          return;
        }
        self->opening_tab_ = std::move(id);
        std::move(open).Run();
        // Opening an address can close the window.
        if (self) {
          self->opening_tab_.reset();
        }
      },
      weak_factory_.GetWeakPtr(), std::move(*id), std::move(open));
}

void BrowserContainers::OpenTab(KrSpaceId space,
                                base::FilePath path,
                                std::string id) {
  if (!owner_->GetLiveWindow() || !owner_->presented_ ||
      owner_->active_space_ != space || SpacePath(space) != path ||
      owner_->browser_->GetProfile()->GetPath() != path) {
    return;
  }
  auto config = Partition(*owner_->browser_->GetProfile(), id);
  if (!id.empty() && !config) {
    return;
  }
  // Without a container the tab must also skip the Space's default, which
  // SpacePartition gives to typed New Tab pages.
  NavigateParams params(&*owner_->browser_,
                        chrome::GetNewTabURL(&*owner_->browser_),
                        id.empty() ? ui::PAGE_TRANSITION_AUTO_TOPLEVEL
                                   : ui::PAGE_TRANSITION_TYPED);
  params.disposition = WindowOpenDisposition::kNewForegroundTab;
  params.storage_partition_config = std::move(config);
  params.web_app_navigation_data.emplace();
  params.web_app_navigation_data->SetNavigationCapturingForceOff(true);
  Navigate(&params);
}

std::optional<content::StoragePartitionConfig> GetSpaceContainerPartition(
    const NavigateParams& params) {
  return BrowserContainers::SpacePartition(params);
}

std::optional<content::StoragePartitionConfig>
BrowserContainers::SpacePartition(const NavigateParams& params) {
  if (!params.browser || params.storage_partition_config ||
      params.source_site_instance || params.opener ||
      (params.disposition != WindowOpenDisposition::kNewForegroundTab &&
       params.disposition != WindowOpenDisposition::kNewBackgroundTab)) {
    return std::nullopt;
  }
  // A new tab opened from the address bar goes straight to its site, without
  // a New Tab page first.
  const bool new_tab_page = ui::PageTransitionCoreTypeIs(
                                params.transition, ui::PAGE_TRANSITION_TYPED) &&
                            params.url == chrome::GetNewTabURL(params.browser);
  const bool address =
      (params.transition & ui::PAGE_TRANSITION_FROM_ADDRESS_BAR) &&
      params.url.SchemeIsHTTPOrHTTPS();
  if (!new_tab_page && !address) {
    return std::nullopt;
  }
  auto* view = BrowserView::GetBrowserViewForBrowser(params.browser);
  auto* owner = view ? view->krypton_ui() : nullptr;
  if (!owner || !owner->GetLiveWindow() || IsQuickWindow(*params.browser)) {
    return std::nullopt;
  }
  const auto space =
      owner->new_tab_space_ ? owner->new_tab_space_ : owner->active_space_;
  if (!owner->HostsSpace(space)) {
    return std::nullopt;
  }
  auto& profile = *params.browser->GetProfile();
  if (owner->containers_ && owner->containers_->opening_tab_) {
    return Partition(profile, *owner->containers_->opening_tab_);
  }
  return Partition(
      profile, ReadWorkspaceContainer(owner->WindowPrefs(), space,
                                      profile.GetBaseName().AsUTF8Unsafe()));
}

bool ManageContainerSettings(BrowserWindowInterface& browser, bool open) {
  if (!browser.GetWindow() || browser.IsDeleteScheduled()) {
    return false;
  }
  const auto* view = BrowserView::GetBrowserViewForBrowser(&browser);
  auto* owner = view ? view->krypton_ui() : nullptr;
  const auto* api =
      owner && owner->browser_initialized() ? owner->session().api() : nullptr;
  if (!api || !KR_HAS_SLOT(api, KrShellUI, set_containers) ||
      !api->set_containers) {
    return false;
  }
  return !open || OpenNativeSettings(api, KR_SETTINGS_CONTAINERS) == KR_OK;
}

}  // namespace krypton_ui
