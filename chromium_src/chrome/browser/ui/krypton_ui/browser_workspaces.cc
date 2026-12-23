// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.
#include <algorithm>
#include <utility>
#include <vector>

#include "base/auto_reset.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/logging.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/content_settings/cookie_settings_factory.h"
#include "chrome/browser/krypton_agent/history_space.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sessions/exit_type_service.h"
#include "chrome/browser/sessions/session_restore.h"
#include "chrome/browser/sessions/session_service.h"
#include "chrome/browser/sessions/session_service_factory.h"
#include "chrome/browser/themes/theme_service.h"
#include "chrome/browser/themes/theme_service_factory.h"
#include "chrome/browser/ui/actions/chrome_action_id.h"
#include "chrome/browser/ui/browser_actions.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/chrome_pages.h"
#include "chrome/browser/ui/krypton_ui/browser_adapter.h"
#include "chrome/browser/ui/krypton_ui/dictation_controller.h"
#include "chrome/browser/ui/krypton_ui/essential_prefs.h"
#include "chrome/browser/ui/krypton_ui/layout_menus.h"
#include "chrome/browser/ui/krypton_ui/layout_prefs.h"
#include "chrome/browser/ui/krypton_ui/multi_page_controller.h"
#include "chrome/browser/ui/krypton_ui/multi_page_session.h"
#include "chrome/browser/ui/krypton_ui/native_extensions.h"
#include "chrome/browser/ui/krypton_ui/native_menus.h"
#include "chrome/browser/ui/krypton_ui/page_capture.h"
#include "chrome/browser/ui/krypton_ui/quick_window.h"
#include "chrome/browser/ui/krypton_ui/sidebar_menu_model.h"
#include "chrome/browser/ui/krypton_ui/site_customization.h"
#include "chrome/browser/ui/krypton_ui/site_data_menu_model.h"
#include "chrome/browser/ui/krypton_ui/site_info_menu.h"
#include "chrome/browser/ui/krypton_ui/site_permissions.h"
#include "chrome/browser/ui/krypton_ui/space_hosts.h"
#include "chrome/browser/ui/krypton_ui/space_profiles.h"
#include "chrome/browser/ui/krypton_ui/translation_menu_model.h"
#include "chrome/browser/ui/krypton_ui/workspace_close.h"
#include "chrome/browser/ui/krypton_ui/workspace_menu.h"
#include "chrome/browser/ui/krypton_ui/workspace_session.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/site_data/page_specific_site_data_dialog.h"
#include "chrome/grit/generated_resources.h"
#include "components/content_settings/core/browser/cookie_settings.h"
#include "components/omnibox/browser/location_bar_model.h"
#include "components/sessions/content/session_tab_helper.h"
#include "components/strings/grit/components_strings.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/clear_site_data_utils.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/weak_document_ptr.h"
#include "content/public/browser/web_contents.h"
#include "ui/actions/actions.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/window_open_disposition.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/menus/simple_menu_model.h"
#include "url/origin.h"

