// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/sync/sync_worker.h"

#include <string_view>
#include <utility>

#include "base/functional/bind.h"
#include "base/logging.h"
#include "build/build_config.h"
#include "chrome/browser/ui/krypton_ui/sync/sync_journal.h"
#include "chrome/browser/ui/krypton_ui/sync/sync_module.h"
#include "chrome/browser/ui/krypton_ui/sync/sync_values.h"
#include "components/os_crypt/async/common/encryptor.h"
#include "net/base/network_interfaces.h"

#if BUILDFLAG(IS_WIN)
#include <windows.h>
#endif

namespace krypton_ui {
namespace {

// A cloud drive brings its files one after another.
constexpr base::TimeDelta kSettleTime = base::Seconds(3);

#if BUILDFLAG(IS_WIN)
constexpr std::string_view kSystem = "windows";
#elif BUILDFLAG(IS_MAC)
constexpr std::string_view kSystem = "macos";
#else
constexpr std::string_view kSystem = "linux";
#endif

// The name that the user's other devices show.
std::string DeviceName() {
  std::string name = net::GetHostName();
  constexpr std::string_view kLocal = ".local";
  if (name.ends_with(kLocal)) {
    name.resize(name.size() - kLocal.size());
  }
  return name;
}

// Nobody can eject a drive while something watches it.
bool IsOnRemovableDrive(const base::FilePath& path) {
#if BUILDFLAG(IS_WIN)
  const auto& value = path.value();
  return value.size() > 2 && value[1] == L':' &&
         ::GetDriveTypeW((value.substr(0, 2) + L'\\').c_str()) ==
             DRIVE_REMOVABLE;
#else
  return false;
#endif
}

}  // namespace

SyncWorker::Events::Events() = default;
SyncWorker::Events::Events(const Events&) = default;
SyncWorker::Events::~Events() = default;

SyncWorker::SyncWorker(const base::FilePath& journal,
                       scoped_refptr<os_crypt_async::Encryptor> encryptor,
                       scoped_refptr<StopFlag> stop,
                       const Events& events)
    : journal_path_(journal),
      encryptor_(std::move(encryptor)),
      stop_(std::move(stop)),
      events_(events) {}

SyncWorker::~SyncWorker() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (session_) {
    api_->close(session_.ExtractAsDangling());
  }
}

// static
std::optional<SyncFolder> SyncWorker::Look(const base::FilePath& folder) {
  const KsApi* api = LoadSyncModule();
  if (!api) {
    return std::nullopt;
  }
  SyncFolder found;
  const std::string path = folder.AsUTF8Unsafe();
  const bool is_readable = api->look(
      BorrowSyncBytes(path), &found,
      [](void* context, KsBytes path, bool has_data) {
        *static_cast<SyncFolder*>(context) = {
            base::FilePath::FromUTF8Unsafe(CopySyncBytes(path)), has_data};
      });
  return is_readable ? std::make_optional(std::move(found)) : std::nullopt;
}

uint32_t SyncWorker::Create(const base::FilePath& folder,
                            const SyncBrowser& browser) {
  if (!SyncJournal::Erase(journal_path_)) {
    return KS_FAILED;
  }
  return Start(
      folder, browser,
      [](const KsApi& api, const KsHost& host, const KsSetup& setup,
         KsFailure* failure) { return api.create(&host, &setup, failure); });
}

uint32_t SyncWorker::Join(const base::FilePath& folder,
                          const crypto::SecureString& recovery_key,
                          const SyncBrowser& browser) {
  if (!SyncJournal::Erase(journal_path_)) {
    return KS_FAILED;
  }
  return Start(folder, browser,
               [&](const KsApi& api, const KsHost& host, const KsSetup& setup,
                   KsFailure* failure) {
                 return api.join(&host, &setup, BorrowSyncBytes(recovery_key),
                                 failure);
               });
}

uint32_t SyncWorker::Open(const base::FilePath& folder,
                          const SyncBrowser& browser) {
  return Start(
      folder, browser,
      [this](const KsApi& api, const KsHost& host, const KsSetup& setup,
             KsFailure* failure) -> KsSession* {
        const auto saved = journal_->Read();
        if (!saved) {
          failure->problem = KS_DAMAGED;
          return nullptr;
        }
        std::vector<KsRecord> records;
        records.reserve(saved->size());
        for (const SyncRecord& record : *saved) {
          records.push_back({BorrowSyncBytes(record.key),
                             BorrowSyncBytes(record.value), record.is_secret});
        }
        return api.open(&host, &setup, records.data(), records.size(), failure);
      });
}

