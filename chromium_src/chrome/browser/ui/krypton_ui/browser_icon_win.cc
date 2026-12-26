// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/browser_icon.h"

#include <windows.h>

#include <shlobj.h>

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/command_line.h"
#include "base/containers/flat_map.h"
#include "base/files/file_enumerator.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/no_destructor.h"
#include "base/path_service.h"
#include "base/task/single_thread_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/win/scoped_co_mem.h"
#include "base/win/shortcut.h"
#include "chrome/browser/after_startup_task_utils.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/profiles/profile_shortcut_manager_win.h"
#include "chrome/browser/shell_integration_win.h"
#include "chrome/browser/win/app_icon.h"
#include "chrome/common/chrome_switches.h"
#include "chrome/installer/util/install_util.h"
#include "components/prefs/pref_service.h"

namespace krypton_ui {
namespace {

using base::win::ShortcutProperties;
using AppIds = base::flat_map<std::wstring, base::FilePath>;

struct ShortcutRequest {
  base::FilePath executable;
  std::wstring install_app_id;
  std::wstring shortcut_name;
  AppIds app_ids;
  int icon_index = 0;
  bool created_user_link = false;
};

struct ShortcutResult {
  bool changed_link = false;
  bool update_failed = false;
  bool found_owned_link = false;
  bool created_user_link = false;
};

base::FilePath KnownFolder(const KNOWNFOLDERID& id) {
  base::win::ScopedCoMem<wchar_t> path;
  if (FAILED(SHGetKnownFolderPath(id, KF_FLAG_DEFAULT, nullptr, &path))) {
    return {};
  }
  return base::FilePath(path.get());
}

bool SamePath(const base::FilePath& left, const base::FilePath& right) {
  return base::FilePath::CompareEqualIgnoreCase(
      left.NormalizePathSeparators().value(),
      right.NormalizePathSeparators().value());
}

std::optional<ShortcutProperties> ReadOwnedShortcut(
    const base::FilePath& link,
    const ShortcutRequest& request) {
  ShortcutProperties properties;
  constexpr uint32_t kFields = ShortcutProperties::PROPERTIES_TARGET |
                               ShortcutProperties::PROPERTIES_APP_ID |
                               ShortcutProperties::PROPERTIES_ICON |
                               ShortcutProperties::PROPERTIES_ARGUMENTS;
  if (!link.MatchesExtension(L".lnk") ||
      !base::win::ResolveShortcutProperties(link, kFields, &properties) ||
      !request.app_ids.contains(properties.app_id) ||
      !SamePath(properties.target, request.executable) ||
      base::CommandLine::FromString(L"app.exe " + properties.arguments)
          .HasSwitch(switches::kIncognito)) {
    return std::nullopt;
  }
  return properties;
}

// Keep walking Programs subfolders inside the known folder. Junctions and
// other reparse points may lead outside it.
template <typename Visitor>
void VisitLinks(const base::FilePath& folder, bool recursive, Visitor visitor) {
  if (folder.empty()) {
    return;
  }
  std::vector<base::FilePath> pending{folder};
  while (!pending.empty()) {
    auto directory = std::move(pending.back());
    pending.pop_back();
    base::FileEnumerator entries(
        directory, false,
        base::FileEnumerator::FILES | base::FileEnumerator::DIRECTORIES);
    for (auto path = entries.Next(); !path.empty(); path = entries.Next()) {
      const auto& info = entries.GetInfo();
      if (info.find_data().dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
        continue;
      }
      if (info.IsDirectory()) {
        if (recursive) {
          pending.push_back(path);
        }
      } else if (path.MatchesExtension(L".lnk")) {
        visitor(path);
      }
    }
  }
}

void UpdateLink(const base::FilePath& link,
                const ShortcutProperties& properties,
                const ShortcutRequest& request,
                ShortcutResult& result) {
  const auto& profile_icon = request.app_ids.at(properties.app_id);
  // Profile shortcuts already point to the profile's badged icon. Its base
  // is regenerated separately by the profile shortcut manager.
  if (!profile_icon.empty() && SamePath(properties.icon, profile_icon)) {
    return;
  }
  if ((properties.icon.empty() && request.icon_index == 0) ||
      (SamePath(properties.icon, request.executable) &&
       properties.icon_index == request.icon_index)) {
    return;
  }
  ShortcutProperties update;
  update.set_icon(request.executable, request.icon_index);
  if (!base::win::CreateOrUpdateShortcutLink(
          link, update, base::win::ShortcutOperation::kUpdateExisting)) {
    result.update_failed = true;
    LOG(WARNING) << "Could not update a Krypton shortcut icon: " << link;
    return;
  }
  SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW, link.value().c_str(), nullptr);
  result.changed_link = true;
}

bool CreateUserLink(const base::FilePath& source,
                    const base::FilePath& destination,
                    const ShortcutRequest& request) {
  base::ScopedTempDir temporary;
  if (!temporary.CreateUniqueTempDirUnderPath(destination.DirName())) {
    return false;
  }
  const auto candidate = temporary.GetPath().Append(destination.BaseName());
  if (!base::CopyFile(source, candidate) ||
      !ReadOwnedShortcut(candidate, request)) {
    return false;
  }
  ShortcutProperties update;
  update.set_icon(request.executable, request.icon_index);
  // Publish the complete link without replacing a file that appeared during
  // discovery. The source remains untouched.
  return base::win::CreateOrUpdateShortcutLink(
             candidate, update,
             base::win::ShortcutOperation::kUpdateExisting) &&
         MoveFileExW(candidate.value().c_str(), destination.value().c_str(),
                     MOVEFILE_WRITE_THROUGH);
}

ShortcutResult ReconcileShortcuts(ShortcutRequest request) {
  ShortcutResult result;
  const auto programs = KnownFolder(FOLDERID_Programs);
  bool has_user_link = false;
  VisitLinks(programs, true, [&](const base::FilePath& link) {
    if (auto properties = ReadOwnedShortcut(link, request)) {
      result.found_owned_link = true;
      has_user_link |= properties->app_id == request.install_app_id;
      UpdateLink(link, *properties, request, result);
    }
  });

  if (!has_user_link) {
    base::FilePath system_link;
    VisitLinks(
        KnownFolder(FOLDERID_CommonPrograms), true,
        [&](const base::FilePath& link) {
          if (system_link.empty()) {
            auto properties = ReadOwnedShortcut(link, request);
            if (properties && properties->app_id == request.install_app_id) {
              system_link = link;
            }
          }
        });
    if (!system_link.empty()) {
      result.found_owned_link = true;
      if (request.icon_index != 0 && !request.created_user_link &&
          !programs.empty()) {
        const auto destination = programs.Append(request.shortcut_name);
        result.created_user_link =
            !base::PathExists(destination) &&
            CreateUserLink(system_link, destination, request);
        if (result.created_user_link) {
          SHChangeNotify(SHCNE_CREATE, SHCNF_PATHW, destination.value().c_str(),
                         nullptr);
          result.changed_link = true;
        } else {
          LOG(WARNING) << "Could not create the per-user Krypton shortcut";
        }
      }
    }
  }

  auto update = [&](const base::FilePath& link) {
    if (auto properties = ReadOwnedShortcut(link, request)) {
      result.found_owned_link = true;
      UpdateLink(link, *properties, request, result);
    }
  };
  VisitLinks(KnownFolder(FOLDERID_Desktop), false, update);
  const auto roaming = KnownFolder(FOLDERID_RoamingAppData);
  if (!roaming.empty()) {
    VisitLinks(roaming.Append(L"Microsoft")
                   .Append(L"Internet Explorer")
                   .Append(L"Quick Launch")
                   .Append(L"User Pinned")
                   .Append(L"TaskBar"),
               false, update);
  }
  if (result.changed_link) {
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
  }
  return result;
}

class BrowserIconSettings {
 public:
  void Start() {
    if (started_ || !GetLocalState()) {
      return;
    }
    started_ = true;
    AfterStartupTaskUtils::PostTask(
        FROM_HERE, base::SingleThreadTaskRunner::GetCurrentDefault(),
        base::BindOnce(&BrowserIconSettings::Reconcile,
                       base::Unretained(this)));
  }

