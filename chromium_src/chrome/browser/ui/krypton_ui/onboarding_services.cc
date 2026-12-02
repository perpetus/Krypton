// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.
#include <algorithm>
#include <bit>
#include <cmath>
#include <iterator>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <utility>

#include "base/command_line.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/supports_user_data.h"
#include "base/task/thread_pool.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/importer/brave_external_process_importer_host.h"
#include "chrome/browser/importer/importer_list.h"
#include "chrome/browser/importer/profile_writer.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_tabrestore.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/krypton_ui/browser_adapter.h"
#include "chrome/browser/ui/krypton_ui/browser_service_model.h"
#include "chrome/browser/ui/krypton_ui/browser_services.h"
#include "chrome/browser/ui/krypton_ui/essential_prefs.h"
#include "chrome/browser/ui/krypton_ui/folder_prefs.h"
#include "chrome/browser/ui/krypton_ui/window_session.h"
#include "chrome/browser/ui/krypton_ui/workspace_prefs.h"
#include "chrome/browser/ui/krypton_ui/workspace_session.h"
#include "chrome/browser/ui/singleton_tabs.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/common/chrome_switches.h"
#include "chrome/common/webui_url_constants.h"
#include "components/helium_services/pref_names.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/base_window.h"
#include "url/gurl.h"

