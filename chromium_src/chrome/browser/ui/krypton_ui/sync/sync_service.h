// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_SYNC_SYNC_SERVICE_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_SYNC_SYNC_SERVICE_H_

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/callback_list.h"
#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ref.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/supports_user_data.h"
#include "base/task/sequenced_task_runner.h"
#include "base/threading/sequence_bound.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "chrome/browser/profiles/profile_observer.h"
#include "chrome/browser/ui/krypton_ui/sync/sync_types.h"
#include "chrome/browser/ui/krypton_ui/sync/sync_worker.h"
#include "components/prefs/pref_change_registrar.h"
#include "crypto/process_bound_string.h"
#include "krypton_ui/abi/sync.h"

class Profile;
namespace os_crypt_async {
class Encryptor;
}

namespace krypton_ui {

class SyncMirror;

// One profile's sync: whether it is set up, and when it does something. All
// work happens on a background sequence. A profile that doesn't sync has no
// service, and one that does has no timer running while there is nothing to do.
class SyncService final : public base::SupportsUserData::Data,
                          public ProfileObserver {
 public:
  struct State {
    State();
    State(const State&);
    State& operator=(const State&);
    ~State();
    uint32_t status = KR_SYNC_OFF;
    uint32_t flags = 0;
    uint32_t problem = KR_SYNC_NO_PROBLEM;
    uint32_t items = 0;
    base::FilePath folder;
    base::Time synced_at;
    // Never log or store it.
    crypto::SecureString recovery_key;
    std::vector<SyncDevice> devices;
  };

  // Null for a profile that can't sync, such as a private one.
  static SyncService* ForProfile(Profile& profile);
  // A window of the profile opened. Goes on with sync if the user set it up, or
  // with erasing what is left of it.
  static void Resume(Profile& profile);
  // The user came back to a window of the profile.
  static void WindowActivated(Profile& profile);

  ~SyncService() override;
  SyncService(const SyncService&) = delete;
  SyncService& operator=(const SyncService&) = delete;

  [[nodiscard]] State state() const;
  // `changed` runs whenever the state did.
  [[nodiscard]] base::CallbackListSubscription Observe(
      base::RepeatingClosure changed);

  // Doesn't wait any longer after the browser's start.
  void StartNow();
  // Each of these does nothing where it makes no sense.
  void SetFolder(const base::FilePath& folder);
  void Create(uint32_t items);
  void Join(uint32_t items, crypto::SecureString recovery_key);
  void SyncNow();
  void TurnOff();
  void SetItems(uint32_t items);
  void RemoveDevice(const std::string& id);
  void MakeRecoveryKey();
  void KeyIsSaved();

 private:
  // How a session of the module begins.
  enum class Start { kCreate, kJoin, kOpen };

  explicit SyncService(Profile& profile);

  void OnProfileWillBeDestroyed(Profile* profile) override;

  [[nodiscard]] bool IsAllowed() const;
  [[nodiscard]] bool CanSetUp() const;
  void SwitchChanged();
  void ModuleFound(bool has_module);
  void LookAt(const base::FilePath& folder, uint32_t problem);
  void FolderFound(uint32_t problem, std::optional<SyncFolder> folder);

  void SetUp(Start start, uint32_t items, crypto::SecureString recovery_key);
  // Goes on with the session that the user set up before.
  void Open();
  void StartSession(Start start, crypto::SecureString recovery_key);
  void StartWorker(Start start,
                   const crypto::SecureString& recovery_key,
                   scoped_refptr<os_crypt_async::Encryptor> encryptor);
  void Started(Start start, uint32_t problem);
  void CloseSession();
  void Fail(uint32_t problem);
  // The browser doesn't wait for this when it closes, because the end of the
  // last session can take long. Then the next start does it.
  void EraseJournal();
  void JournalErased(bool is_erased);

  // Runs `task` on the worker. `args` are what it takes.
  template <typename Method, typename... Args>
  void Work(Method method, Args&&... args);
  void Worked(bool is_working);
  void Offered(SyncOffer offer);
  void Reported(SyncReport report);
  void FolderChanged();
  void DataChanged();
  void Push();
  void Run();
  void RunIn(base::TimeDelta delay);

  void Notify();

  const raw_ref<Profile> profile_;
  const scoped_refptr<base::SequencedTaskRunner> runner_;
  State state_;
  bool has_module_ = false;
  bool folder_has_data_ = false;

  // The rest belongs to one session, from its start until CloseSession().
  bool has_session_ = false;
  std::unique_ptr<SyncMirror> mirror_;
  scoped_refptr<SyncWorker::StopFlag> stop_;
  base::SequenceBound<SyncWorker> worker_;
  int work_ = 0;
  bool needs_key_ = false;
  bool is_current_ = false;
  size_t retries_ = 0;
  uint32_t logged_problem_ = KR_SYNC_NO_PROBLEM;
  base::TimeTicks last_run_;
  base::OneShotTimer push_timer_;
  base::OneShotTimer run_timer_;

  base::OneShotTimer start_timer_;
  PrefChangeRegistrar services_switch_;
  base::ScopedObservation<Profile, ProfileObserver> observation_{this};
  base::RepeatingClosureList changed_;
  // Whatever an earlier session still says comes to nothing.
  base::WeakPtrFactory<SyncService> session_factory_{this};
  base::WeakPtrFactory<SyncService> weak_factory_{this};
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_SYNC_SYNC_SERVICE_H_
