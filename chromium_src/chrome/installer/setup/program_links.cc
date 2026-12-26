// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/installer/setup/program_links.h"

#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/logging.h"
#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "base/win/registry.h"
#include "chrome/common/chrome_constants.h"
#include "chrome/installer/util/conditional_work_item.h"
#include "chrome/installer/util/delete_tree_work_item.h"
#include "chrome/installer/util/file_conductor.h"
#include "chrome/installer/util/registry_util.h"
#include "chrome/installer/util/shell_util.h"
#include "chrome/installer/util/util_constants.h"
#include "chrome/installer/util/work_item.h"
#include "chrome/installer/util/work_item_list.h"

namespace installer {
namespace {

constexpr wchar_t kGraphicsPreferencesKey[] =
    L"Software\\Microsoft\\DirectX\\UserGpuPreferences";

bool IsSameFile(const base::FilePath& first, const base::FilePath& second) {
  return base::PathExists(first) && base::PathExists(second) &&
         ProgramCompare(first).EvaluatePath(second);
}

class ProgramLinkWorkItem : public WorkItem {
 public:
  ProgramLinkWorkItem(const base::FilePath& target_path,
                      const base::FilePath& link,
                      bool allow_copy,
                      const base::FilePath& temp_path)
      : program_(target_path.Append(kChromeExe)),
        waiting_program_(target_path.Append(kChromeNewExe)),
        link_(link),
        allow_copy_(allow_copy),
        file_conductor_(temp_path) {}

 private:
  // WorkItem:
  bool DoImpl() override {
    const bool waiting = base::PathExists(waiting_program_);
    const base::FilePath& source = waiting ? waiting_program_ : program_;
    // While an update waits for the browser to close, a name that belongs to
    // the open browser stays. Setup makes the link again when it swaps the
    // programs.
    if (IsSameFile(source, link_) || (waiting && IsSameFile(program_, link_))) {
      return true;
    }
    if (!file_conductor_.DeleteEntry(link_)) {
      return false;
    }
    if (!::CreateHardLinkW(link_.value().c_str(), source.value().c_str(),
                           nullptr)) {
      PLOG(WARNING) << "Could not link " << link_.value();
      if (!allow_copy_) {
        file_conductor_.Undo();
        return false;
      }
      if (!base::CopyFile(source, link_)) {
        base::DeleteFile(link_);
        file_conductor_.Undo();
        return false;
      }
    }
    created_ = true;
    return true;
  }

  void RollbackImpl() override {
    if (created_) {
      base::DeleteFile(link_);
    }
    file_conductor_.Undo();
  }

  const base::FilePath program_;
  const base::FilePath waiting_program_;
  const base::FilePath link_;
  const bool allow_copy_;
  FileConductor file_conductor_;
  bool created_ = false;
};

std::wstring EarlierAppPathKey() {
  return base::StrCat(
      {ShellUtil::kAppPathsRegistryKey, L"\\", kEarlierChromeExe});
}

bool OwnsEarlierAppPath(HKEY root, const base::FilePath& target_path) {
  base::win::RegKey key;
  std::wstring program;
  return key.Open(root, EarlierAppPathKey().c_str(), KEY_QUERY_VALUE) ==
             ERROR_SUCCESS &&
         key.ReadValue(nullptr, &program) == ERROR_SUCCESS &&
         base::FilePath::CompareEqualIgnoreCase(
             program, target_path.Append(kEarlierChromeExe).value());
}

}  // namespace

bool IsEarlierBrowserOpen(const base::FilePath& target_path) {
  return !base::PathExists(target_path.Append(kChromeExe)) &&
         ConditionFileInUse(target_path.Append(kEarlierChromeExe)).ShouldRun();
}

void AddProgramLinkWorkItems(const base::FilePath& target_path,
                             const base::FilePath& version_dir,
                             const base::FilePath& temp_path,
                             WorkItemList* list) {
  // A copy only starts krypton.exe too, so it's good enough where the disk has
  // no hard links.
  list->AddWorkItem(new ProgramLinkWorkItem(
      target_path, target_path.Append(kEarlierChromeExe),
      /*allow_copy=*/true, temp_path));

  // Child processes can't start from a copy. Without the link they use the
  // browser's own name.
  auto* helper = new ProgramLinkWorkItem(
      target_path, version_dir.Append(chrome::kHelperProcessExecutableName),
      /*allow_copy=*/false, temp_path);
  helper->set_best_effort(true);
  list->AddWorkItem(helper);
}

void AddEarlierProgramCleanupWorkItems(const base::FilePath& target_path,
                                       const base::FilePath& temp_path,
                                       WorkItemList* list) {
  for (const wchar_t* name : {L"new_chrome.exe", L"old_chrome.exe",
                              L"chrome.VisualElementsManifest.xml"}) {
    list->AddDeleteTreeWorkItem(target_path.Append(name), temp_path)
        ->set_best_effort(true);
  }
}

void RetargetEarlierShortcuts(const base::FilePath& chrome_exe) {
  const base::FilePath target_path = chrome_exe.DirName();
  for (int location = ShellUtil::SHORTCUT_LOCATION_FIRST;
       location <= ShellUtil::SHORTCUT_LOCATION_LAST; ++location) {
    LOG_IF(WARNING, !ShellUtil::RetargetShortcutsWithArgs(
                        static_cast<ShellUtil::ShortcutLocation>(location),
                        ShellUtil::CURRENT_USER,
                        target_path.Append(kEarlierChromeExe), chrome_exe))
        << "Some shortcuts still open " << kEarlierChromeExe << " in location "
        << location;
  }
}

void RemoveEarlierAppPath(HKEY root, const base::FilePath& target_path) {
  if (OwnsEarlierAppPath(root, target_path)) {
    DeleteRegistryKey(root, EarlierAppPathKey(), WorkItem::kWow64Default);
  }
}

void CopyGraphicsPreference(const base::FilePath& target_path,
                            const base::FilePath& version_dir) {
  base::win::RegKey key;
  if (key.Open(HKEY_CURRENT_USER, kGraphicsPreferencesKey,
               KEY_QUERY_VALUE | KEY_SET_VALUE) != ERROR_SUCCESS) {
    return;
  }

  const std::wstring prefix = target_path.AsEndingWithSeparator().value();
  const std::wstring suffix =
      base::StrCat({L"\\", chrome::kHelperProcessExecutableName});
  std::vector<std::wstring> helpers;
  for (base::win::RegistryValueIterator iter(HKEY_CURRENT_USER,
                                             kGraphicsPreferencesKey);
       iter.Valid(); ++iter) {
    const std::wstring name = iter.Name();
    if (base::StartsWith(name, prefix, base::CompareCase::INSENSITIVE_ASCII) &&
        base::EndsWith(name, suffix, base::CompareCase::INSENSITIVE_ASCII)) {
      helpers.push_back(name);
    }
  }
  for (const std::wstring& name : helpers) {
    key.DeleteValue(name.c_str());
  }

  const std::wstring program = target_path.Append(kChromeExe).value();
  std::wstring preference;
  if (key.ReadValue(program.c_str(), &preference) != ERROR_SUCCESS) {
    const std::wstring earlier = target_path.Append(kEarlierChromeExe).value();
    if (key.ReadValue(earlier.c_str(), &preference) != ERROR_SUCCESS) {
      return;
    }
    key.WriteValue(program.c_str(), preference.c_str());
  }
  key.WriteValue(
      version_dir.Append(chrome::kHelperProcessExecutableName).value().c_str(),
      preference.c_str());
}

}  // namespace installer
