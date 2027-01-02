// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_SYNC_SYNC_PAGE_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_SYNC_SYNC_PAGE_H_

#include <cstdint>
#include <string_view>

#include "base/callback_list.h"
#include "base/files/file_path.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ref.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "crypto/process_bound_string.h"
#include "krypton_ui/abi/core/types.h"
#include "krypton_ui/abi/sync.h"
#include "ui/shell_dialogs/select_file_dialog.h"

class BrowserWindowInterface;

namespace krypton_ui {

class SyncService;
class WindowSession;
enum class SyncKeyFile;

// What one window shows of its profile's sync, and what the user does there. It
// exists only while that is on the screen.
class SyncPage final : public ui::SelectFileDialog::Listener {
 public:
  SyncPage(BrowserWindowInterface& browser, WindowSession& session);
  ~SyncPage() override;
  SyncPage(const SyncPage&) = delete;
  SyncPage& operator=(const SyncPage&) = delete;

  // Copies the action and does it later, outside the interface's call.
  KrResult Act(const KrSyncAction& action);

 private:
  enum class Dialog { kNone, kFolder, kKeyFile };

  void FileSelected(const ui::SelectedFileInfo& file, int index) override;
  void FileSelectionCanceled() override;

  void Do(uint32_t command, uint32_t items, crypto::SecureString text);
  void ShowDialog(Dialog kind);
  void CopyKey();
  void SaveKey(const base::FilePath& path);
  void KeySaved(SyncKeyFile result);
  void OpenFolder();
  void Publish();
  void Tell(std::string_view text);

  const raw_ref<BrowserWindowInterface> browser_;
  const raw_ref<WindowSession> session_;
  // Lives as long as the profile. Null if that can't sync.
  const raw_ptr<SyncService> service_;
  base::CallbackListSubscription changes_;
  scoped_refptr<ui::SelectFileDialog> dialog_;
  Dialog dialog_kind_ = Dialog::kNone;
  base::WeakPtrFactory<SyncPage> weak_factory_{this};
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_SYNC_SYNC_PAGE_H_