namespace krypton_ui {
namespace {
const char kFirstRunOwnerKey = 0;
class FirstRunOwner : public base::SupportsUserData::Data {};
KrStr Borrow(std::string_view value) {
  return {value.data(), value.size()};
}
bool SameSource(const user_data_importer::SourceProfile& a,
                const user_data_importer::SourceProfile& b) {
  return a.importer_type == b.importer_type && a.source_path == b.source_path &&
         a.profile == b.profile;
}

struct ArcEntry {
  GURL url;
  std::string name;
  std::string page_title;
  std::optional<size_t> parent;
};

struct ArcSpace {
  Workspace workspace;
  std::vector<ArcEntry> entries;
};

struct ArcSidebar {
  std::vector<ArcSpace> spaces;
  std::vector<ArcEntry> favorites;
};

std::string ArcTitle(const base::DictValue& row, std::string_view key) {
  const auto* value = row.FindString(key);
  if (!value || value->find('\0') != std::string::npos) {
    return {};
  }
  return std::string(base::TruncateUTF8ToByteSize(
      base::TrimWhitespaceASCII(*value, base::TRIM_ALL), kMaxTabTitleBytes));
}

using ArcItems =
    std::map<std::string_view, const base::DictValue*, std::less<>>;

bool IsArcProfile(const base::DictValue* profile, std::string_view basename) {
  if (!profile || profile->contains("default")) {
    return basename == "Default";
  }
  const auto* custom =
      profile->FindStringByDottedPath("custom._0.directoryBasename");
  return custom && *custom == basename;
}

std::vector<ArcEntry> ReadArcItems(const ArcItems& items,
                                   const std::string* root,
                                   bool keep_folders) {
  struct PendingItem {
    std::string_view id;
    std::optional<size_t> parent;
    unsigned depth;
  };
  if (!root) {
    return {};
  }
  std::vector<ArcEntry> entries;
  std::vector<PendingItem> pending{{*root, std::nullopt, 0}};
  std::set<std::string_view, std::less<>> visited;
  while (!pending.empty()) {
    auto current = pending.back();
    pending.pop_back();
    const auto it = items.find(current.id);
    if (it == items.end() || !visited.insert(current.id).second) {
      continue;
    }
    const auto& item = *it->second;
    const auto* data = item.FindDict("data");
    if (const auto* tab = data ? data->FindDict("tab") : nullptr) {
      const auto* address = tab->FindString("savedURL");
      const GURL url(address ? *address : std::string());
      if (url.is_valid() && (url.SchemeIsHTTPOrHTTPS() || url.SchemeIsFile())) {
        entries.push_back({url, ArcTitle(item, "title"),
                           ArcTitle(*tab, "savedTitle"), current.parent});
      }
      continue;
    }
    const auto* children = item.FindList("childrenIds");
    const bool folder =
        data && (data->contains("list") || data->contains("folder"));
    if (keep_folders && folder && current.id != *root && current.depth < 5) {
      auto name = ArcTitle(item, "title");
      const auto parent = current.parent;
      current.parent = entries.size();
      ++current.depth;
      entries.push_back(
          {{}, name.empty() ? "Folder" : std::move(name), {}, parent});
    }
    if (children) {
      for (size_t i = children->size(); i > 0; --i) {
        if (const auto* id = (*children)[i - 1].GetIfString()) {
          pending.push_back({*id, current.parent, current.depth});
        }
      }
    }
  }
  return entries;
}

Workspace ReadArcWorkspace(const base::DictValue& space) {
  Workspace result;
  result.name = ArcTitle(space, "title");
  if (const auto* info = space.FindDict("customInfo")) {
    if (result.name.empty()) {
      result.name = ArcTitle(*info, "title");
    }
    if (const auto* icon = info->FindDict("iconType")) {
      result.glyph = ArcTitle(*icon, "emoji");
      if (result.glyph.empty()) {
        if (const auto* emoji = icon->FindDict("emoji")) {
          result.glyph = ArcTitle(*emoji, "_0");
        }
      }
      if (result.glyph.empty()) {
        using Icon = std::pair<std::string_view, std::string_view>;
        static constexpr Icon kIcons[] = {{"planet", "🪐"}, {"home", "🏠"},
                                          {"work", "💼"},   {"heart", "♥️"},
                                          {"star", "⭐"},   {"book", "📖"},
                                          {"globe", "🌐"},  {"folder", "📁"}};
        const auto name = ArcTitle(*icon, "icon");
        const auto match = std::ranges::find(kIcons, name, &Icon::first);
        if (match != std::end(kIcons)) {
          result.glyph = match->second;
        }
      }
    }
    const auto* color =
        info->FindDictByDottedPath("windowTheme.primaryColorPalette.midTone");
    if (color) {
      const auto red = color->FindDouble("red");
      const auto green = color->FindDouble("green");
      const auto blue = color->FindDouble("blue");
      if (red && green && blue) {
        const auto channel = [](double value) {
          return static_cast<uint32_t>(
              std::lround(std::clamp(value, 0.0, 1.0) * 255.0));
        };
        result.color = 0xff000000u | channel(*red) << 16 |
                       channel(*green) << 8 | channel(*blue);
      }
    }
  }
  return result;
}

std::optional<ArcSidebar> ReadArcSidebar(const base::FilePath& profile_path) {
  const auto path =
      profile_path.DirName().DirName().AppendASCII("StorableSidebar.json");
  if (!base::PathExists(path)) {
    return ArcSidebar{};
  }
  // This is an on-disk export outside Krypton's profile. Read the selected
  // profile only and bound the allocation before parsing untrusted data.
  std::string input;
  if (!base::ReadFileToStringWithMaxSize(path, &input, 32 * 1024 * 1024)) {
    return std::nullopt;
  }
  const auto json = base::JSONReader::ReadDict(input, base::JSON_PARSE_RFC);
  const auto* containers =
      json ? json->FindListByDottedPath("sidebar.containers") : nullptr;
  if (!containers) {
    return std::nullopt;
  }
  const base::DictValue* global = nullptr;
  for (size_t i = 0; i + 1 < containers->size(); i += 2) {
    const auto* key = (*containers)[i].GetIfDict();
    if (key && key->contains("global")) {
      global = (*containers)[i + 1].GetIfDict();
      break;
    }
  }
  const auto* rows = global ? global->FindList("items") : nullptr;
  if (!rows) {
    return std::nullopt;
  }
  ArcItems items;
  for (const auto& row : *rows) {
    if (const auto* item = row.GetIfDict()) {
      if (const auto* id = item->FindString("id")) {
        items.try_emplace(*id, item);
      }
    }
  }

  const auto basename = profile_path.BaseName().AsUTF8Unsafe();
  ArcSidebar sidebar;
  if (const auto* spaces = global->FindList("spaces")) {
    for (const auto& row : *spaces) {
      const auto* space = row.GetIfDict();
      if (!space || !IsArcProfile(space->FindDict("profile"), basename)) {
        continue;
      }
      auto workspace = ReadArcWorkspace(*space);
      if (workspace.name.empty()) {
        workspace.name =
            "Space " + base::NumberToString(sidebar.spaces.size() + 1);
      }
      const std::string* pinned = nullptr;
      if (const auto* ids = space->FindList("containerIDs")) {
        for (size_t i = 0; i + 1 < ids->size(); i += 2) {
          const auto* name = (*ids)[i].GetIfString();
          if (name && *name == "pinned") {
            pinned = (*ids)[i + 1].GetIfString();
            break;
          }
        }
      }
      sidebar.spaces.push_back(
          {std::move(workspace), ReadArcItems(items, pinned, true)});
    }
  }
  if (const auto* apps = global->FindList("topAppsContainerIDs")) {
    for (size_t i = 0; i + 1 < apps->size(); i += 2) {
      const auto* profile = (*apps)[i].GetIfDict();
      if (profile && IsArcProfile(profile, basename)) {
        sidebar.favorites =
            ReadArcItems(items, (*apps)[i + 1].GetIfString(), false);
        break;
      }
    }
  }
  return sidebar;
}

bool ApplyArcSidebar(BrowserWindowInterface& browser, ArcSidebar sidebar) {
  auto& prefs = *browser.GetProfile()->GetPrefs();
  struct PendingTab {
    KrSpaceId space;
    KrFolderId folder;
    ArcEntry entry;
  };
  auto folders = ReadFolders(prefs);
  const auto original_count = folders.items.size();
  std::vector<PendingTab> tabs;
  for (auto& space : sidebar.spaces) {
    const auto id = SaveWorkspace(prefs, std::move(space.workspace));
    if (!id) {
      return false;
    }
    std::vector<KrFolderId> ids(space.entries.size());
    for (size_t i = 0; i < space.entries.size(); ++i) {
      auto& entry = space.entries[i];
      const auto parent = entry.parent ? ids[*entry.parent] : 0;
      if (!entry.url.is_empty()) {
        tabs.push_back({*id, parent, std::move(entry)});
        continue;
      }
      if (folders.next_id == std::numeric_limits<KrFolderId>::max()) {
        return false;
      }
      TabFolder folder;
      folder.id = ids[i] = folders.next_id++;
      folder.space = *id;
      folder.parent = parent;
      folder.name = std::move(entry.name);
      folder.order = folders.items.size();
      folders.items.push_back(std::move(folder));
    }
  }
  if (folders.items.size() != original_count && !WriteFolders(prefs, folders)) {
    return false;
  }
  for (const auto& tab : tabs) {
    std::map<std::string, std::string> session_data;
    EncodeWorkspaceSessionData({tab.space, 0, tab.folder, {}}, session_data);
    session_data.emplace(kPinnedHomeSessionKey, tab.entry.url.spec());
    if (!tab.entry.name.empty()) {
      session_data.emplace(kTabTitleSessionKey, tab.entry.name);
    }
    chrome::AddDeferredTab(
        &browser, tab.entry.url, base::UTF8ToUTF16(tab.entry.page_title),
        browser.GetTabStripModel()->IndexOfFirstNonPinnedTab(), true,
        session_data);
  }
  for (auto& entry : sidebar.favorites) {
    if (!SaveEssential(prefs, 0, entry.url.spec(), std::move(entry.name))) {
      return false;
    }
  }
  return true;
}

void BeginArcSidebarImport(Profile& profile,
                           const base::FilePath& source_path,
                           gfx::NativeWindow parent,
                           base::OnceCallback<void(bool)> completion) {
  BrowserWindowInterface* target = nullptr;
  base::WeakPtr<BrowserAdapter> adapter;
  ForEachCurrentBrowserWindowInterfaceOrderedByActivation(
      [&](BrowserWindowInterface* browser) {
        if (browser->GetProfile() != &profile || !profile.IsRegularProfile() ||
            browser->GetType() != BrowserWindowInterface::Type::TYPE_NORMAL ||
            browser->IsDeleteScheduled()) {
          return true;
        }
        auto* view = BrowserView::GetBrowserViewForBrowser(browser);
        auto* shell = view ? view->krypton_ui() : nullptr;
        if (!shell || shell->hosted() || !shell->browser_initialized()) {
          return true;
        }
        if (!target || browser->GetWindow()->GetNativeWindow() == parent) {
          target = browser;
          adapter = shell->GetWeakPtr();
        }
        return browser->GetWindow()->GetNativeWindow() != parent;
      });
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&ReadArcSidebar, source_path),
      base::BindOnce(
          [](base::WeakPtr<BrowserAdapter> adapter,
             base::WeakPtr<BrowserWindowInterface> target,
             base::OnceCallback<void(bool)> completion,
             std::optional<ArcSidebar> sidebar) {
            if (!completion.IsCancelled()) {
              std::move(completion)
                  .Run(adapter && target && sidebar &&
                       !target->IsDeleteScheduled() &&
                       ApplyArcSidebar(*target, std::move(*sidebar)));
            }
          },
          std::move(adapter), target ? target->GetWeakPtr() : nullptr,
          std::move(completion)));
}
}  // namespace

