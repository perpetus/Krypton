// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/sync/sync_page.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/environment.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/thread_pool.h"
#include "chrome/browser/platform_util.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/krypton_ui/include/krypton_ui/abi.h"
#include "chrome/browser/ui/krypton_ui/sync/sync_key_file.h"
#include "chrome/browser/ui/krypton_ui/sync/sync_service.h"
#include "chrome/browser/ui/krypton_ui/window_session.h"
#include "chrome/browser/ui/select_file_policy/chrome_select_file_policy.h"
#include "components/tabs/public/tab_interface.h"
#include "ui/base/base_window.h"
#include "ui/base/clipboard/scoped_clipboard_writer.h"
#include "ui/shell_dialogs/selected_file_info.h"

namespace krypton_ui {
namespace {

// Longer than any recovery key or device id.
constexpr size_t kMaxTextBytes = 1024;

KrStr Borrow(std::string_view text) {
  return {text.data(), text.size()};
}

// Where the user's cloud drive is, if the system says so.
base::FilePath CloudFolder() {
  const auto path = base::Environment::Create()->GetVar("OneDrive");
  return path ? base::FilePath::FromUTF8Unsafe(*path) : base::FilePath();
}

}  // namespace

SyncPage::SyncPage(BrowserWindowInterface& browser, WindowSession& session)
    : browser_(browser),
      session_(session),
      service_(SyncService::ForProfile(*browser.GetProfile())) {
  if (service_) {
    // Safe because the subscription is a member.
    changes_ = service_->Observe(
        base::BindRepeating(&SyncPage::Publish, base::Unretained(this)));
    service_->StartNow();
  }
  Publish();
}

SyncPage::~SyncPage() {
  if (dialog_) {
    dialog_->ListenerDestroyed();
  }
}

KrResult SyncPage::Act(const KrSyncAction& action) {
  if (!service_) {
    return KR_ERR_UNSUPPORTED;
  }
  if (action.command > KR_SYNC_OPEN_FOLDER ||
      action.text.size > kMaxTextBytes ||
      (action.text.size > 0 && !action.text.data)) {
    return KR_ERR_INVALID_ARGUMENT;
  }
  // It can be a recovery key.
  crypto::SecureString text;
  if (action.text.size > 0) {
    text.assign(action.text.data, action.text.size);
  }
  return session_->Defer(
             base::BindOnce(&SyncPage::Do, weak_factory_.GetWeakPtr(),
                            action.command, action.items, std::move(text)))
             ? KR_OK
             : KR_ERR_UNSUPPORTED;
}

void SyncPage::Do(uint32_t command, uint32_t items, crypto::SecureString text) {
  switch (command) {
    case KR_SYNC_CHOOSE_FOLDER:
      ShowDialog(Dialog::kFolder);
      return;
    case KR_SYNC_CREATE:
      service_->Create(items);
      return;
    case KR_SYNC_JOIN:
      service_->Join(items, std::move(text));
      return;
    case KR_SYNC_NOW:
      service_->SyncNow();
      return;
    case KR_SYNC_TURN_OFF:
      service_->TurnOff();
      return;
    case KR_SYNC_SET_ITEMS:
      service_->SetItems(items);
      return;
    case KR_SYNC_REMOVE_DEVICE:
      service_->RemoveDevice(std::string(text));
      return;
    case KR_SYNC_NEW_RECOVERY_KEY:
      service_->MakeRecoveryKey();
      return;
    case KR_SYNC_COPY_RECOVERY_KEY:
      CopyKey();
      return;
    case KR_SYNC_SAVE_RECOVERY_KEY:
      ShowDialog(Dialog::kKeyFile);
      return;
    case KR_SYNC_HIDE_RECOVERY_KEY:
      service_->KeyIsSaved();
      return;
    case KR_SYNC_OPEN_FOLDER:
      OpenFolder();
      return;
  }
}

void SyncPage::ShowDialog(Dialog kind) {
  auto* tab = browser_->GetActiveTabInterface();
  if (dialog_ || !tab) {
    return;
  }
  dialog_ = ui::SelectFileDialog::Create(
      this, std::make_unique<ChromeSelectFilePolicy>(tab->GetContents()));
  dialog_kind_ = kind;
  const auto window = browser_->GetWindow()->GetNativeWindow();
  if (kind == Dialog::kFolder) {
    const base::FilePath chosen = service_->state().folder;
    ui::SelectFileDialog::FileTypeInfo info;
    info.allowed_paths = ui::SelectFileDialog::FileTypeInfo::NATIVE_PATH;
    dialog_->SelectFile(ui::SelectFileDialog::SELECT_FOLDER,
                        u"Choose a folder to sync through",
                        chosen.empty() ? CloudFolder() : chosen, &info, 0,
                        base::FilePath::StringType(), window, nullptr);
    return;
  }
  ui::SelectFileDialog::FileTypeInfo info;
  info.extensions = {{FILE_PATH_LITERAL("txt")}};
  info.allowed_paths = ui::SelectFileDialog::FileTypeInfo::NATIVE_PATH;
  dialog_->SelectFile(
      ui::SelectFileDialog::SELECT_SAVEAS_FILE, u"Save the recovery key",
      base::FilePath(FILE_PATH_LITERAL("Krypton recovery key.txt")), &info, 1,
      FILE_PATH_LITERAL("txt"), window, nullptr);
}

void SyncPage::FileSelected(const ui::SelectedFileInfo& file, int index) {
  dialog_.reset();
  const Dialog kind = std::exchange(dialog_kind_, Dialog::kNone);
  const base::FilePath path = file.path();
  if (!path.IsAbsolute() || path.ReferencesParent()) {
    return;
  }
  if (kind == Dialog::kFolder) {
    service_->SetFolder(path);
  } else {
    SaveKey(path);
  }
}

void SyncPage::FileSelectionCanceled() {
  dialog_.reset();
  dialog_kind_ = Dialog::kNone;
}

void SyncPage::CopyKey() {
  const crypto::SecureString key = service_->state().recovery_key;
  if (key.empty()) {
    return;
  }
  ui::ScopedClipboardWriter writer(ui::ClipboardBuffer::kCopyPaste);
  writer.WriteText(base::UTF8ToUTF16(key));
  // Keeps it out of the clipboard's history and off other devices.
  writer.MarkAsConfidential();
}

void SyncPage::SaveKey(const base::FilePath& path) {
  const auto state = service_->state();
  if (state.recovery_key.empty()) {
    return;
  }
  crypto::SecureString text("Krypton recovery key\n\n");
  text.append(state.recovery_key);
  text.append(
      "\n\nWith this key and the synced folder, anyone can read your synced "
      "data. Keep it somewhere safe, and not in that folder.\n");
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE,
      {base::MayBlock(), base::TaskPriority::USER_BLOCKING,
       base::TaskShutdownBehavior::BLOCK_SHUTDOWN},
      base::BindOnce(&SaveSyncKey, path, state.folder, std::move(text)),
      base::BindOnce(&SyncPage::KeySaved, weak_factory_.GetWeakPtr()));
}

