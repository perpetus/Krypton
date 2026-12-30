// Copyright 2026 Krypton Authors
// Use of this source code is governed by the license in the LICENSE file.
#include "chrome/browser/win/krypton_update_service.h"

#include <memory>
#include <string>
#include <utility>

#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/task/bind_post_task.h"
#include "base/task/thread_pool.h"
#include "base/threading/sequence_bound.h"
#include "base/time/time.h"
#include "build/branding_buildflags.h"
#include "chrome/browser/ui/webui/help/version_updater.h"
#include "chrome/browser/win/krypton_update_checker.h"
#include "chrome/browser/win/krypton_update_handoff.h"
#include "chrome/browser/win/krypton_update_status.h"

namespace krypton {
namespace {

base::SequenceBound<UpdaterStatusWatcher> WatchUpdater(
    base::TaskPriority priority,
    UpdaterStatusWatcher::Callback callback) {
  return base::SequenceBound<UpdaterStatusWatcher>(
      base::ThreadPool::CreateSequencedTaskRunner({base::MayBlock(), priority}),
      std::move(callback));
}

#if !BUILDFLAG(GOOGLE_CHROME_BRANDING)
// The About page's view of a check and of the updater's work after it.
class KryptonVersionUpdater final : public VersionUpdater {
 public:
  void CheckForUpdate(StatusCallback callback, PromoteCallback) override {
    weak_.InvalidateWeakPtrs();
    updater_.Reset();
    callback_ = std::move(callback);
    // The updater writes whole seconds.
    started_ = base::Time::Now() - base::Seconds(1);
    if (IsUpdateReady()) {
      FollowUpdater();
      return;
    }
    Report(CHECKING);
    UpdateChecker::Get().CheckNow(
        base::BindOnce(&KryptonVersionUpdater::OnChecked, weak_.GetWeakPtr()));
  }

 private:
  void OnChecked(UpdateChecker::Result result) {
    switch (result) {
      case UpdateChecker::Result::kUpToDate:
        Report(UPDATED);
        return;
      case UpdateChecker::Result::kUpdating:
        FollowUpdater();
        return;
      case UpdateChecker::Result::kOffline:
        Report(FAILED_OFFLINE,
               u"You're offline. Connect to the internet and check again.");
        return;
      case UpdateChecker::Result::kFailed:
        Report(FAILED, u"Couldn't check for updates. Try again later.");
        return;
      case UpdateChecker::Result::kNotInstalled:
        Report(DISABLED,
               u"Install Krypton with KryptonSetup to enable signed updates.");
        return;
    }
  }

  void FollowUpdater() {
    updater_ = WatchUpdater(
        base::TaskPriority::USER_VISIBLE,
        base::BindPostTaskToCurrentDefault(base::BindRepeating(
            &KryptonVersionUpdater::OnUpdaterStatus, weak_.GetWeakPtr())));
  }

  void OnUpdaterStatus(const UpdaterStatus& status) {
    using Stage = UpdaterStatus::Stage;
    // Skip what an earlier update left behind.
    if (status.written < started_ &&
        !(status.stage == Stage::kReady && IsUpdaterRunning())) {
      return;
    }
    switch (status.stage) {
      case Stage::kChecking:
        Report(CHECKING);
        return;
      case Stage::kDownloading:
        Report(UPDATING, status.message, status.progress);
        return;
      case Stage::kReady:
        Report(NEARLY_UPDATED, status.message);
        return;
      case Stage::kUpToDate:
        Report(UPDATED, status.message);
        return;
      case Stage::kWaitingForConnection:
        Report(FAILED_CONNECTION_TYPE_DISALLOWED, status.message);
        return;
      case Stage::kFailed:
        Report(FAILED, status.message);
        return;
    }
  }

  void Report(Status status,
              const std::u16string& message = {},
              int progress = 0) {
    callback_.Run(status, progress, /*rollback=*/false, /*powerwash=*/false,
                  /*version=*/std::string(), /*update_size=*/0, message);
  }

  StatusCallback callback_;
  base::Time started_;
  base::SequenceBound<UpdaterStatusWatcher> updater_;
  base::WeakPtrFactory<KryptonVersionUpdater> weak_{this};
};
#endif

}  // namespace

void MaybeStartSignedUpdater() {
  if (base::CommandLine::ForCurrentProcess()->HasSwitch(
          "disable-background-networking")) {
    return;
  }
  // Keeps IsUpdateReady() current for the whole session.
  static base::NoDestructor<base::SequenceBound<UpdaterStatusWatcher>> updater(
      WatchUpdater(base::TaskPriority::BEST_EFFORT, base::DoNothing()));
  UpdateChecker::Get().StartAutomaticChecks();
}

bool PrepareSignedUpdateRelaunch() {
  return IsUpdateReady() && RequestRelaunchAfterUpdate();
}
}  // namespace krypton

#if !BUILDFLAG(GOOGLE_CHROME_BRANDING)
std::unique_ptr<VersionUpdater> VersionUpdater::Create(content::WebContents*) {
  return std::make_unique<krypton::KryptonVersionUpdater>();
}
#endif