void BrowserServices::RegisterArcSidebarImporter() {
  ExternalProcessImporterHost::SetArcSidebarImporter(&BeginArcSidebarImport);
}

void BrowserServices::MaybeShowFirstRun() {
  if (profile_->IsOffTheRecord() || profile_->IsGuestSession() ||
      base::CommandLine::ForCurrentProcess()->HasSwitch(
          switches::kNoFirstRun) ||
      profile_->GetPrefs()->GetBoolean(prefs::kHeliumDidOnboarding) ||
      profile_->GetUserData(&kFirstRunOwnerKey))
    return;
  if (!ShowOnboarding(true))
    ShowSingletonTab(&*browser_, GURL(chrome::kHeliumSetupURL));
}

bool BrowserServices::ShowOnboarding(bool first_run) {
  const auto* api = session_->api();
  if (profile_->IsOffTheRecord() || profile_->IsGuestSession() || !api ||
      !KR_HAS_SLOT(api, KrShellUI, remove_search_engine) ||
      !api->show_onboarding || !api->upsert_import_source ||
      !api->remove_import_source || !api->set_import_progress ||
      !api->set_default_browser_state || !api->upsert_search_engine ||
      !api->remove_search_engine)
    return false;
  if (profile_->GetUserData(&kFirstRunOwnerKey) && !owns_first_run_)
    return false;
  if (!owns_first_run_) {
    profile_->SetUserData(&kFirstRunOwnerKey,
                          std::make_unique<FirstRunOwner>());
    owns_first_run_ = true;
  }
  const KrOnboardingRequest request{sizeof(request),
                                    first_run ? KR_ONBOARDING_FIRST_RUN : 0u,
                                    KR_ONBOARDING_STEP_IGNITION};
  if (api->show_onboarding(api->self, &request) == KR_OK)
    return true;
  ReleaseFirstRun();
  return false;
}

