// Copyright 2026 Krypton Authors
// Use of this source code is governed by the license in the LICENSE file.
#ifndef CHROME_BROWSER_WIN_KRYPTON_UPDATE_SWITCH_H_
#define CHROME_BROWSER_WIN_KRYPTON_UPDATE_SWITCH_H_

#include <map>
#include <memory>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/scoped_multi_source_observation.h"
#include "base/scoped_observation.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/profiles/profile_manager_observer.h"
#include "chrome/browser/profiles/profile_observer.h"

class PrefChangeRegistrar;

namespace krypton {

// The setting "Allow automatic browser updates". Every profile has its own,
// while an update is for the whole browser, so one profile that turned it off
// is enough to stop the automatic checks. Checking by hand always works.
class AutomaticUpdateSwitch : public ProfileManagerObserver,
                              public ProfileObserver {
 public:
  // Runs `changed` whenever a profile's setting changes or a profile loads.
  explicit AutomaticUpdateSwitch(base::RepeatingClosure changed);
  AutomaticUpdateSwitch(const AutomaticUpdateSwitch&) = delete;
  AutomaticUpdateSwitch& operator=(const AutomaticUpdateSwitch&) = delete;
  ~AutomaticUpdateSwitch() override;

  bool IsOn() const;

 private:
  // ProfileManagerObserver:
  void OnProfileAdded(Profile* profile) override;
  void OnProfileManagerDestroying() override;
  // ProfileObserver:
  void OnProfileWillBeDestroyed(Profile* profile) override;

  void Watch(Profile* profile);

  const base::RepeatingClosure changed_;
  std::map<raw_ptr<Profile>, std::unique_ptr<PrefChangeRegistrar>> settings_;
  base::ScopedObservation<ProfileManager, ProfileManagerObserver> manager_{
      this};
  base::ScopedMultiSourceObservation<Profile, ProfileObserver> profiles_{this};
};

}  // namespace krypton

#endif  // CHROME_BROWSER_WIN_KRYPTON_UPDATE_SWITCH_H_
