// Copyright 2026 Krypton Authors
// Use of this source code is governed by the license in the LICENSE file.
#include "chrome/browser/win/krypton_update_checker.h"

#include <algorithm>
#include <utility>

#include "base/base64.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/power_monitor/power_monitor.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/values.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/win/krypton_update_paths.h"
#include "chrome/browser/win/krypton_update_prefs.h"
#include "chrome/browser/win/krypton_update_status.h"
#include "chrome/browser/win/krypton_update_verdict.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "content/public/browser/network_service_instance.h"

namespace krypton {
namespace {

using ConnectionCost = net::NetworkChangeNotifier::ConnectionCost;
using ConnectionType = net::NetworkChangeNotifier::ConnectionType;

// The automatic checks stay out of the way of the browser's start.
constexpr base::TimeDelta kStartupPause = base::Seconds(15);
constexpr base::TimeDelta kBusyPause = base::Seconds(5);
constexpr int kHandoffAttempts = 3;

constexpr char kAcceptedHead[] = "head";
constexpr char kAcceptedEtag[] = "etag";

constexpr base::TaskTraits kDiskTraits = {
    base::MayBlock(), base::TaskPriority::BEST_EFFORT,
    base::TaskShutdownBehavior::CONTINUE_ON_SHUTDOWN};

// An updater from an earlier browser session may already hold this update.
HandoffResult HandOffUnlessReady(const std::string& envelope,
                                 const base::Version& version,
                                 bool automatic) {
  if (IsUpdaterRunning()) {
    const std::optional<UpdaterStatus> status = ReadUpdaterStatus();
    if (status && status->stage == UpdaterStatus::Stage::kReady &&
        status->version.IsValid() && status->version == version) {
      return HandoffResult::kAccepted;
    }
  }
  return HandOffUpdate(envelope, automatic);
}

}  // namespace

// static
UpdateChecker& UpdateChecker::Get() {
  static base::NoDestructor<UpdateChecker> checker;
  return *checker;
}

UpdateChecker::UpdateChecker()
    : schedule_(g_browser_process->local_state()->GetDict(kUpdateCheckPref)) {}

UpdateChecker::~UpdateChecker() = default;

void UpdateChecker::StartAutomaticChecks() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_);
  base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE,
      base::BindOnce(&UpdateChecker::OnBrowserSettled, weak_.GetWeakPtr()),
      kStartupPause);
}

void UpdateChecker::CheckNow(ResultCallback done) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_);
  waiting_.push_back(std::move(done));
  if (waiting_.size() > 1 || stage_ == Stage::kHandingOff) {
    return;
  }
  timer_.Stop();
  discovery_.Cancel();
  stage_ = Stage::kAsking;
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&CanUpdateItself),
      base::BindOnce(&UpdateChecker::CheckForUser, weak_.GetWeakPtr()));
}

void UpdateChecker::CheckForUser(bool installed) {
  if (waiting_.empty()) {
    return;
  }
  if (!installed) {
    Finish(Result::kNotInstalled);
  } else if (content::GetNetworkConnectionTracker()->IsOffline()) {
    Finish(Result::kOffline);
  } else {
    Ask();
  }
}

void UpdateChecker::OnSuspend() {
  suspended_ = true;
  timer_.Stop();
  if (stage_ == Stage::kAsking && waiting_.empty()) {
    // Not a failure: the check is still due when the computer wakes up.
    discovery_.Cancel();
    stage_ = Stage::kIdle;
  }
}

void UpdateChecker::OnResume() {
  suspended_ = false;
  OnSettingChanged();
}

void UpdateChecker::OnConnectionChanged(ConnectionType type) {
  const bool offline = type == ConnectionType::CONNECTION_NONE;
  if (offline == offline_) {
    return;
  }
  offline_ = offline;
  if (offline && stage_ == Stage::kAsking) {
    discovery_.Cancel();
    Finish(Result::kOffline);
  }
  OnSettingChanged();
}

void UpdateChecker::OnConnectionCostChanged(ConnectionCost cost) {
  if (cost == net::NetworkChangeNotifier::CONNECTION_COST_METERED || !later_ ||
      stage_ != Stage::kIdle || !MayCheckByItself()) {
    return;
  }
  HandOff(*std::exchange(later_, std::nullopt));
}

void UpdateChecker::OnBrowserSettled() {
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, kDiskTraits, base::BindOnce(&CanUpdateItself),
      base::BindOnce(&UpdateChecker::BeginAutomaticChecks, weak_.GetWeakPtr()));
}

