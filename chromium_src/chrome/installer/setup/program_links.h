// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_INSTALLER_SETUP_PROGRAM_LINKS_H_
#define CHROME_INSTALLER_SETUP_PROGRAM_LINKS_H_

#include <windows.h>

class WorkItemList;

namespace base {
class FilePath;
}

// The browser is krypton.exe. Setup gives that file two more names, as hard
// links:
//
// - chrome.exe, next to it: the browser's own name up to 0.23.0.3. It only
//   starts krypton.exe, so older shortcuts and an older updater keep working.
// - krypton-helper.exe, in the version directory: child processes run as this.
//   It must be the same file, see
//   chrome/app/krypton_program_names/helper_program.h.
//
// "Earlier" below means a release that ran as chrome.exe.
namespace installer {

inline constexpr wchar_t kEarlierChromeExe[] = L"chrome.exe";

// True while an earlier release in `target_path` is open. Its tabs start from
// chrome.exe, so they'd break if that file changed under it.
bool IsEarlierBrowserOpen(const base::FilePath& target_path);

// Adds the steps that make the two links. Run them after krypton.exe is in
// place, or after new_krypton.exe is when the browser is open.
void AddProgramLinkWorkItems(const base::FilePath& target_path,
                             const base::FilePath& version_dir,
                             const base::FilePath& temp_path,
                             WorkItemList* list);

// Adds the steps that delete what an earlier release left in `target_path`.
void AddEarlierProgramCleanupWorkItems(const base::FilePath& target_path,
                                       const base::FilePath& temp_path,
                                       WorkItemList* list);

// Points the user's shortcuts, taskbar pins included, from chrome.exe to
// `chrome_exe`.
void RetargetEarlierShortcuts(const base::FilePath& chrome_exe);

// Removes the registration that opened Krypton for "chrome.exe" in the Run box.
// Leaves it alone when it belongs to another program.
void RemoveEarlierAppPath(HKEY root, const base::FilePath& target_path);

// Windows stores the graphics card a user picks per program path. Copies the
// browser's choice to this version's krypton-helper.exe, which does the
// drawing, and drops the entries of older versions.
void CopyGraphicsPreference(const base::FilePath& target_path,
                            const base::FilePath& version_dir);

}  // namespace installer

#endif  // CHROME_INSTALLER_SETUP_PROGRAM_LINKS_H_