void BrowserServices::ReleaseFirstRun() {
  if (std::exchange(owns_first_run_, false))
    profile_->RemoveUserData(&kFirstRunOwnerKey);
}

void BrowserServices::OnboardingFinished(KrOnboardingResult result) {
  if (OnboardingOutcomeCompletesFirstRun(result.outcome) &&
      !profile_->IsOffTheRecord() && !profile_->IsGuestSession())
    profile_->GetPrefs()->SetBoolean(prefs::kHeliumDidOnboarding, true);
  ReleaseFirstRun();
}

void BrowserServices::DiscoverSources() {
  if (!onboarding_visible_ || profile_->IsOffTheRecord() ||
      profile_->IsGuestSession() || importer_list_)
    return;
  sources_ready_ = false;
  importer_list_ = std::make_unique<ImporterList>();
  importer_list_->DetectSourceProfiles(
      g_browser_process->GetApplicationLocale(), true,
      base::BindOnce(&BrowserServices::SourcesLoaded,
                     weak_factory_.GetWeakPtr()));
}

void BrowserServices::SourcesLoaded() {
  const auto* api = session_->api();
  if (!onboarding_visible_ || !importer_list_ || !api ||
      !KR_HAS_SLOT(api, KrShellUI, remove_import_source) ||
      !api->upsert_import_source || !api->remove_import_source)
    return;
  std::vector<Source> next;
  for (size_t index = 0; index < importer_list_->count(); ++index) {
    const auto& source = importer_list_->GetSourceProfileAt(index);
    if (!NativeImportItems(source.services_supported))
      continue;
    const auto previous = std::ranges::find_if(
        sources_,
        [&](const auto& value) { return SameSource(value.profile, source); });
    next.push_back(
        {previous == sources_.end() ? next_source_++ : previous->id, source});
  }
  // Keep the running import's identity even if the source browser disappears.
  if (importer_ || import_queued_) {
    const auto active =
        std::ranges::find(sources_, import_.source, &Source::id);
    if (active != sources_.end() &&
        std::ranges::find(next, active->id, &Source::id) == next.end())
      next.push_back(*active);
  }
  uint32_t order = 0;
  for (const auto& source : next) {
    auto name = base::UTF16ToUTF8(source.profile.importer_name);
    const auto profile = base::UTF16ToUTF8(source.profile.profile);
    if (!profile.empty())
      name += " · " + profile;
    const KrImportSource value{
        sizeof(value),
        source.id,
        NativeImportItems(source.profile.services_supported),
        order++,
        Borrow(name),
        0};
    api->upsert_import_source(api->self, &value);
  }
  for (const auto& source : sources_) {
    if (std::ranges::find(next, source.id, &Source::id) == next.end())
      api->remove_import_source(api->self, source.id);
  }
  sources_ = std::move(next);
  sources_ready_ = true;
  PublishImport();
}

