// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_SYNC_SYNC_WORKER_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_SYNC_SYNC_WORKER_H_

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/files/file_path_watcher.h"
#include "base/functional/callback.h"
#include "base/functional/function_ref.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/ref_counted.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/sequence_checker.h"
#include "base/synchronization/atomic_flag.h"
#include "base/timer/timer.h"
#include "chrome/browser/ui/krypton_ui/sync/sync_types.h"
#include "crypto/process_bound_string.h"

namespace os_crypt_async {
class Encryptor;
}

namespace krypton_ui {

class SyncJournal;

// One session of the sync module, with its records on the disk and an eye on
// the user's folder. It lives on a background sequence, because all it does may
// take as long as that folder does.
class SyncWorker {
 public:
  // Set when the browser can't wait any longer. The session then stops as soon
  // as it can and goes on after the next start.
  using StopFlag = base::RefCountedData<base::AtomicFlag>;

  // Called on the worker's sequence.
  struct Events {
    Events();
    Events(const Events&);
    ~Events();
    base::RepeatingCallback<void(SyncOffer)> offered;
    base::RepeatingCallback<void(SyncReport)> reported;
    // Files in the folder changed, maybe through this session itself.
    base::RepeatingClosure folder_changed;
  };

  SyncWorker(const base::FilePath& journal,
             scoped_refptr<os_crypt_async::Encryptor> encryptor,
             scoped_refptr<StopFlag> stop,
             const Events& events);
  ~SyncWorker();
  SyncWorker(const SyncWorker&) = delete;
  SyncWorker& operator=(const SyncWorker&) = delete;

  // Finds the data in a folder that the user picked, or where it would go.
  // Nullopt if the folder can't be read.
  static std::optional<SyncFolder> Look(const base::FilePath& folder);

  // The first call is one of these. They return a KsProblem, and after any but
  // KS_NO_PROBLEM there is no session.
  uint32_t Create(const base::FilePath& folder, const SyncBrowser& browser);
  uint32_t Join(const base::FilePath& folder,
                const crypto::SecureString& recovery_key,
                const SyncBrowser& browser);
  uint32_t Open(const base::FilePath& folder, const SyncBrowser& browser);

  // Each returns false if the session is of no use any more.
  bool Run();
  bool Update(const SyncBrowser& browser);
  // Without `browser` if it had moved on when the offer came.
  bool Applied(uint64_t number, const std::optional<SyncBrowser>& browser);
  bool NewRecoveryKey();
  bool KeyIsSaved();
  bool RemoveDevice(const std::string& id);

 private:
  using Begin = base::FunctionRef<
      KsSession*(const KsApi&, const KsHost&, const KsSetup&, KsFailure*)>;

  // The module calls these during a call into it.
  static bool Save(void* context,
                   const KsRecord* puts,
                   size_t put_count,
                   const KsBytes* deletes,
                   size_t delete_count);
  static void Apply(void* context, const KsApply* apply);
  static void Report(void* context, const KsReport* report);
  static bool ShouldStop(void* context);

  uint32_t Start(const base::FilePath& folder,
                 const SyncBrowser& browser,
                 Begin begin);
  bool Check(bool is_working);
  void Watch();
  void OnFolderEvent(const base::FilePath& path, bool error);

  const base::FilePath journal_path_;
  const scoped_refptr<os_crypt_async::Encryptor> encryptor_;
  const scoped_refptr<StopFlag> stop_;
  const Events events_;

  std::unique_ptr<SyncJournal> journal_;
  base::FilePath folder_;
  raw_ptr<const KsApi> api_ = nullptr;
  raw_ptr<KsSession> session_ = nullptr;
  // Something couldn't be written, so the session has given up.
  bool has_lost_records_ = false;

  std::unique_ptr<base::FilePathWatcher> watcher_;
  bool is_watching_ = false;
  base::OneShotTimer settle_;

  SEQUENCE_CHECKER(sequence_checker_);
  base::WeakPtrFactory<SyncWorker> weak_factory_{this};
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_SYNC_SYNC_WORKER_H_