uint32_t SyncWorker::Start(const base::FilePath& folder,
                           const SyncBrowser& browser,
                           Begin begin) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  api_ = LoadSyncModule();
  if (!api_) {
    return KS_FAILED;
  }
  journal_ = SyncJournal::Open(journal_path_, encryptor_);
  if (!journal_) {
    return KS_FAILED;
  }
  folder_ = folder;
  const std::string path = folder.AsUTF8Unsafe();
  const std::string name = DeviceName();
  const BorrowedSyncBrowser borrowed(browser);
  const KsHost host{this, &Save, &Apply, &Report, &ShouldStop};
  const KsSetup setup{BorrowSyncBytes(path), BorrowSyncBytes(name),
                      BorrowSyncBytes(kSystem), borrowed.get()};
  KsFailure failure{};
  session_ = begin(*api_, host, setup, &failure);
  if (!session_) {
    LOG(WARNING) << "Sync can't start: " << failure.problem << " "
                 << CopySyncBytes(failure.code);
    return failure.problem == KS_NO_PROBLEM ? KS_FAILED : failure.problem;
  }
  if (has_lost_records_) {
    return KS_FAILED;
  }
  Watch();
  return KS_NO_PROBLEM;
}

bool SyncWorker::Run() {
  return Check(session_ && api_->run(session_));
}

bool SyncWorker::Update(const SyncBrowser& browser) {
  const BorrowedSyncBrowser borrowed(browser);
  return Check(session_ && api_->update(session_, &borrowed.get()));
}

bool SyncWorker::Applied(uint64_t number,
                         const std::optional<SyncBrowser>& browser) {
  if (!browser) {
    return Check(session_ && api_->applied(session_, number, nullptr));
  }
  const BorrowedSyncBrowser borrowed(*browser);
  return Check(session_ && api_->applied(session_, number, &borrowed.get()));
}

bool SyncWorker::NewRecoveryKey() {
  return Check(session_ && api_->new_recovery_key(session_));
}

bool SyncWorker::KeyIsSaved() {
  return Check(session_ && api_->key_is_saved(session_));
}

bool SyncWorker::RemoveDevice(const std::string& id) {
  return Check(session_ && api_->remove_device(session_, BorrowSyncBytes(id)));
}

bool SyncWorker::Check(bool is_working) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!is_working || has_lost_records_) {
    return false;
  }
  if (!is_watching_) {
    Watch();
  }
  return true;
}

// static
bool SyncWorker::Save(void* context,
                      const KsRecord* puts,
                      size_t put_count,
                      const KsBytes* deletes,
                      size_t delete_count) {
  auto& self = *static_cast<SyncWorker*>(context);
  const bool is_saved = self.journal_->Write(
      CopySyncRecords(puts, put_count), CopySyncKeys(deletes, delete_count));
  self.has_lost_records_ |= !is_saved;
  return is_saved;
}

// static
void SyncWorker::Apply(void* context, const KsApply* apply) {
  static_cast<SyncWorker*>(context)->events_.offered.Run(CopySyncOffer(*apply));
}

// static
void SyncWorker::Report(void* context, const KsReport* report) {
  static_cast<SyncWorker*>(context)->events_.reported.Run(
      CopySyncReport(*report));
}

// static
bool SyncWorker::ShouldStop(void* context) {
  return static_cast<SyncWorker*>(context)->stop_->data.IsSet();
}

void SyncWorker::Watch() {
  if (IsOnRemovableDrive(folder_)) {
    return;
  }
  watcher_ = std::make_unique<base::FilePathWatcher>();
  is_watching_ =
      watcher_->Watch(folder_, base::FilePathWatcher::Type::kRecursive,
                      base::BindRepeating(&SyncWorker::OnFolderEvent,
                                          weak_factory_.GetWeakPtr()));
}

void SyncWorker::OnFolderEvent(const base::FilePath& path, bool error) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  // The next call into the session starts another watcher.
  is_watching_ = is_watching_ && !error;
  if (!settle_.IsRunning()) {
    settle_.Start(FROM_HERE, kSettleTime, events_.folder_changed);
  }
}

}  // namespace krypton_ui