void UpdateChecker::BeginAutomaticChecks(bool installed) {
  if (!installed || g_browser_process->IsShuttingDown()) {
    return;
  }
  setting_ = std::make_unique<AutomaticUpdateSwitch>(base::BindRepeating(
      &UpdateChecker::OnSettingChanged, weak_.GetWeakPtr()));
  suspended_ = base::PowerMonitor::GetInstance()
                   ->AddPowerSuspendObserverAndReturnSuspendedState(this);
  net::NetworkChangeNotifier::AddConnectionCostObserver(this);
  auto* const connection = content::GetNetworkConnectionTracker();
  connection->AddLeakyNetworkConnectionObserver(this);
  offline_ = connection->IsOffline();

  due_ = schedule_.AfterStartup(base::Time::Now());
  if (stage_ == Stage::kIdle && MayCheckByItself()) {
    ResumeEarlierUpdate();
  }
  Arm();
}

void UpdateChecker::ResumeEarlierUpdate() {
  std::string envelope = ReadAccepted().envelope;
  if (envelope.empty()) {
    return;
  }
  stage_ = Stage::kHandingOff;
  auto judge = base::BindOnce(&JudgeUpdateHead, envelope, envelope);
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, kDiskTraits, std::move(judge),
      base::BindOnce(
          [](base::WeakPtr<UpdateChecker> self, std::string envelope,
             UpdateVerdict verdict) {
            if (!self) {
              return;
            }
            if (verdict.kind == UpdateVerdict::Kind::kNewer) {
              self->HandOff({.envelope = std::move(envelope),
                             .version = std::move(verdict.version)});
              return;
            }
            self->stage_ = Stage::kIdle;
            if (self->waiting_.empty()) {
              self->Arm();
            } else {
              // The user asked meanwhile, and no server was asked yet.
              self->CheckForUser(/*installed=*/true);
            }
          },
          weak_.GetWeakPtr(), std::move(envelope)));
}

void UpdateChecker::OnSettingChanged() {
  if (!due_.is_null() && MayCheckByItself()) {
    if (stage_ == Stage::kIdle && !timer_.IsRunning()) {
      due_ = schedule_.AfterPause(due_, base::Time::Now());
      Arm();
    }
    return;
  }
  timer_.Stop();
  if (stage_ == Stage::kAsking && waiting_.empty()) {
    discovery_.Cancel();
    stage_ = Stage::kIdle;
  }
}

bool UpdateChecker::MayCheckByItself() const {
  return setting_ && setting_->IsOn() && !suspended_ && !offline_ &&
         !g_browser_process->IsShuttingDown();
}

void UpdateChecker::Arm() {
  timer_.Stop();
  if (due_.is_null() || stage_ != Stage::kIdle || !MayCheckByItself()) {
    return;
  }
  timer_.Start(FROM_HERE, std::max(due_ - base::Time::Now(), base::TimeDelta()),
               this, &UpdateChecker::OnDue);
}

void UpdateChecker::OnDue() {
  const base::Time now = base::Time::Now();
  if (due_ - now > base::Seconds(1)) {
    // The clock was set back while the timer ran.
    due_ = schedule_.AfterPause(due_, now);
    Arm();
    return;
  }
  if (MayCheckByItself()) {
    Ask();
  }
}

void UpdateChecker::Ask() {
  stage_ = Stage::kAsking;
  Accepted accepted = ReadAccepted();
  discovery_.Start(
      /*asked_by_user=*/!waiting_.empty(), std::move(accepted.envelope),
      std::move(accepted.etag),
      base::BindOnce(&UpdateChecker::OnFound, weak_.GetWeakPtr()));
}

void UpdateChecker::OnFound(UpdateDiscovery::Found found) {
  if (!found.envelope.empty()) {
    SaveAccepted({.envelope = found.envelope, .etag = std::move(found.etag)});
  }
  switch (found.outcome) {
    case UpdateDiscovery::Outcome::kCurrent:
      Succeed(Result::kUpToDate);
      return;
    case UpdateDiscovery::Outcome::kNewer:
      HandOff({.envelope = std::move(found.envelope),
               .version = std::move(found.version),
               .ends_check = true});
      return;
    case UpdateDiscovery::Outcome::kFailed:
      if (found.reached_server &&
          (!waiting_.empty() || schedule_.IsFailingForLong())) {
        LookWithoutFile(found.earliest_retry);
      } else {
        Fail(found.earliest_retry);
      }
      return;
    case UpdateDiscovery::Outcome::kWaiting:
      if (!due_.is_null()) {
        due_ = found.earliest_retry;
      }
      Finish(Result::kFailed);
      return;
  }
}