void SyncPage::KeySaved(SyncKeyFile result) {
  switch (result) {
    case SyncKeyFile::kSaved:
      Tell("The recovery key was saved.");
      return;
    case SyncKeyFile::kFailed:
      Tell("The recovery key couldn't be saved there. Try another folder.");
      return;
    case SyncKeyFile::kBesideData:
      Tell(
          "Save the recovery key somewhere else. That place is in the folder "
          "or cloud drive that you sync through.");
      return;
  }
}

void SyncPage::OpenFolder() {
  const base::FilePath folder = service_->state().folder;
  if (!folder.empty()) {
    platform_util::OpenItem(browser_->GetProfile(), folder,
                            platform_util::OPEN_FOLDER, base::DoNothing());
  }
}

void SyncPage::Publish() {
  const auto* api = session_->api();
  if (!api || !KR_HAS_SLOT(api, KrShellUI, set_sync_state) ||
      !api->set_sync_state) {
    return;
  }
  const SyncService::State state =
      service_ ? service_->state() : SyncService::State();
  const std::string folder = state.folder.AsUTF8Unsafe();
  std::vector<KrSyncDevice> devices;
  devices.reserve(state.devices.size());
  for (const SyncDevice& device : state.devices) {
    devices.push_back({sizeof(KrSyncDevice), Borrow(device.id),
                       Borrow(device.name),
                       device.is_me ? uint32_t{KR_SYNC_THIS_DEVICE} : 0, 0});
  }
  const KrSyncState value{
      .struct_size = sizeof(value),
      .status = state.status,
      .flags = state.flags,
      .problem = state.problem,
      .items = state.items,
      .folder = Borrow(folder),
      .synced_at_ms = state.synced_at.is_null()
                          ? 0
                          : state.synced_at.InMillisecondsSinceUnixEpoch(),
      .recovery_key = Borrow(state.recovery_key),
      .devices = devices.data(),
      .device_count = devices.size(),
      .device_size = sizeof(KrSyncDevice),
  };
  std::ignore = api->set_sync_state(api->self, &value);
}

void SyncPage::Tell(std::string_view text) {
  const auto* api = session_->api();
  if (api && KR_HAS_SLOT(api, KrShellUI, show_notification) &&
      api->show_notification) {
    api->show_notification(api->self, Borrow(text));
  }
}

}  // namespace krypton_ui