  void Select(uint32_t selection) {
    auto* prefs = GetLocalState();
    if (!prefs || selection == SelectedBrowserIcon()) {
      return;
    }
    const auto update = SetKryptonAppIcon(selection);
    prefs->SetInteger(kKryptonBrowserIconPref, SelectedBrowserIcon());
    if (SelectedBrowserIcon() != 0 &&
        !prefs->GetBoolean(kKryptonBrowserIconShortcutsDirtyPref)) {
      // Record the need to restore defaults before changing shortcuts.
      prefs->SetBoolean(kKryptonBrowserIconShortcutsDirtyPref, true);
      saving_shortcut_state_ = true;
      prefs->CommitPendingWrite(base::BindOnce(
          &BrowserIconSettings::OnShortcutStateSaved, base::Unretained(this)));
    }
    LOG(INFO) << "Browser icon selection: index=" << GetKryptonAppIconIndex()
              << " windows=" << update.windows
              << " icon_pairs_loaded=" << update.icon_pairs_loaded;
    RefreshProfileIcons();
    changes.Notify();
    Reconcile();
  }

  base::RepeatingClosureList changes;

 private:
  static PrefService* GetLocalState() {
    return g_browser_process && !g_browser_process->IsShuttingDown()
               ? g_browser_process->local_state()
               : nullptr;
  }

