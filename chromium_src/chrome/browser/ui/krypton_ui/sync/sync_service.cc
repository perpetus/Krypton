// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/sync/sync_service.h"

#include <algorithm>
#include <array>
#include <tuple>
#include <utility>

#include "base/functional/bind.h"
#include "base/i18n/case_conversion.h"
#include "base/logging.h"
#include "base/memory/ptr_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/bind_post_task.h"
#include "base/task/thread_pool.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/krypton_ui/sync/sync_journal.h"
#include "chrome/browser/ui/krypton_ui/sync/sync_mirror.h"
#include "chrome/browser/ui/krypton_ui/sync/sync_module.h"
#include "chrome/browser/ui/krypton_ui/sync/sync_prefs.h"
#include "chrome/browser/ui/krypton_ui/sync_buildflags.h"
#include "components/helium_services/pref_names.h"
#include "components/os_crypt/async/browser/os_crypt_async.h"
#include "components/os_crypt/async/common/encryptor.h"
#include "components/prefs/pref_service.h"

namespace krypton_ui {
namespace {

static_assert(uint32_t{KR_SYNC_NO_PROBLEM} == uint32_t{KS_NO_PROBLEM});
static_assert(uint32_t{KR_SYNC_FOLDER_MISSING} == uint32_t{KS_FOLDER_MISSING});
static_assert(uint32_t{KR_SYNC_FOLDER_DENIED} == uint32_t{KS_FOLDER_DENIED});
static_assert(uint32_t{KR_SYNC_KEY_MISTYPED} == uint32_t{KS_KEY_MISTYPED});
static_assert(uint32_t{KR_SYNC_KEY_WRONG} == uint32_t{KS_KEY_WRONG});
static_assert(uint32_t{KR_SYNC_REMOVED} == uint32_t{KS_REMOVED});
static_assert(uint32_t{KR_SYNC_DAMAGED} == uint32_t{KS_DAMAGED});
static_assert(uint32_t{KR_SYNC_TOO_NEW} == uint32_t{KS_TOO_NEW});
static_assert(uint32_t{KR_SYNC_FAILED} == uint32_t{KS_FAILED});
static_assert(uint32_t{KR_SYNC_FILES_MISSING} == uint32_t{KS_FILES_MISSING});

constexpr char kUserDataKey[] = "krypton_ui.sync";

constexpr base::FilePath::CharType kJournalName[] =
    FILE_PATH_LITERAL("Krypton Sync");

constexpr uint32_t kAllItems =
    KR_SYNC_SETTINGS | KR_SYNC_SPACES | KR_SYNC_ESSENTIALS;

// Leaves the browser's own start alone.
constexpr base::TimeDelta kStartDelay = base::Seconds(15);
// The user often changes several things in a row.
constexpr base::TimeDelta kPushDelay = base::Seconds(2);
// A session's own writes change the folder too, so this keeps two devices from
// answering each other all the time.
constexpr base::TimeDelta kFolderPause = base::Seconds(10);
constexpr base::TimeDelta kActivationPause = base::Minutes(10);
// While something is missing. After the last one, sync waits for a change in
// the folder or for the user to come back.
constexpr auto kRetries = std::to_array<base::TimeDelta>(
    {base::Seconds(30), base::Minutes(2), base::Minutes(10)});

std::vector<KsKind> KindsOf(uint32_t items) {
  std::vector<KsKind> kinds;
  if (items & KR_SYNC_SETTINGS) {
    kinds.push_back(KS_SETTINGS);
  }
  if (items & KR_SYNC_SPACES) {
    kinds.push_back(KS_SPACES);
  }
  if (items & KR_SYNC_ESSENTIALS) {
    kinds.push_back(KS_ESSENTIALS);
  }
  return kinds;
}

base::FilePath JournalPath(const Profile& profile) {
  return profile.GetPath().Append(kJournalName);
}

// This device first, then by name.
void SortDevices(std::vector<SyncDevice>& devices) {
  std::ranges::sort(devices, {}, [](const SyncDevice& device) {
    return std::make_tuple(!device.is_me,
                           base::i18n::FoldCase(base::UTF8ToUTF16(device.name)),
                           device.id);
  });
}

SyncService* ExistingService(Profile& profile) {
  return static_cast<SyncService*>(profile.GetUserData(kUserDataKey));
}

}  // namespace

SyncService::State::State() = default;
SyncService::State::State(const State&) = default;
SyncService::State& SyncService::State::operator=(const State&) = default;
SyncService::State::~State() = default;

// static
SyncService* SyncService::ForProfile(Profile& profile) {
  if (!BUILDFLAG(KRYPTON_HAS_SYNC) || !profile.IsRegularProfile() ||
      profile.IsOffTheRecord()) {
    return nullptr;
  }
  if (auto* service = ExistingService(profile)) {
    return service;
  }
  auto created = base::WrapUnique(new SyncService(profile));
  auto* service = created.get();
  profile.SetUserData(kUserDataKey, std::move(created));
  return service;
}

// static
void SyncService::Resume(Profile& profile) {
  const PrefService& prefs = *profile.GetPrefs();
  if (prefs.GetBoolean(kSyncEnabledPref) || prefs.GetBoolean(kSyncErasePref)) {
    ForProfile(profile);
  }
}

// static
void SyncService::WindowActivated(Profile& profile) {
  auto* service = ExistingService(profile);
  if (service && service->has_session_ && service->work_ == 0 &&
      base::TimeTicks::Now() - service->last_run_ > kActivationPause) {
    service->retries_ = 0;
    service->Run();
  }
}

SyncService::SyncService(Profile& profile)
    : profile_(profile),
      runner_(base::ThreadPool::CreateSequencedTaskRunner(
          {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
           base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN})) {
  PrefService& prefs = *profile.GetPrefs();
  state_.items =
      static_cast<uint32_t>(prefs.GetInteger(kSyncItemsPref)) & kAllItems;
  observation_.Observe(&profile);
  services_switch_.Init(&prefs);
  // Safe because the registrar is a member.
  services_switch_.Add(
      prefs::kHeliumServicesEnabled,
      base::BindRepeating(&SyncService::SwitchChanged, base::Unretained(this)));
  runner_->PostTaskAndReplyWithResult(
      FROM_HERE, base::BindOnce(&HasSyncModule),
      base::BindOnce(&SyncService::ModuleFound, weak_factory_.GetWeakPtr()));
  if (!prefs.GetBoolean(kSyncEnabledPref)) {
    if (prefs.GetBoolean(kSyncErasePref)) {
      EraseJournal();
    }
    return;
  }
  state_.status = KR_SYNC_ON;
  state_.folder = prefs.GetFilePath(kSyncFolderPref);
  state_.synced_at = prefs.GetTime(kSyncedAtPref);
  start_timer_.Start(FROM_HERE, kStartDelay, this, &SyncService::Open);
}

SyncService::~SyncService() = default;

void SyncService::OnProfileWillBeDestroyed(Profile* profile) {
  start_timer_.Stop();
  CloseSession();
  services_switch_.RemoveAll();
  observation_.Reset();
  weak_factory_.InvalidateWeakPtrs();
}

SyncService::State SyncService::state() const {
  State state = state_;
  const auto set = [&state](uint32_t flag, bool is_set) {
    state.flags |= is_set ? flag : 0;
  };
  set(KR_SYNC_AVAILABLE, has_module_);
  set(KR_SYNC_SERVICES_OFF, !IsAllowed());
  set(KR_SYNC_BUSY, work_ > 0);
  set(KR_SYNC_FOLDER_HAS_DATA, folder_has_data_);
  set(KR_SYNC_NO_RECOVERY_KEY, needs_key_ && state_.recovery_key.empty());
  return state;
}

base::CallbackListSubscription SyncService::Observe(
    base::RepeatingClosure changed) {
  return changed_.Add(std::move(changed));
}

void SyncService::StartNow() {
  if (start_timer_.IsRunning()) {
    Open();
  }
}

bool SyncService::IsAllowed() const {
  return profile_->GetPrefs()->GetBoolean(prefs::kHeliumServicesEnabled);
}

bool SyncService::CanSetUp() const {
  return has_module_ && IsAllowed() && state_.status == KR_SYNC_OFF &&
         !state_.folder.empty();
}

void SyncService::SwitchChanged() {
  if (!IsAllowed()) {
    start_timer_.Stop();
    CloseSession();
    if (state_.status == KR_SYNC_SETTING_UP) {
      state_.status = profile_->GetPrefs()->GetBoolean(kSyncEnabledPref)
                          ? KR_SYNC_ON
                          : KR_SYNC_OFF;
    }
  } else if (state_.status != KR_SYNC_OFF) {
    Open();
  }
  Notify();
}

void SyncService::ModuleFound(bool has_module) {
  has_module_ = has_module;
  Notify();
}

void SyncService::SetFolder(const base::FilePath& folder) {
  if (state_.status == KR_SYNC_OFF) {
    LookAt(folder, KR_SYNC_NO_PROBLEM);
  }
}

void SyncService::LookAt(const base::FilePath& folder, uint32_t problem) {
  runner_->PostTaskAndReplyWithResult(
      FROM_HERE, base::BindOnce(&SyncWorker::Look, folder),
      base::BindOnce(&SyncService::FolderFound, weak_factory_.GetWeakPtr(),
                     problem));
}

void SyncService::FolderFound(uint32_t problem,
                              std::optional<SyncFolder> folder) {
  if (state_.status != KR_SYNC_OFF) {
    return;
  }
  state_.problem = folder ? problem : uint32_t{KR_SYNC_FOLDER_DENIED};
  state_.folder = folder ? folder->path : base::FilePath();
  folder_has_data_ = folder && folder->has_data;
  Notify();
}

void SyncService::Create(uint32_t items) {
  SetUp(Start::kCreate, items, {});
}

void SyncService::Join(uint32_t items, crypto::SecureString recovery_key) {
  SetUp(Start::kJoin, items, std::move(recovery_key));
}

void SyncService::SetUp(Start start,
                        uint32_t items,
                        crypto::SecureString recovery_key) {
  if (!CanSetUp() || (items & kAllItems) == 0) {
    return;
  }
  SetItems(items);
  // Until it has worked, nobody needs what it writes.
  profile_->GetPrefs()->SetBoolean(kSyncErasePref, true);
  state_.status = KR_SYNC_SETTING_UP;
  StartSession(start, std::move(recovery_key));
  Notify();
}

void SyncService::Open() {
  start_timer_.Stop();
  if (IsAllowed()) {
    state_.status = KR_SYNC_ON;
    StartSession(Start::kOpen, {});
    Notify();
  }
}

void SyncService::StartSession(Start start, crypto::SecureString recovery_key) {
  CloseSession();
  has_session_ = true;
  state_.problem = KR_SYNC_NO_PROBLEM;
  ++work_;
  g_browser_process->os_crypt_async()->GetInstance(
      base::BindOnce(&SyncService::StartWorker, session_factory_.GetWeakPtr(),
                     start, std::move(recovery_key)));
}

void SyncService::StartWorker(
    Start start,
    const crypto::SecureString& recovery_key,
    scoped_refptr<os_crypt_async::Encryptor> encryptor) {
  const auto session = session_factory_.GetWeakPtr();
  // Safe because the mirror is a member.
  mirror_ = std::make_unique<SyncMirror>(
      *profile_, KindsOf(state_.items),
      base::BindRepeating(&SyncService::DataChanged, base::Unretained(this)));
  stop_ = base::MakeRefCounted<SyncWorker::StopFlag>();
  SyncWorker::Events events;
  events.offered = base::BindPostTaskToCurrentDefault(
      base::BindRepeating(&SyncService::Offered, session));
  events.reported = base::BindPostTaskToCurrentDefault(
      base::BindRepeating(&SyncService::Reported, session));
  events.folder_changed = base::BindPostTaskToCurrentDefault(
      base::BindRepeating(&SyncService::FolderChanged, session));
  worker_ = base::SequenceBound<SyncWorker>(
      runner_, JournalPath(*profile_), std::move(encryptor), stop_, events);

  auto started = base::BindOnce(&SyncService::Started, session, start);
  switch (start) {
    case Start::kCreate:
      worker_.AsyncCall(&SyncWorker::Create)
          .WithArgs(state_.folder, mirror_->Read())
          .Then(std::move(started));
      return;
    case Start::kJoin:
      worker_.AsyncCall(&SyncWorker::Join)
          .WithArgs(state_.folder, recovery_key, mirror_->Read())
          .Then(std::move(started));
      return;
    case Start::kOpen:
      worker_.AsyncCall(&SyncWorker::Open)
          .WithArgs(state_.folder, mirror_->Read())
          .Then(std::move(started));
      return;
  }
}

void SyncService::Started(Start start, uint32_t problem) {
  if (problem != KS_NO_PROBLEM) {
    if (start == Start::kOpen) {
      Fail(problem);
      return;
    }
    CloseSession();
    EraseJournal();
    state_.status = KR_SYNC_OFF;
    // Another device may have started there meanwhile.
    LookAt(state_.folder, problem);
    Notify();
    return;
  }
  if (start != Start::kOpen) {
    PrefService& prefs = *profile_->GetPrefs();
    prefs.SetBoolean(kSyncEnabledPref, true);
    prefs.SetFilePath(kSyncFolderPref, state_.folder);
    prefs.ClearPref(kSyncErasePref);
    // Without this, a crash would forget a device that the others know already.
    prefs.CommitPendingWrite();
  } else {
    // Opening only goes on with what this device saved. What the others wrote
    // while it was closed comes from the folder.
    Run();
  }
  Worked(true);
}

void SyncService::CloseSession() {
  session_factory_.InvalidateWeakPtrs();
  if (stop_) {
    stop_->data.Set();
    stop_.reset();
  }
  worker_.Reset();
  mirror_.reset();
  push_timer_.Stop();
  run_timer_.Stop();
  has_session_ = false;
  work_ = 0;
  needs_key_ = false;
  is_current_ = false;
  retries_ = 0;
  state_.recovery_key.clear();
  state_.devices.clear();
}

void SyncService::Fail(uint32_t problem) {
  CloseSession();
  state_.status = KR_SYNC_STOPPED;
  state_.problem = problem;
  Notify();
}

void SyncService::EraseJournal() {
  // Runs after the end of the last session.
  runner_->PostTaskAndReplyWithResult(
      FROM_HERE, base::BindOnce(&SyncJournal::Erase, JournalPath(*profile_)),
      base::BindOnce(&SyncService::JournalErased, weak_factory_.GetWeakPtr()));
}

void SyncService::JournalErased(bool is_erased) {
  if (is_erased) {
    profile_->GetPrefs()->ClearPref(kSyncErasePref);
  }
}

template <typename Method, typename... Args>
void SyncService::Work(Method method, Args&&... args) {
  ++work_;
  auto worked =
      base::BindOnce(&SyncService::Worked, session_factory_.GetWeakPtr());
  if constexpr (sizeof...(Args) == 0) {
    worker_.AsyncCall(method).Then(std::move(worked));
  } else {
    worker_.AsyncCall(method)
        .WithArgs(std::forward<Args>(args)...)
        .Then(std::move(worked));
  }
}

void SyncService::Worked(bool is_working) {
  if (!is_working) {
    Fail(KR_SYNC_FAILED);
    return;
  }
  --work_;
  last_run_ = base::TimeTicks::Now();
  if (work_ == 0 && !is_current_ && retries_ < kRetries.size()) {
    RunIn(kRetries[retries_++]);
  }
  Notify();
}

void SyncService::Offered(SyncOffer offer) {
  auto browser = mirror_->TakeOver(offer);
  Work(&SyncWorker::Applied, offer.number, std::move(browser));
}

void SyncService::Reported(SyncReport report) {
  if (report.problem != logged_problem_ && report.problem != KS_NO_PROBLEM) {
    LOG(WARNING) << "Sync: " << report.problem << " " << report.code;
  }
  logged_problem_ = report.problem;
  if (report.phase == KS_STOPPED) {
    Fail(report.problem);
    return;
  }
  state_.status = report.phase == KS_ON ? KR_SYNC_ON : KR_SYNC_SETTING_UP;
  state_.problem = report.problem;
  state_.recovery_key = report.recovery_key;
  state_.devices = std::move(report.devices);
  SortDevices(state_.devices);
  needs_key_ = report.needs_key;
  is_current_ = report.is_current;
  if (is_current_) {
    retries_ = 0;
    run_timer_.Stop();
    state_.synced_at = base::Time::Now();
    profile_->GetPrefs()->SetTime(kSyncedAtPref, state_.synced_at);
  }
  Notify();
}

void SyncService::FolderChanged() {
  // Whatever a call under way doesn't see any more changes the folder again.
  RunIn(std::max(base::TimeDelta(),
                 last_run_ + kFolderPause - base::TimeTicks::Now()));
}

void SyncService::DataChanged() {
  push_timer_.Start(FROM_HERE, kPushDelay, this, &SyncService::Push);
}

void SyncService::Push() {
  Work(&SyncWorker::Update, mirror_->Read());
  Notify();
}

void SyncService::Run() {
  run_timer_.Stop();
  Work(&SyncWorker::Run);
  Notify();
}

void SyncService::RunIn(base::TimeDelta delay) {
  if (!run_timer_.IsRunning() ||
      run_timer_.desired_run_time() > base::TimeTicks::Now() + delay) {
    run_timer_.Start(FROM_HERE, delay, this, &SyncService::Run);
  }
}

void SyncService::SyncNow() {
  if (state_.status == KR_SYNC_OFF || !IsAllowed()) {
    return;
  }
  if (!has_session_) {
    Open();
  } else if (work_ == 0) {
    retries_ = 0;
    Run();
  }
}

void SyncService::TurnOff() {
  start_timer_.Stop();
  CloseSession();
  PrefService& prefs = *profile_->GetPrefs();
  prefs.SetBoolean(kSyncErasePref, true);
  prefs.ClearPref(kSyncEnabledPref);
  prefs.ClearPref(kSyncFolderPref);
  prefs.ClearPref(kSyncedAtPref);
  prefs.CommitPendingWrite();
  EraseJournal();
  state_ = State();
  state_.items =
      static_cast<uint32_t>(prefs.GetInteger(kSyncItemsPref)) & kAllItems;
  folder_has_data_ = false;
  Notify();
}

void SyncService::SetItems(uint32_t items) {
  items &= kAllItems;
  if (items == state_.items) {
    return;
  }
  state_.items = items;
  profile_->GetPrefs()->SetInteger(kSyncItemsPref, static_cast<int>(items));
  if (mirror_) {
    mirror_->SetKinds(KindsOf(items));
  }
  Notify();
}

void SyncService::RemoveDevice(const std::string& id) {
  if (worker_) {
    Work(&SyncWorker::RemoveDevice, id);
    Notify();
  }
}

void SyncService::MakeRecoveryKey() {
  if (worker_) {
    Work(&SyncWorker::NewRecoveryKey);
    Notify();
  }
}

void SyncService::KeyIsSaved() {
  if (worker_) {
    Work(&SyncWorker::KeyIsSaved);
    Notify();
  }
}

void SyncService::Notify() {
  changed_.Notify();
}

}  // namespace krypton_ui
