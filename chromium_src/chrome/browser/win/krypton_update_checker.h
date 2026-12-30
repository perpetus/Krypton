// Copyright 2026 Krypton Authors
// Use of this source code is governed by the license in the LICENSE file.
#ifndef CHROME_BROWSER_WIN_KRYPTON_UPDATE_CHECKER_H_
#define CHROME_BROWSER_WIN_KRYPTON_UPDATE_CHECKER_H_

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/power_monitor/power_observer.h"
#include "base/sequence_checker.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/version.h"
#include "chrome/browser/win/krypton_update_discovery.h"
#include "chrome/browser/win/krypton_update_handoff.h"
#include "chrome/browser/win/krypton_update_schedule.h"
#include "chrome/browser/win/krypton_update_switch.h"
#include "net/base/network_change_notifier.h"
#include "services/network/public/cpp/network_connection_tracker.h"

namespace krypton {

// Decides when the browser looks for an update and starts the updater once one
// is there. One check or one armed check exists at a time, for the whole
// browser. Lives on the UI thread until the process ends.
class UpdateChecker
    : public base::PowerSuspendObserver,
      public network::NetworkConnectionTracker::NetworkConnectionObserver,
      public net::NetworkChangeNotifier::ConnectionCostObserver {
 public:
  enum class Result {
    kUpToDate,
    // The updater has the update and reports its own progress from here on.
    kUpdating,
    kOffline,
    kFailed,
    // This browser wasn't installed by KryptonSetup.
    kNotInstalled,
  };
  using ResultCallback = base::OnceCallback<void(Result)>;

  static UpdateChecker& Get();

  UpdateChecker(const UpdateChecker&) = delete;
  UpdateChecker& operator=(const UpdateChecker&) = delete;

  // Starts the automatic checks, a while from now.
  void StartAutomaticChecks();

  // Checks at once, for the user. Calls during a check share its result.
  void CheckNow(ResultCallback done);

 private:
  friend class base::NoDestructor<UpdateChecker>;
  enum class Stage { kIdle, kAsking, kHandingOff };
  // The newest signed version file this browser accepted.
  struct Accepted {
    std::string envelope;
    std::string etag;
  };
  // An update for the updater.
  struct Offer {
    std::string envelope;
    base::Version version;
    // False for an update found by an earlier check, whose result counted then.
    bool ends_check = false;
    int attempt = 1;
  };

  UpdateChecker();
  ~UpdateChecker() override;

  // base::PowerSuspendObserver:
  void OnSuspend() override;
  void OnResume() override;
  // network::NetworkConnectionTracker::NetworkConnectionObserver:
  void OnConnectionChanged(
      net::NetworkChangeNotifier::ConnectionType type) override;
  // net::NetworkChangeNotifier::ConnectionCostObserver:
  void OnConnectionCostChanged(
      net::NetworkChangeNotifier::ConnectionCost cost) override;

  void OnBrowserSettled();
  void BeginAutomaticChecks(bool installed);
  // Offers an update found earlier to the updater again, without asking any
  // server. A download that didn't finish goes on this way.
  void ResumeEarlierUpdate();
  void OnSettingChanged();

  bool MayCheckByItself() const;
  // Arms the check at `due_`, or parks it while checks aren't possible.
  void Arm();
  void OnDue();
  void CheckForUser(bool installed);
  void Ask();
  void OnFound(UpdateDiscovery::Found found);
  // The way out when servers answer but have no version file: the updater looks
  // for an update by itself. The check still counts as failed.
  void LookWithoutFile(base::Time earliest_retry);
  void HandOff(Offer offer);
  void OnHandedOff(Offer offer, HandoffResult result);
  // Records a check and arms the next one.
  void Succeed(Result result);
  void Fail(base::Time earliest_retry, Result result = Result::kFailed);
  // Ends what is going on and tells the users who wait for it.
  void Finish(Result result);

  Accepted ReadAccepted() const;
  void SaveSchedule() const;
  void SaveAccepted(const Accepted& accepted) const;

  UpdateSchedule schedule_;
  UpdateDiscovery discovery_;
  std::unique_ptr<AutomaticUpdateSwitch> setting_;
  base::OneShotTimer timer_;
  Stage stage_ = Stage::kIdle;
  // When the next check is due. Null until the automatic checks have started.
  base::Time due_;
  bool suspended_ = false;
  bool offline_ = false;

  // The users waiting for an answer. Never empty during a check for them.
  std::vector<ResultCallback> waiting_;
  // The version the updater already works on.
  base::Version handed_off_;
  // An update that waits for a connection that isn't metered.
  std::optional<Offer> later_;

  SEQUENCE_CHECKER(sequence_);
  base::WeakPtrFactory<UpdateChecker> weak_{this};
};

}  // namespace krypton

#endif  // CHROME_BROWSER_WIN_KRYPTON_UPDATE_CHECKER_H_