  static void RefreshProfileIcons() {
    auto* manager = g_browser_process->profile_manager();
    auto* shortcuts = manager ? manager->profile_shortcut_manager() : nullptr;
    if (!shortcuts) {
      return;
    }
    for (auto* entry :
         manager->GetProfileAttributesStorage().GetAllProfilesAttributes()) {
      shortcuts->CreateOrUpdateProfileIcon(entry->GetPath());
    }
  }

  void OnShortcutStateSaved() {
    saving_shortcut_state_ = false;
    Reconcile();
  }

  void Reconcile() {
    auto* prefs = GetLocalState();
    if (!prefs || pending_ || saving_shortcut_state_) {
      return;
    }
    if (first_reconcile_) {
      first_reconcile_ = false;
      RefreshProfileIcons();
    }
    const uint32_t selection = SelectedBrowserIcon();
    const bool created_user_link =
        prefs->GetBoolean(kKryptonBrowserIconUserLinkPref);
    if (!CanCustomizeKryptonShortcuts() ||
        (selection == 0 && !created_user_link &&
         !prefs->GetBoolean(kKryptonBrowserIconShortcutsDirtyPref))) {
      return;
    }
    if (!runner_) {
      runner_ = base::ThreadPool::CreateCOMSTATaskRunner(
          {base::MayBlock(), base::TaskPriority::USER_VISIBLE});
    }
    ShortcutRequest request;
    if (!base::PathService::Get(base::FILE_EXE, &request.executable)) {
      return;
    }
    request.install_app_id =
        shell_integration::win::GetAppUserModelIdForBrowser(base::FilePath());
    request.shortcut_name = InstallUtil::GetShortcutName() + L".lnk";
    request.app_ids.emplace(request.install_app_id, base::FilePath());
    if (auto* manager = g_browser_process->profile_manager()) {
      for (auto* entry :
           manager->GetProfileAttributesStorage().GetAllProfilesAttributes()) {
        const auto& path = entry->GetPath();
        request.app_ids.insert_or_assign(
            shell_integration::win::GetAppUserModelIdForBrowser(path),
            profiles::internal::GetProfileIconPath(path));
      }
    }
    request.icon_index = GetKryptonAppIconIndex();
    request.created_user_link = created_user_link;
    pending_ = runner_->PostTaskAndReplyWithResult(
        FROM_HERE, base::BindOnce(&ReconcileShortcuts, std::move(request)),
        base::BindOnce(&BrowserIconSettings::OnReconciled,
                       base::Unretained(this), selection));
  }

  void OnReconciled(uint32_t selection, ShortcutResult result) {
    pending_ = false;
    auto* prefs = GetLocalState();
    if (!prefs) {
      return;
    }
    if (result.created_user_link) {
      prefs->SetBoolean(kKryptonBrowserIconUserLinkPref, true);
    }
    if (selection != SelectedBrowserIcon()) {
      Reconcile();
      return;
    }
    if (selection == 0 && !result.update_failed) {
      prefs->SetBoolean(kKryptonBrowserIconShortcutsDirtyPref, false);
    }
    if (!result.found_owned_link && !logged_missing_shortcuts_) {
      LOG(INFO) << "No owned shortcuts found for this Krypton executable";
      logged_missing_shortcuts_ = true;
    }
  }

  bool started_ = false;
  bool pending_ = false;
  bool saving_shortcut_state_ = false;
  bool first_reconcile_ = true;
  bool logged_missing_shortcuts_ = false;
  scoped_refptr<base::SingleThreadTaskRunner> runner_;
};

BrowserIconSettings& Settings() {
  static base::NoDestructor<BrowserIconSettings> settings;
  return *settings;
}

}  // namespace

base::CallbackListSubscription ObserveBrowserIcon(
    base::RepeatingClosure on_change) {
  auto& settings = Settings();
  settings.Start();
  return settings.changes.Add(std::move(on_change));
}

uint32_t SelectedBrowserIcon() {
  return GetKryptonAppIconSelection();
}

void SetBrowserIcon(uint32_t selection) {
  Settings().Select(selection);
}

}  // namespace krypton_ui
