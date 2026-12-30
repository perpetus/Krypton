// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_SYNC_SYNC_MIRROR_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_SYNC_SYNC_MIRROR_H_

#include <cstdint>
#include <map>
#include <optional>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/raw_ref.h"
#include "chrome/browser/ui/krypton_ui/sync/sync_types.h"
#include "components/prefs/pref_change_registrar.h"

class Profile;

namespace krypton_ui {

// The profile's side of sync: what it has, how often that changed, and taking
// over what the other devices have.
class SyncMirror {
 public:
  // `changed` runs when the user changed something that syncs.
  SyncMirror(Profile& profile,
             std::vector<KsKind> kinds,
             base::RepeatingClosure changed);
  ~SyncMirror();
  SyncMirror(const SyncMirror&) = delete;
  SyncMirror& operator=(const SyncMirror&) = delete;

  void SetKinds(std::vector<KsKind> kinds);
  [[nodiscard]] SyncBrowser Read();
  // Returns what the profile has now, or nullopt if it has moved on since the
  // offer was made and nothing was changed.
  [[nodiscard]] std::optional<SyncBrowser> TakeOver(const SyncOffer& offer);

 private:
  void Watch(KsKind kind);
  void OnPrefChanged(KsKind kind);
  void CountChange();

  const raw_ref<Profile> profile_;
  const base::RepeatingClosure changed_;
  std::map<KsKind, std::vector<SyncItem>> known_;
  // Not a change by the user.
  bool is_taking_over_ = false;
  PrefChangeRegistrar prefs_;
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_SYNC_SYNC_MIRROR_H_