void UpdateChecker::LookWithoutFile(base::Time earliest_retry) {
  stage_ = Stage::kHandingOff;
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE,
      {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
       base::TaskShutdownBehavior::CONTINUE_ON_SHUTDOWN},
      base::BindOnce(
          [](bool automatic) {
            return IsUpdaterRunning() || LetUpdaterLook(automatic);
          },
          /*automatic=*/waiting_.empty()),
      base::BindOnce(
          [](base::WeakPtr<UpdateChecker> self, base::Time earliest_retry,
             bool started) {
            if (self) {
              self->Fail(earliest_retry,
                         started ? Result::kUpdating : Result::kFailed);
            }
          },
          weak_.GetWeakPtr(), earliest_retry));
}

void UpdateChecker::HandOff(Offer offer) {
  const bool automatic = waiting_.empty();
  stage_ = Stage::kHandingOff;
  later_.reset();
  if (automatic && net::NetworkChangeNotifier::GetConnectionCost() ==
                       net::NetworkChangeNotifier::CONNECTION_COST_METERED) {
    const bool ends_check = std::exchange(offer.ends_check, false);
    later_ = std::move(offer);
    if (ends_check) {
      Succeed(Result::kUpdating);
    } else {
      Finish(Result::kUpdating);
    }
    return;
  }
  if (handed_off_.IsValid() && offer.version == handed_off_ &&
      IsUpdaterRunning()) {
    OnHandedOff(std::move(offer), HandoffResult::kAccepted);
    return;
  }
  auto hand_off = base::BindOnce(&HandOffUnlessReady, offer.envelope,
                                 offer.version, automatic);
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE,
      {base::MayBlock(), base::WithBaseSyncPrimitives(),
       automatic ? base::TaskPriority::BEST_EFFORT
                 : base::TaskPriority::USER_VISIBLE,
       base::TaskShutdownBehavior::CONTINUE_ON_SHUTDOWN},
      std::move(hand_off),
      base::BindOnce(&UpdateChecker::OnHandedOff, weak_.GetWeakPtr(),
                     std::move(offer)));
}

void UpdateChecker::OnHandedOff(Offer offer, HandoffResult result) {
  if (result == HandoffResult::kBusy && offer.attempt < kHandoffAttempts) {
    const base::TimeDelta pause = kBusyPause * offer.attempt;
    ++offer.attempt;
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(&UpdateChecker::HandOff, weak_.GetWeakPtr(),
                       std::move(offer)),
        pause);
    return;
  }
  const bool accepted = result == HandoffResult::kAccepted;
  if (accepted) {
    handed_off_ = offer.version;
  }
  if (!offer.ends_check) {
    Finish(accepted ? Result::kUpdating : Result::kFailed);
  } else if (accepted) {
    Succeed(Result::kUpdating);
  } else {
    Fail(base::Time());
  }
}

void UpdateChecker::Succeed(Result result) {
  const base::Time next = schedule_.RecordSuccess(base::Time::Now());
  if (!due_.is_null()) {
    due_ = next;
  }
  SaveSchedule();
  Finish(result);
}

void UpdateChecker::Fail(base::Time earliest_retry, Result result) {
  const base::Time next =
      schedule_.RecordFailure(base::Time::Now(), earliest_retry);
  if (!due_.is_null()) {
    due_ = next;
  }
  SaveSchedule();
  Finish(result);
}

void UpdateChecker::Finish(Result result) {
  stage_ = Stage::kIdle;
  for (ResultCallback& done : std::exchange(waiting_, {})) {
    std::move(done).Run(result);
  }
  Arm();
}

UpdateChecker::Accepted UpdateChecker::ReadAccepted() const {
  Accepted accepted;
  const base::DictValue& saved =
      g_browser_process->local_state()->GetDict(kUpdateCheckPref);
  const std::string* envelope = saved.FindString(kAcceptedHead);
  if (envelope && base::Base64Decode(*envelope, &accepted.envelope)) {
    if (const std::string* etag = saved.FindString(kAcceptedEtag)) {
      accepted.etag = *etag;
    }
  } else {
    accepted.envelope.clear();
  }
  return accepted;
}

void UpdateChecker::SaveSchedule() const {
  ScopedDictPrefUpdate update(g_browser_process->local_state(),
                              kUpdateCheckPref);
  schedule_.SaveTo(*update);
}

void UpdateChecker::SaveAccepted(const Accepted& accepted) const {
  ScopedDictPrefUpdate update(g_browser_process->local_state(),
                              kUpdateCheckPref);
  update->Set(kAcceptedHead, base::Base64Encode(accepted.envelope));
  update->Set(kAcceptedEtag, accepted.etag);
}

}  // namespace krypton