namespace krypton_ui {
namespace {
class SiteToolsOverflow final : public ui::SimpleMenuModel,
                                public ui::SimpleMenuModel::Delegate {
 public:
  enum Command {
    kClearSiteData = 0x6c200000,
    kManageExtensions,
    kAddExtensions,
    kAllSiteSettings,
    kConfirmClearSiteData,
    kCancel,
  };
  using Enabled = base::RepeatingCallback<bool(Command)>;
  using Invoke = base::RepeatingCallback<void(Command)>;

  SiteToolsOverflow(std::u16string origin, Enabled enabled, Invoke invoke)
      : SimpleMenuModel(this),
        enabled_(std::move(enabled)),
        invoke_(std::move(invoke)) {
    AddSubMenu(kClearSiteData, u"Clear cookies and site data\u2026",
               &confirmation_);
    AddSeparator(ui::NORMAL_SEPARATOR);
    AddItemWithStringId(kManageExtensions, IDS_MANAGE_EXTENSIONS);
    AddItem(kAddExtensions, u"Add Extensions");
    AddSeparator(ui::NORMAL_SEPARATOR);
    AddItem(kAllSiteSettings, u"All Site Settings");
    confirmation_.AddTitle(origin);
    confirmation_.AddTitle(
        u"Cookies and site data will be removed. You may be signed out.");
    confirmation_.AddItem(kConfirmClearSiteData, u"Clear data");
    confirmation_.AddItemWithStringId(kCancel, IDS_CANCEL);
  }

  bool IsCommandIdEnabled(int command) const override {
    return command >= kClearSiteData && command <= kCancel &&
           enabled_.Run(static_cast<Command>(command));
  }
  void ExecuteCommand(int command, int event_flags) override {
    if (IsCommandIdEnabled(command) && command != kCancel)
      invoke_.Run(static_cast<Command>(command));
  }

 private:
  const Enabled enabled_;
  const Invoke invoke_;
  ui::SimpleMenuModel confirmation_{this};
};

BrowserAdapter* WorkspaceAdapter(const TabStripModel& model) {
  const auto* active = model.GetActiveTab();
  auto* browser = active ? active->GetBrowserWindowInterface() : nullptr;
  auto* view =
      browser ? BrowserView::GetBrowserViewForBrowser(browser) : nullptr;
  return view ? view->krypton_ui() : nullptr;
}
}  // namespace

bool IsWorkspaceCloseCandidate(const TabStripModel& model,
                               const tabs::TabInterface* candidate) {
  const auto* owner = WorkspaceAdapter(model);
  return !owner || !owner->ready() || !candidate ||
         owner->IsWorkspaceCloseCandidate(*candidate);
}

bool NeedsWorkspaceCloseTarget(content::WebContents* closing) {
  const auto* tab = tabs::TabInterface::MaybeGetFromContents(closing);
  auto* browser = tab ? tab->GetBrowserWindowInterface() : nullptr;
  const auto* owner =
      browser ? WorkspaceAdapter(*browser->GetTabStripModel()) : nullptr;
  return owner && owner->NeedsWorkspaceCloseTarget(*tab);
}

void PrepareWorkspaceCloseTarget(content::WebContents* closing) {
  auto* tab = tabs::TabInterface::MaybeGetFromContents(closing);
  auto* browser = tab ? tab->GetBrowserWindowInterface() : nullptr;
  if (auto* owner =
          browser ? WorkspaceAdapter(*browser->GetTabStripModel()) : nullptr) {
    owner->PrepareWorkspaceCloseTarget(*tab);
  }
}

bool BrowserAdapter::IsWorkspaceCloseCandidate(
    const tabs::TabInterface& tab) const {
  return EssentialForTab(tab.GetContents()) ||
         WorkspaceForTab(tab.GetContents()) == active_space_;
}

bool BrowserAdapter::NeedsWorkspaceCloseTarget(
    const tabs::TabInterface& closing) const {
  if (closed_ || !ready() || !closing.IsActivated() ||
      IsTransientGlance(closing.GetContents())) {
    return false;
  }
  const auto* model = browser_->GetTabStripModel();
  if (model->count() <= 1) {
    return false;  // Chromium still closes the final window tab normally.
  }
  for (const auto* tab : *model) {
    if (tab != &closing && IsWorkspaceCloseCandidate(*tab)) {
      return false;
    }
  }
  return true;
}

void BrowserAdapter::PrepareWorkspaceCloseTarget(tabs::TabInterface& closing) {
  if (!NeedsWorkspaceCloseTarget(closing)) {
    return;
  }
  const base::AutoReset<KrSpaceId> workspace(&new_tab_space_, active_space_);
  // Keep the closing page selected until Chromium removes it. Native close
  // selection then activates this tab through its normal Store/RestoreFocus.
  chrome::AddTabAt(&*browser_, GURL(), -1, /*foreground=*/false);
}
void BrowserAdapter::PublishWorkspaces() {
  if (IsQuickWindow(*browser_)) {
    PublishQuickWindowInfo();
    return;
  }
  const auto* api = session_.api();
  if (!api) {
    return;
  }
  const auto accent = view_->GetColorProvider()->GetColor(ui::kColorAccent);
  published_workspace_fallback_accent_.reset();
  std::vector<KrSpace> spaces;
  spaces.reserve(workspaces_.spaces.size() + (space_draft_ ? 1 : 0));
  const auto append = [&](const Workspace& space) {
    if (!space.color) {
      published_workspace_fallback_accent_ = accent;
    }
    const auto color = space.color ? space.color : accent;
    spaces.push_back({sizeof(KrSpace),
                      space.id,
                      {space.name.data(), space.name.size()},
                      {space.glyph.data(), space.glyph.size()},
                      color});
  };
  for (const auto& space : workspaces_.spaces) {
    append(space);
  }
  if (space_draft_ && !workspaces_.Contains(space_draft_->space.id)) {
    append(space_draft_->space);
  }
  api->set_spaces(api->self, spaces.data(), spaces.size(), sizeof(KrSpace),
                  PublishedSpace());
  RefreshQuickWindowsForProfile();
}

KrSpaceId BrowserAdapter::PublishedSpace() const {
  return space_draft_ ? space_draft_->space.id : active_space_;
}

KrResult BrowserAdapter::MoveLibrarySpace(KrSpaceId space, size_t index) {
  if (closed_ || browser_->GetProfile()->IsOffTheRecord() ||
      IsQuickWindow(*browser_)) {
    return KR_ERR_UNSUPPORTED;
  }
  return ReorderWorkspace(WindowPrefs(), space, index)
             ? KR_OK
             : KR_ERR_INVALID_ARGUMENT;
}

KrResult BrowserAdapter::MoveLibrarySpaceTab(KrTabId id,
                                             KrSpaceId space,
                                             size_t index) {
  if (!GetLiveWindow() || !HostsSpace(space) || IsQuickWindow(*browser_)) {
    return KR_ERR_UNSUPPORTED;
  }
  auto* model = browser_->GetTabStripModel();
  auto* tab = FindTab(id);
  if (!model || model->closing_all() || !tab || tab->IsActivated() ||
      tab->IsPinned() || tab->GetGroup() || tab->GetSplit() ||
      FolderForTab(tab->GetContents()) || EssentialForTab(tab->GetContents()) ||
      (multi_page_ && multi_page_->Describe(id))) {
    return KR_ERR_INVALID_ARGUMENT;
  }

  const int from = model->GetIndexOfTab(tab);
  int destination = model->count() - 1;
  if (!model->ContainsIndex(from)) {
    return KR_ERR_INVALID_ARGUMENT;
  }
  size_t remaining = index;
  for (int strip_index = 0; strip_index < model->count(); ++strip_index) {
    auto* peer = model->GetTabAtIndex(strip_index);
    if (peer == tab || WorkspaceForTab(peer->GetContents()) != space ||
        EssentialForTab(peer->GetContents())) {
      continue;
    }
    const int without_tab = strip_index - (strip_index > from);
    if (!remaining) {
      destination = without_tab;
      break;
    }
    --remaining;
    destination = without_tab + 1;
  }
  if (remaining) {
    return KR_ERR_INVALID_ARGUMENT;
  }
  destination = std::max(destination, model->IndexOfFirstNonPinnedTab());
  if (destination > 0 && destination < model->count() - 1) {
    const auto peer_at = [model, from](int position) {
      return model->GetTabAtIndex(position + (position >= from));
    };
    const auto* left = peer_at(destination - 1);
    const auto* right = peer_at(destination);
    const auto folder = FolderForTab(left->GetContents());
    if ((left->GetGroup() && left->GetGroup() == right->GetGroup()) ||
        (left->GetSplit() && left->GetSplit() == right->GetSplit()) ||
        (folder && folder == FolderForTab(right->GetContents()))) {
      return KR_ERR_INVALID_ARGUMENT;
    }
  }
  AssignWorkspace(*tab, space);
  PublishTab(*tab);
  model->MoveWebContentsAt(from, destination, /*select_after_move=*/false,
                           /*group=*/std::nullopt);
  return KR_OK;
}

void BrowserAdapter::AssignWorkspace(tabs::TabInterface& tab, KrSpaceId space) {
  // A Space mapped to another profile never receives this browser's tabs.
  // Default always belongs to the catalog owner.
  if (!HostsSpace(space)) {
    space = FallbackSpace();
  }
  if (!space) {
    // No Space of the window uses this profile any more. Keep the tab's
    // record rather than inventing a Space; nothing changes profile.
    return;
  }
  if (const auto* folder = folders_.Find(FolderForTab(tab.GetContents()));
      folder && folder->space != space) {
    AssignFolder(tab, 0);
  }
  if (multi_page_ && !multi_page_->editing_group() &&
      multi_page_->MoveGroup(Identity(tab), space)) {
    return;
  }
  // Space ids are unique per catalog. A hosted tab records which window
  // profile's catalog its Space belongs to.
  const auto catalog = CatalogKey();
  const bool catalog_changed =
      WorkspaceCatalogForTab(tab.GetContents()) != catalog;
  const bool space_changed = WorkspaceForTab(tab.GetContents()) != space;
  SetWorkspaceForTab(tab.GetContents(), space);
  SetWorkspaceCatalogForTab(tab.GetContents(), catalog);
  if (space_changed || catalog_changed) {
    SavePinnedTabMetadata(tab);
  }
  if (auto* service =
          SessionServiceFactory::GetForProfile(browser_->GetProfile())) {
    const auto id = sessions::SessionTabHelper::IdForTab(tab.GetContents());
    if (id.is_valid()) {
      service->AddTabExtraData(browser_->GetSessionID(), id,
                               kWorkspaceSessionKey,
                               base::NumberToString(space));
      if (catalog_changed || !catalog.empty()) {
        service->AddTabExtraData(browser_->GetSessionID(), id,
                                 kWorkspaceCatalogSessionKey, catalog);
      }
    }
  }
}
void BrowserAdapter::EnsureWorkspace(tabs::TabInterface& tab) {
  auto* contents = tab.GetContents();
  auto space = WorkspaceForTab(contents);
  if (space && WorkspaceCatalogForTab(contents) != CatalogKey()) {
    // The id belongs to another window profile's catalog: a hosted tab
    // restored before its frame, or dragged into a standalone window. Keep it
    // for adoption by its frame; it never selects this catalog's Space.
    if (!orphan_of_.empty() && !WorkspaceCatalogForTab(contents).empty()) {
      orphan_spaces_.insert_or_assign(
          Identity(tab), std::pair(space, WorkspaceCatalogForTab(contents)));
      // Keep the durable tab record intact until its frame adopts it. Session
      // rebuilding can run before adoption; an in-memory copy alone would
      // permanently replace the foreign catalog and Space with local ids.
      return;
    }
    space = 0;
    SetFolderForTab(contents, 0);
  }
  if (!space) {
    space = new_tab_space_ ? new_tab_space_ : active_space_;
    const auto index = browser_->GetTabStripModel()->GetIndexOfTab(&tab);
    if (!new_tab_space_ && index != TabStripModel::kNoTab) {
      if (const auto* opener =
              browser_->GetTabStripModel()->GetOpenerOfTabAt(index)) {
        const auto opener_space = WorkspaceForTab(opener->GetContents());
        if (!EssentialForTab(opener->GetContents()) &&
            HostsSpace(opener_space)) {
          space = opener_space;
        }
      }
    }
  }
  if (!HostsSpace(space)) {
    space = FallbackSpace();
  }
  AssignWorkspace(tab, space);
}

void BrowserAdapter::AssignEssential(tabs::TabInterface& tab, uint64_t id) {
  SetEssentialForTab(tab.GetContents(), id);
  OnArchiveTabChanged();
  if (auto* service =
          SessionServiceFactory::GetForProfile(browser_->GetProfile())) {
    const auto session =
        sessions::SessionTabHelper::IdForTab(tab.GetContents());
    if (session.is_valid()) {
      service->AddTabExtraData(browser_->GetSessionID(), session,
                               kEssentialSessionKey, base::NumberToString(id));
    }
  }
}

void BrowserAdapter::SetEssential(tabs::TabInterface& tab, bool enabled) {
  if (enabled && multi_page_ && multi_page_->Describe(Identity(tab))) {
    return;
  }
  if (browser_->GetProfile()->IsOffTheRecord() ||
      tab.GetBrowserWindowInterface() != &*browser_) {
    return;
  }
  const auto icon = site_customization_ ? site_customization_->Glyph(tab)
                                        : TabIconForTab(tab.GetContents());
  const auto previous = EssentialForTab(tab.GetContents());
  if (enabled && FolderForTab(tab.GetContents())) {
    AssignFolder(tab, 0);
  }
  if ((previous != 0) == enabled) {
    return;
  }
  auto& prefs = *browser_->GetProfile()->GetPrefs();
  if (enabled) {
    const auto next = ReadEssentials(prefs).next_id;
    if (!next) {
      return;
    }
    // Mark the real tab before synchronous preference observers restore the
    // catalog in this window and other windows belonging to the profile.
    AssignEssential(tab, next);
    const auto saved =
        SaveEssential(prefs, 0, tab.GetContents()->GetVisibleURL().spec());
    if (!saved) {
      AssignEssential(tab, 0);
    }
  } else {
    AssignEssential(tab, 0);
    std::ignore = RemoveEssential(prefs, previous);
  }
  if (!icon.empty() && site_customization_) {
    site_customization_->SetTabIcon(Identity(tab), icon);
  }
  PublishTab(tab);
  PublishSelection();
}

void BrowserAdapter::OnEssentialsChanged() {
  if (closed_ || restoring_essentials_ ||
      browser_->GetType() != BrowserWindowInterface::Type::TYPE_NORMAL ||
      browser_->GetProfile()->IsOffTheRecord() ||
      SessionRestore::IsRestoring(browser_->GetProfile())) {
    return;
  }
  const auto* exit_type =
      ExitTypeService::GetInstanceForProfile(browser_->GetProfile());
  if (exit_type && exit_type->waiting_for_user_to_ack_crash()) {
    // IsRestoring() is still false while the crash prompt is open. Creating
    // catalog tabs now races the later recovery, which restores their saved
    // Essential identities and pinned states and would leave duplicate pages.
    return;
  }
  const base::AutoReset<bool> restoring(&restoring_essentials_, true);
  menus_->CloseAll();
  const auto catalog = ReadEssentials(*browser_->GetProfile()->GetPrefs());
  std::vector<uint64_t> present;
  for (auto* tab : *browser_->GetTabStripModel()) {
    const auto id = EssentialForTab(tab->GetContents());
    if (!id) {
      continue;
    }
    if (std::ranges::none_of(
            catalog.items,
            [id](const auto& entry) { return entry.id == id; }) ||
        std::ranges::contains(present, id)) {
      AssignEssential(*tab, 0);
      PublishTab(*tab);
    } else {
      present.push_back(id);
    }
  }
  for (const auto& entry : catalog.items) {
    if (std::ranges::contains(present, entry.id)) {
      continue;
    }
    const GURL url(entry.url);
    bool adopted = false;
    for (auto* tab : *browser_->GetTabStripModel()) {
      if (!EssentialForTab(tab->GetContents()) &&
          !IsTransientGlance(tab->GetContents()) &&
          (!multi_page_ || !multi_page_->Describe(Identity(*tab))) &&
          tab->GetContents()->GetVisibleURL() == url) {
        AssignEssential(*tab, entry.id);
        if (!entry.custom_title.empty()) {
          SetCustomTitleForTab(tab->GetContents(), entry.custom_title);
        }
        PublishTab(*tab);
        adopted = true;
        break;
      }
    }
    if (adopted) {
      continue;
    }
    const base::AutoReset<uint64_t> essential(&new_essential_, entry.id);
    const base::AutoReset<KrSpaceId> workspace(&new_tab_space_, active_space_);
    NavigateParams params(&*browser_, url, ui::PAGE_TRANSITION_AUTO_BOOKMARK);
    params.disposition = WindowOpenDisposition::kNewBackgroundTab;
    params.user_gesture = false;
    Navigate(&params);
    if (auto* contents = params.navigated_or_inserted_contents.get();
        contents && !entry.custom_title.empty()) {
      SetCustomTitleForTab(contents, entry.custom_title);
      if (auto* tab = tabs::TabInterface::MaybeGetFromContents(contents)) {
        PublishTab(*tab);
      }
    }
  }
  // Apply the shared catalog order without selecting a tab or changing focus.
  // Chromium retains its pinned-tab boundaries and all ordinary-tab ordering.
  auto* model = browser_->GetTabStripModel();
  int destination = 0;
  for (const auto& entry : catalog.items) {
    tabs::TabInterface* essential = nullptr;
    for (auto* tab : *model)
      if (EssentialForTab(tab->GetContents()) == entry.id) {
        essential = tab;
        break;
      }
    if (!essential)
      continue;
    if (model->GetIndexOfTab(essential) != destination)
      model->MoveWebContentsAt(model->GetIndexOfTab(essential), destination,
                               false);
    destination = model->GetIndexOfTab(essential) + 1;
  }
  PublishSelection();
}

void BrowserAdapter::UpdateEssential(tabs::TabInterface& tab) {
  const auto id = EssentialForTab(tab.GetContents());
  if (id && !restoring_essentials_ &&
      !browser_->GetProfile()->IsOffTheRecord()) {
    std::ignore = SaveEssential(*browser_->GetProfile()->GetPrefs(), id,
                                tab.GetContents()->GetVisibleURL().spec());
  }
}
void BrowserAdapter::OnWorkspacesChanged() {
  menus_->CloseAll();
  workspaces_ = ReadWorkspaces(WindowPrefs());
  if (CanFolders()) {
    auto folders = ReadFolders(WindowPrefs());
    bool changed = false;
    for (auto& folder : folders.items) {
      if (!HostsSpace(folder.space)) {
        folder.space = kDefaultWorkspace;
        changed = true;
      }
    }
    if (changed) {
      std::ignore = WriteFolders(WindowPrefs(), folders);
    }
  }
  workspace_themes_.Retain(workspaces_);
  if (hosted_) {
    // The frame owns the window's Space selection; it resyncs hosts after
    // handling the same change.
    if (frame_ && active_space_ != frame_->active_space_) {
      DiscardSpaceDraft();
      active_space_ = frame_->active_space_;
    }
  } else {
    auto* presenter = space_hosts_ ? space_hosts_->presented() : nullptr;
    const bool shown =
        HostsSpace(active_space_) ||
        (presenter &&
         SpaceUsesProfile(active_space_, presenter->HostProfile()->GetPath()));
    if (!shown) {
      // The presented Space was removed or now uses another profile. Its tabs
      // stay in their own profile's Browser; show the owner's Default Space.
      DiscardSpaceDraft();
      active_space_ = kDefaultWorkspace;
      RememberWorkspace(WindowPrefs(), active_space_);
      if (space_hosts_) {
        space_hosts_->PresentFrame();
      }
    }
  }
  for (auto* tab : *browser_->GetTabStripModel()) {
    if (!HostsSpace(WorkspaceForTab(tab->GetContents()))) {
      AssignWorkspace(*tab, hosted_ ? FallbackSpace() : kDefaultWorkspace);
      PublishTab(*tab);
    }
  }
  PublishWorkspaces();
  PublishTheme();
  SyncHostsActiveSpace();
  SchedulePublishSpaceProfiles();
}
void BrowserAdapter::SwitchWorkspace(KrSpaceId space) {
  if (space_draft_ && space_draft_->space.id == space &&
      !space_draft_->committed) {
    return;
  }
  if (hosted_) {
    // The frame decides which profile presents the window.
    if (frame_) {
      frame_->SwitchWorkspace(space);
    }
    return;
  }
  const auto* value = FindSpace(space);
  if (!value) {
    return;
  }
  menus_->CloseAll();
  const auto resolved = ResolveSpaceProfile(*browser_->GetProfile(), *value);
  if (resolved.status == SpaceProfileStatus::kMissing ||
      resolved.status == SpaceProfileStatus::kUnavailable) {
    // Never fall back to this window's profile.
    NotifySpaceUnavailable();
    return;
  }
  if (multi_page_ && !multi_page_->BeforeWorkspaceChange(space)) {
    return;
  }
  const bool discarded_draft = DiscardSpaceDraft();
  if (auto* presenter = space_hosts_ ? space_hosts_->presented() : nullptr) {
    const bool presenter_had_draft = presenter->DiscardSpaceDraft();
    if (presenter_had_draft && presenter->GetLiveWindow()) {
      presenter->PublishWorkspaces();
      presenter->PublishSpaceProfiles();
      presenter->PublishTheme();
    }
  }
  if (resolved.status == SpaceProfileStatus::kAvailable) {
    // That profile's host shows the Space once it exists; HostShowedSpace
    // then records the selection. Loading is asynchronous and superseded by
    // any later switch.
    if (discarded_draft) {
      PublishWorkspaces();
      PublishSpaceProfiles();
      PublishTheme();
    }
    EnsureSpaceHosts().Present(space, resolved.path);
    return;
  }
  active_space_ = space;
  RememberWorkspace(WindowPrefs(), space);
  PublishWorkspaces();
  if (discarded_draft) {
    PublishSpaceProfiles();
    PublishTheme();
  }
  SyncHostsActiveSpace();
  if (space_hosts_) {
    space_hosts_->PresentFrame();
  }
  SelectSpaceTab(space);
}
void BrowserAdapter::EditWorkspace(uint32_t kind, Workspace value) {
  if (space_draft_ && value.id == space_draft_->space.id) {
    if (kind == KR_WORKSPACE_UPSERT && CanEditSpaceDraft() &&
        !space_draft_->committed) {
      space_draft_->edited = NormalizeWorkspace(value);
      if (space_draft_->edited) {
        space_draft_->space = std::move(value);
      }
    }
    return;
  }
  if (hosted_) {
    // The catalog belongs to the frame's profile.
    if (frame_) {
      frame_->EditWorkspace(kind, std::move(value));
    }
    return;
  }
  auto& prefs = WindowPrefs();
  if (kind == KR_WORKSPACE_REMOVE) {
    auto& profile = *browser_->GetProfile();
    // Tabs of another profile's Space cannot move to this profile's Default.
    if (const auto* space = FindSpace(value.id);
        space && !space->profile.empty() &&
        SpacesInUse(profile).contains(value.id)) {
      NotifyPresented("Close this Space's tabs to remove it.");
      return;
    }
    // The synchronous pref notification migrates affected tabs in all windows.
    if (RemoveWorkspace(prefs, value.id)) {
      krypton_agent::NotifySpaceRemoved(profile, value.id);
    }
  } else if (kind == KR_WORKSPACE_UPSERT) {
    const bool create = !value.id;
    const auto id = SaveWorkspace(prefs, std::move(value));
    if (create && id) {
      SwitchWorkspace(*id);
    }
  }
}
std::unique_ptr<ui::MenuModel> BrowserAdapter::CreateWorkspaceMenu(
    KrSpaceId target) {
  auto* tab = browser_->GetActiveTabInterface();
  if (multi_page_) {
    tab = multi_page_->PresentedTab(tab);
  }
  return std::make_unique<WorkspaceMenuModel>(
      workspaces_, active_space_, target, tab != nullptr,
      base::BindRepeating(
          [](base::WeakPtr<BrowserAdapter> owner,
             base::WeakPtr<tabs::TabInterface> tab,
             WorkspaceMenuModel::Operation operation, KrSpaceId space) {
            if (!owner) {
              return;
            }
            switch (operation) {
              case WorkspaceMenuModel::Operation::kSwitch:
                owner->SwitchWorkspace(space);
                break;
              case WorkspaceMenuModel::Operation::kCreate:
              case WorkspaceMenuModel::Operation::kEdit:
                if (!space || owner->workspaces_.Contains(space)) {
                  // Opening the editor is the first time profile choices
                  // matter; observe them from now on.
                  if (!owner->CatalogProfile().IsOffTheRecord()) {
                    std::ignore = owner->ProfileDirectory();
                  }
                  owner->PublishSpaceProfiles();
                  if (const auto* api = owner->session_.api();
                      KR_HAS_SLOT(api, KrShellUI, show_workspace_editor) &&
                      api->show_workspace_editor) {
                    std::ignore = api->show_workspace_editor(api->self, space);
                  }
                }
                break;
              case WorkspaceMenuModel::Operation::kMoveTab:
                if (tab &&
                    tab.get() ==
                        (owner->multi_page_
                             ? owner->multi_page_->PresentedTab(
                                   owner->browser_->GetActiveTabInterface())
                             : owner->browser_->GetActiveTabInterface()) &&
                    owner->HostsSpace(space)) {
                  owner->MoveTab(
                      Identity(*tab), space,
                      base::checked_cast<size_t>(
                          owner->browser_->GetTabStripModel()->GetIndexOfTab(
                              tab.get())));
                }
                break;
              case WorkspaceMenuModel::Operation::kTheme:
                owner->ShowThemeEditor(space);
                break;
            }
          },
          weak_factory_.GetWeakPtr(),
          tab ? tab->GetWeakPtr() : base::WeakPtr<tabs::TabInterface>()),
      !browser_->GetProfile()->IsOffTheRecord());
}
std::unique_ptr<ui::MenuModel> BrowserAdapter::CreateContextMenu(
    uint32_t kind,
    tabs::TabInterface* target,
    uint64_t zone) {
  if (!target || target->GetBrowserWindowInterface() != &*browser_) {
    return nullptr;
  }
  if (kind == KR_MENU_QUICK_WINDOW_SPACES ||
      kind == KR_MENU_QUICK_WINDOW_PROFILES) {
    return CreateQuickWindowMenu(kind, *target);
  }
  auto tab = target->GetWeakPtr();
  auto owner = weak_factory_.GetWeakPtr();
  if (kind == KR_MENU_ACTION && zone == kDictationAction)
    return dictation_ ? dictation_->CreateMenu() : nullptr;
  if (kind == KR_MENU_ACTION && zone == kTranslateAction) {
    return CreateTranslationMenu(
        *target->GetContents(),
        base::BindRepeating(&BrowserAdapter::ScheduleActions, owner));
  }
  if (kind == KR_MENU_SITE_DATA) {
    return CreateSiteDataMenu(*target);
  }
  if (kind == KR_MENU_SECURITY)
    return CreateSiteInfoMenu(*browser_, *target);
  if (kind == KR_MENU_TAB) {
    auto can_move = base::BindRepeating(
        [](base::WeakPtr<BrowserAdapter> owner,
           base::WeakPtr<tabs::TabInterface> tab, KrSpaceId space) {
          return owner && tab &&
                 tab->GetBrowserWindowInterface() == &*owner->browser_ &&
                 owner->HostsSpace(space) &&
                 WorkspaceForTab(tab->GetContents()) != space;
        },
        owner, tab);
    return std::make_unique<WorkspaceTabMenuModel>(
        workspaces_, WorkspaceForTab(target->GetContents()), can_move,
        base::BindRepeating(
            [](base::WeakPtr<BrowserAdapter> owner,
               base::WeakPtr<tabs::TabInterface> tab,
               WorkspaceTabMenuModel::CanMove can_move, KrSpaceId space) {
              if (!can_move.Run(space)) {
                return;
              }
              owner->MoveTab(
                  Identity(*tab), space,
                  base::checked_cast<size_t>(
                      owner->browser_->GetTabStripModel()->GetIndexOfTab(
                          tab.get())));
            },
            owner, tab, can_move));
  }
  if (kind != KR_MENU_SIDEBAR || zone > KR_SIDEBAR_ESSENTIALS) {
    return nullptr;
  }
  std::vector<SidebarMenuModel::Action> actions;
  const auto add = [&](int command, actions::ActionId id, int label) {
    auto* action = actions::ActionManager::Get().FindAction(
        id, BrowserActions::From(&*browser_)->root_action_item());
    if (action) {
      actions.push_back(
          {command, action->GetAsWeakPtr(), l10n_util::GetStringUTF16(label)});
    }
  };
  add(IDC_NEW_TAB, kActionNewTab, IDS_NEW_TAB);
  add(IDC_RELOAD, kActionReload, IDS_TAB_CXMENU_RELOAD);
  add(IDC_BOOKMARK_THIS_TAB, kActionBookmarkThisTab, IDS_BOOKMARK_THIS_TAB);
  add(IDC_RESTORE_TAB, kActionRestoreTab, IDS_RESTORE_TAB);
  auto read_state = base::BindRepeating(
      [](base::WeakPtr<BrowserAdapter> owner,
         base::WeakPtr<tabs::TabInterface> tab)
          -> std::optional<SidebarMenuModel::State> {
        if (!owner || !tab ||
            owner->browser_->GetActiveTabInterface() != tab.get()) {
          return std::nullopt;
        }
        const auto* api = owner->session_.api();
        return SidebarMenuModel::State{
            ReadLayoutPrefs(owner->WindowPrefs()).flags,
            KR_HAS_SLOT(api, KrShellUI, show_workspace_editor) &&
                api->show_workspace_editor &&
                !owner->browser_->GetProfile()->IsOffTheRecord(),
            api && api->show_settings,
            api && KR_HAS_SLOT(api, KrShellUI, show_theme_editor) &&
                api->show_theme_editor &&
                !owner->browser_->GetProfile()->IsOffTheRecord(),
            owner->CanFolders(),
            !owner->browser_->GetProfile()->IsOffTheRecord() &&
                !(owner->multi_page_ &&
                  owner->multi_page_->Describe(Identity(*tab))),
            EssentialForTab(tab->GetContents()) != 0,
            owner->CanCreateLiveFolder(KR_LIVE_FOLDER_GITHUB_PULLS),
            owner->CanCreateLiveFolder(KR_LIVE_FOLDER_RSS)};
      },
      owner, tab);
  return std::make_unique<SidebarMenuModel>(
      actions, read_state,
      base::BindRepeating(
          [](base::WeakPtr<BrowserAdapter> owner, int command) {
            return owner &&
                   chrome::IsCommandEnabled(&*owner->browser_, command);
          },
          owner),
      base::BindRepeating(
          [](base::WeakPtr<BrowserAdapter> owner,
             SidebarMenuModel::ReadState read_state,
             SidebarMenuModel::Command command) {
            if (!read_state.Run()) {
              return;
            }
            auto* prefs = &owner->WindowPrefs();
            const auto* api = owner->session_.api();
            if (IsLayoutCommand(command)) {
              auto layout = ReadLayoutPrefs(*prefs);
              if (IsLayoutCommandEnabled(layout.flags, command)) {
                layout.flags = ApplyLayoutCommand(layout.flags, command);
                WriteLayoutPrefs(*prefs, layout);
              }
              return;
            }
            if (IsLiveFolderCommand(command)) {
              owner->CreateLiveFolder(LiveFolderCommandKind(command));
              return;
            }
            switch (command) {
              case SidebarMenuModel::kNewFolder: {
                KrFolderCommand value{};
                value.struct_size = sizeof(value);
                value.kind = KR_FOLDER_CREATE;
                std::ignore =
                    owner->FolderCommand(value, /*rename_created=*/true);
                break;
              }
              case SidebarMenuModel::kToggleEssential:
                if (auto* active = owner->browser_->GetActiveTabInterface())
                  owner->SetEssential(*active,
                                      !EssentialForTab(active->GetContents()));
                break;
              case SidebarMenuModel::kCompact:
              case SidebarMenuModel::kSidebarRight: {
                auto layout = ReadLayoutPrefs(*prefs);
                layout.flags = ApplyLayoutCommand(
                    layout.flags, command == SidebarMenuModel::kCompact
                                      ? kCompactMode
                                      : kSidebarRight);
                WriteLayoutPrefs(*prefs, layout);
                break;
              }
              case SidebarMenuModel::kNewWorkspace:
                if (KR_HAS_SLOT(api, KrShellUI, show_workspace_editor) &&
                    api->show_workspace_editor) {
                  std::ignore = api->show_workspace_editor(api->self, 0);
                }
                break;
              case SidebarMenuModel::kAppearance:
                if (api && api->show_settings) {
                  std::ignore =
                      api->show_settings(api->self, KR_SETTINGS_APPEARANCE);
                }
                break;
              case SidebarMenuModel::kEditTheme:
                owner->ShowThemeEditor(owner->active_space_);
                break;
              case SidebarMenuModel::kAppearanceMenu:
              case SidebarMenuModel::kPageMenu:
                break;
            }
          },
          owner, read_state),
      zone);
}
std::unique_ptr<ui::MenuModel> BrowserAdapter::CreateSiteDataMenu(
    tabs::TabInterface& target) {
  auto owner = weak_factory_.GetWeakPtr();
  auto tab = target.GetWeakPtr();
  const auto url = target.GetContents()->GetVisibleURL();
  const auto document =
      target.GetContents()->GetPrimaryMainFrame()->GetWeakDocumentPtr();
  auto state = base::BindRepeating(
      [](base::WeakPtr<BrowserAdapter> owner,
         base::WeakPtr<tabs::TabInterface> tab,
         const content::WeakDocumentPtr& document,
         const GURL& url) -> std::optional<SiteDataMenuModel::State> {
        if (!owner || !tab || owner->closed_ ||
            !document.AsRenderFrameHostIfValid() ||
            owner->browser_->GetActiveTabInterface() != tab.get() ||
            tab->GetContents()->GetVisibleURL() != url) {
          return std::nullopt;
        }
        SiteDataMenuModel::State state;
        state.site_available = url.SchemeIsHTTPOrHTTPS();
        state.secure = owner->security_ == KR_SECURITY_SECURE;
        if (owner->site_customization_) {
          const auto boost = owner->site_customization_->BoostForSite(url);
          state.boost_available = boost.available;
        }
        state.security_label =
            LocationBarModel::From(&*owner->browser_)->GetSecureDisplayText();
        if (state.security_label.empty()) {
          state.security_label = l10n_util::GetStringUTF16(
              state.secure ? IDS_PAGE_INFO_SECURE_SUMMARY
                           : IDS_TOOLTIP_LOCATION_ICON);
        }
        if (state.site_available) {
          auto cookies = CookieSettingsFactory::GetForProfile(
              owner->browser_->GetProfile());
          if (cookies) {
            state.protection_status = l10n_util::GetStringUTF16(
                cookies->IsThirdPartyAccessAllowed(url)
                    ? IDS_COOKIE_CONTROLS_BUBBLE_COOKIES_ALLOWED_TITLE
                    : IDS_COOKIE_CONTROLS_BUBBLE_COOKIES_BLOCKED_TITLE);
          }
        }
        return state;
      },
      owner, tab, document, url);
  std::vector<SiteDataMenuModel::Action> actions;
  const auto add = [&](int command, actions::ActionId id, int label) {
    auto* action = actions::ActionManager::Get().FindAction(
        id, BrowserActions::From(&*browser_)->root_action_item());
    if (action) {
      actions.push_back(
          {command, action->GetAsWeakPtr(), l10n_util::GetStringUTF16(label)});
    }
  };
  add(IDC_BOOKMARK_THIS_TAB, kActionBookmarkThisTab, IDS_BOOKMARK_THIS_TAB);
  add(IDC_SHARING_HUB, kActionSharingHub, IDS_SHARING_HUB_TOOLTIP);
  auto more = std::make_unique<SiteToolsOverflow>(
      base::UTF8ToUTF16(url::Origin::Create(url).Serialize()),
      base::BindRepeating(
          [](base::WeakPtr<BrowserAdapter> owner,
             SiteDataMenuModel::ReadState state,
             SiteToolsOverflow::Command command) {
            const auto current = state.Run();
            if (!current)
              return false;
            switch (command) {
              case SiteToolsOverflow::kManageExtensions:
                return chrome::IsCommandEnabled(&*owner->browser_,
                                                IDC_MANAGE_EXTENSIONS);
              case SiteToolsOverflow::kAddExtensions:
                return chrome::IsCommandEnabled(
                    &*owner->browser_,
                    IDC_EXTENSIONS_SUBMENU_VISIT_CHROME_WEB_STORE);
              case SiteToolsOverflow::kCancel:
                return true;
              default:
                return current->site_available;
            }
          },
          owner, state),
      base::BindRepeating(
          [](base::WeakPtr<BrowserAdapter> owner,
             SiteDataMenuModel::ReadState state, const GURL& url,
             SiteToolsOverflow::Command command) {
            if (!state.Run())
              return;
            switch (command) {
              case SiteToolsOverflow::kConfirmClearSiteData:
                content::ClearSiteData(
                    owner->browser_->GetProfile()->GetWeakPtr(),
                    /*storage_partition_config=*/std::nullopt,
                    url::Origin::Create(url),
                    {content::ClearSiteDataType::kCookies,
                     content::ClearSiteDataType::kStorage},
                    /*storage_buckets_to_remove=*/{},
                    /*avoid_closing_connections=*/false,
                    /*cookie_partition_key=*/std::nullopt,
                    /*storage_key=*/std::nullopt,
                    /*partitioned_state_allowed_only=*/false,
                    base::DoNothing());
                break;
              case SiteToolsOverflow::kManageExtensions:
                chrome::ExecuteCommand(&*owner->browser_,
                                       IDC_MANAGE_EXTENSIONS);
                break;
              case SiteToolsOverflow::kAddExtensions:
                chrome::ExecuteCommand(
                    &*owner->browser_,
                    IDC_EXTENSIONS_SUBMENU_VISIT_CHROME_WEB_STORE);
                break;
              case SiteToolsOverflow::kAllSiteSettings:
                if (const auto* api = owner->session_.api();
                    KR_HAS_SLOT(api, KrShellUI, show_site_permissions) &&
                    api->show_site_permissions) {
                  const auto origin = url::Origin::Create(url).Serialize();
                  api->show_site_permissions(api->self,
                                             {origin.data(), origin.size()});
                } else {
                  chrome::ShowSiteSettings(&*owner->browser_, url);
                }
                break;
              default:
                break;
            }
          },
          owner, state, url));
  return std::make_unique<SiteDataMenuModel>(
      actions,
      extensions_ ? extensions_->CreateMenu(NativeExtensions::kMenuAction, true)
                  : nullptr,
      std::move(more),
      SiteDataMenuModel::Labels{
          l10n_util::GetStringUTF16(IDS_EXTENSIONS_MENU_TITLE),
          l10n_util::GetStringUTF16(IDS_SETTINGS),
          l10n_util::GetStringUTF16(
              IDS_COOKIE_CONTROLS_BUBBLE_THIRD_PARTY_COOKIES_LABEL),
          l10n_util::GetStringUTF16(IDS_PAGE_INFO_SITE_SETTINGS_LINK),
          l10n_util::GetStringUTF16(IDS_MORE_TOOLS_MENU),
          l10n_util::GetStringUTF16(IDS_TAKE_SCREENSHOT), u"Boost"},
      state,
      base::BindRepeating(
          [](base::WeakPtr<BrowserAdapter> owner, int command) {
            if (command == SiteDataMenuModel::kBoosts) {
              const auto* api = owner ? owner->session_.api() : nullptr;
              const auto* tab =
                  owner ? owner->browser_->GetActiveTabInterface() : nullptr;
              return owner && owner->site_customization_ && tab &&
                     tab->GetContents()
                         ->GetLastCommittedURL()
                         .SchemeIsHTTPOrHTTPS() &&
                     !owner->browser_->GetProfile()->IsOffTheRecord() && api &&
                     KR_HAS_SLOT(api, KrShellUI, show_boost_editor) &&
                     api->show_boost_editor;
            }
            if (command == SiteDataMenuModel::kScreenshot ||
                command == SiteDataMenuModel::kCaptureArea ||
                command == SiteDataMenuModel::kCaptureElement ||
                command == SiteDataMenuModel::kCaptureFullPage) {
              return owner && owner->CanTakeScreenshot();
            }
            if (command == SiteDataMenuModel::kAddToEasel ||
                command == SiteDataMenuModel::kEaselArea ||
                command == SiteDataMenuModel::kEaselElement ||
                command == SiteDataMenuModel::kEaselFullPage)
              return owner && owner->CanCreateDocument() &&
                     owner->CanTakeScreenshot();
            return owner &&
                   chrome::IsCommandEnabled(&*owner->browser_, command);
          },
          owner),
      base::BindRepeating(
          [](base::WeakPtr<BrowserAdapter> owner,
             base::WeakPtr<tabs::TabInterface> tab,
             SiteDataMenuModel::ReadState state,
             SiteDataMenuModel::Command command) {
            if (!state.Run()) {
              return;
            }
            switch (command) {
              case SiteDataMenuModel::kBoosts:
                std::ignore = owner->session_.Defer(base::BindOnce(
                    [](base::WeakPtr<BrowserAdapter> owner,
                       SiteDataMenuModel::ReadState state) {
                      if (owner && state.Run() && owner->site_customization_) {
                        owner->site_customization_->OpenBoost();
                      }
                    },
                    owner, state));
                break;
              case SiteDataMenuModel::kCaptureArea:
              case SiteDataMenuModel::kCaptureElement:
              case SiteDataMenuModel::kCaptureFullPage: {
                // Ordinary screenshot path.
                const auto mode =
                    command == SiteDataMenuModel::kCaptureElement
                        ? PageCaptureMode::kElement
                    : command == SiteDataMenuModel::kCaptureFullPage
                        ? PageCaptureMode::kFullPage
                        : PageCaptureMode::kArea;
                // Native menu dismissal and focus handoff finish before the
                // capture overlay starts receiving page input.
                std::ignore = owner->session_.Defer(base::BindOnce(
                    [](base::WeakPtr<BrowserAdapter> owner,
                       base::WeakPtr<tabs::TabInterface> tab,
                       SiteDataMenuModel::ReadState state,
                       PageCaptureMode mode) {
                      if (owner && tab && state.Run())
                        owner->TakeScreenshot(tab.get(), mode);
                    },
                    owner, tab, state, mode));
                break;
              }
              case SiteDataMenuModel::kEaselArea:
              case SiteDataMenuModel::kEaselElement:
              case SiteDataMenuModel::kEaselFullPage: {
                const auto mode = command == SiteDataMenuModel::kEaselElement
                                      ? PageCaptureMode::kElement
                                  : command == SiteDataMenuModel::kEaselFullPage
                                      ? PageCaptureMode::kFullPage
                                      : PageCaptureMode::kArea;
                std::ignore = owner->session_.Defer(base::BindOnce(
                    [](base::WeakPtr<BrowserAdapter> owner,
                       base::WeakPtr<tabs::TabInterface> tab,
                       SiteDataMenuModel::ReadState state,
                       PageCaptureMode mode) {
                      if (owner && tab && state.Run() &&
                          owner->CanCreateDocument())
                        owner->TakeScreenshot(tab.get(), mode, true);
                    },
                    owner, tab, state, mode));
                break;
              }
              case SiteDataMenuModel::kSecurity:
              case SiteDataMenuModel::kSecureConnection: {
                auto result = owner->ShowPageInfo(tab.get());
                if (!result.has_value()) {
                  LOG(ERROR) << result.error();
                }
                break;
              }
              case SiteDataMenuModel::kSiteSettings:
                if (const auto* api = owner->session_.api();
                    api && tab->GetContents()
                               ->GetLastCommittedURL()
                               .SchemeIsHTTPOrHTTPS()) {
                  const auto origin =
                      url::Origin::Create(
                          tab->GetContents()->GetLastCommittedURL())
                          .Serialize();
                  api->show_site_permissions(api->self,
                                             {origin.data(), origin.size()});
                } else {
                  chrome::ShowSiteSettings(&*owner->browser_,
                                           tab->GetContents()->GetVisibleURL());
                }
                break;
              case SiteDataMenuModel::kProtection:
                ShowPageSpecificSiteDataDialog(tab->GetContents());
                break;
              default:
                break;
            }
          },
          owner, tab, state),
      site_customization_ ? site_customization_->SiteBoostsMenu() : nullptr);
}

uint32_t BrowserAdapter::ThemeScheme() const {
  if (space_draft_ && space_draft_->theme) {
    return space_draft_->theme->scheme;
  }
  // The window's color scheme follows the catalog owner's profile.
  return workspace_themes_.preview_scheme().value_or(static_cast<uint32_t>(
      ThemeServiceFactory::GetForProfile(&CatalogProfile())
          ->GetBrowserColorScheme()));
}

void BrowserAdapter::PublishWorkspaceThemes() {
  const auto* api = session_.api();
  if (!KR_HAS_SLOT(api, KrShellUI, set_workspace_theme) ||
      !api->set_workspace_theme || closed_) {
    return;
  }
  const auto scheme = ThemeScheme();
  const auto& prefs = WindowPrefs();
  for (const auto& space : workspaces_.spaces) {
    const auto theme = space_draft_ && space_draft_->theme &&
                               space_draft_->space.id == space.id
                           ? *space_draft_->theme
                           : workspace_themes_.Resolve(prefs, space.id, scheme);
    std::ignore = api->set_workspace_theme(api->self, &theme);
  }
  if (space_draft_ && !workspaces_.Contains(space_draft_->space.id)) {
    const auto space = space_draft_->space.id;
    const auto theme =
        space_draft_->theme.value_or(ReadWorkspaceTheme(prefs, space, scheme));
    std::ignore = api->set_workspace_theme(api->self, &theme);
  }
}

void BrowserAdapter::ApplyWorkspaceTheme(const KrWorkspaceTheme& theme,
                                         bool commit) {
  const auto* api = session_.api();
  if (space_draft_ && theme.space == space_draft_->space.id) {
    if (!CanEditSpaceDraft() || space_draft_->committed) {
      return;
    }
    auto& draft = *space_draft_;
    draft.theme_valid = ValidWorkspaceTheme(theme) &&
                        KR_HAS_SLOT(api, KrShellUI, set_workspace_theme) &&
                        api->set_workspace_theme &&
                        api->set_workspace_theme(api->self, &theme) == KR_OK;
    if (!draft.theme_valid) {
      return;
    }
    const auto previous_scheme = ThemeScheme();
    draft.theme = theme;
    if (previous_scheme != theme.scheme) {
      PublishTheme();
    }
    return;
  }
  if (closed_ || browser_->GetProfile()->IsOffTheRecord() ||
      !workspaces_.Contains(theme.space) || !ValidWorkspaceTheme(theme) ||
      !KR_HAS_SLOT(api, KrShellUI, set_workspace_theme) ||
      !api->set_workspace_theme) {
    return;
  }
  // The module remains the authority for editor constraints and token ranges.
  if (api->set_workspace_theme(api->self, &theme) != KR_OK) {
    PublishWorkspaceThemes();
    return;
  }
  const auto previous_scheme = ThemeScheme();
  if (!workspace_themes_.Apply(WindowPrefs(), theme, commit)) {
    PublishWorkspaceThemes();
    return;
  }
  if (commit) {
    auto* service = ThemeServiceFactory::GetForProfile(&CatalogProfile());
    const auto scheme =
        static_cast<ThemeService::BrowserColorScheme>(theme.scheme);
    if (service->GetBrowserColorScheme() != scheme) {
      service->SetBrowserColorScheme(scheme);
    }
  }
  PublishWorkspaceThemes();
  if (previous_scheme != ThemeScheme()) {
    PublishTheme();
  }
}

void BrowserAdapter::ShowThemeEditor(KrSpaceId space) {
  if (!space) {
    space = PublishedSpace();
  }
  const auto* api = session_.api();
  if (closed_ || browser_->GetProfile()->IsOffTheRecord() ||
      (!workspaces_.Contains(space) &&
       (!space_draft_ || space_draft_->space.id != space)) ||
      !KR_HAS_SLOT(api, KrShellUI, show_theme_editor) ||
      !api->show_theme_editor) {
    return;
  }
  PublishWorkspaceThemes();
  const auto result = api->show_theme_editor(api->self, space);
  if (result != KR_OK) {
    LOG(ERROR) << "KryptonUI theme editor failed for workspace " << space
               << ": " << result;
  }
}
}  // namespace krypton_ui