KrResult BrowserServices::StartImport(KrImportSourceId id, uint32_t items) {
  if (!onboarding_visible_ || !sources_ready_ || importer_ || import_queued_ ||
      !items)
    return KR_ERR_UNSUPPORTED;
  const auto source = std::ranges::find(sources_, id, &Source::id);
  if (source == sources_.end() ||
      (items & ~NativeImportItems(source->profile.services_supported)))
    return KR_ERR_INVALID_ARGUMENT;
  import_queued_ = true;
  import_requested_ = items;
  import_completed_ = 0;
  import_ = {sizeof(import_), id, KR_IMPORT_RUNNING, 0};
  if (!session_->Defer(base::BindOnce(&BrowserServices::RunImport,
                                      weak_factory_.GetWeakPtr(), id, items))) {
    import_queued_ = false;
    return KR_ERR_UNSUPPORTED;
  }
  PublishImport();
  return KR_OK;
}

void BrowserServices::RunImport(KrImportSourceId id, uint32_t items) {
  import_queued_ = false;
  const auto source = std::ranges::find(sources_, id, &Source::id);
  if (!onboarding_visible_ || source == sources_.end()) {
    import_.state = KR_IMPORT_FAILED;
    PublishImport();
    return;
  }
  // Copy before StartImportSettings: lock cancellation can finish
  // synchronously.
  const auto profile = source->profile;
  importer_ = new BraveExternalProcessImporterHost();
  importer_->set_observer(this);
  importer_->set_parent_window(browser_->GetWindow()->GetNativeWindow());
  if (auto* contents = browser_->GetTabStripModel()->GetActiveWebContents())
    importer_->set_parent_view(contents->GetNativeView());
  importer_->StartImportSettings(profile, &*profile_, BrowserImportItems(items),
                                 new ProfileWriter(&*profile_));
}

void BrowserServices::PublishImport() {
  const auto* api = session_->api();
  if (onboarding_visible_ && api &&
      KR_HAS_SLOT(api, KrShellUI, set_import_progress) &&
      api->set_import_progress)
    api->set_import_progress(api->self, &import_);
}

void BrowserServices::ImportStarted() {
  import_.state = KR_IMPORT_RUNNING;
  PublishImport();
}

void BrowserServices::ImportItemStarted(user_data_importer::ImportItem item) {}

void BrowserServices::ImportItemEnded(user_data_importer::ImportItem item) {
  import_completed_ |= NativeImportItems(item) & import_requested_;
  import_.fraction = static_cast<float>(std::popcount(import_completed_)) /
                     static_cast<float>(std::popcount(import_requested_));
  PublishImport();
}

void BrowserServices::ImportEnded() {
  importer_->set_observer(nullptr);
  importer_ = nullptr;
  import_.state = import_completed_ == import_requested_ ? KR_IMPORT_SUCCEEDED
                                                         : KR_IMPORT_FAILED;
  if (import_.state == KR_IMPORT_SUCCEEDED)
    import_.fraction = 1;
  PublishImport();
}

}  // namespace krypton_ui
