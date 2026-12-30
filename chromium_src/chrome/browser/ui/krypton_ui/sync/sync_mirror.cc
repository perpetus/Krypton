// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/sync/sync_mirror.h"

#include <utility>

#include "base/auto_reset.h"
#include "base/functional/bind.h"
#include "base/strings/string_number_conversions.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/krypton_ui/sync/sync_data.h"
#include "chrome/browser/ui/krypton_ui/sync/sync_prefs.h"
#include "components/prefs/pref_service.h"

namespace krypton_ui {
namespace {

uint64_t ReadCounter(const PrefService& prefs, const char* name) {
  uint64_t value = 0;
  base::StringToUint64(prefs.GetString(name), &value);
  return value;
}

void WriteCounter(PrefService& prefs, const char* name, uint64_t value) {
  prefs.SetString(name, base::NumberToString(value));
}

}  // namespace

SyncMirror::SyncMirror(Profile& profile,
                       std::vector<KsKind> kinds,
                       base::RepeatingClosure changed)
    : profile_(profile), changed_(std::move(changed)) {
  prefs_.Init(profile.GetPrefs());
  for (const KsKind kind : kinds) {
    Watch(kind);
  }
}

SyncMirror::~SyncMirror() = default;

void SyncMirror::SetKinds(std::vector<KsKind> kinds) {
  prefs_.RemoveAll();
  known_.clear();
  for (const KsKind kind : kinds) {
    Watch(kind);
  }
  // An offer that is on its way is for the old choice.
  CountChange();
}

SyncBrowser SyncMirror::Read() {
  const PrefService& prefs = *profile_->GetPrefs();
  SyncBrowser browser;
  browser.revision = ReadCounter(prefs, kSyncRevisionPref);
  browser.applied = ReadCounter(prefs, kSyncAppliedPref);
  for (auto& [kind, items] : known_) {
    SyncList list = ReadSyncList(prefs, kind);
    items = list.items;
    browser.lists.emplace(kind, std::move(list));
  }
  return browser;
}

std::optional<SyncBrowser> SyncMirror::TakeOver(const SyncOffer& offer) {
  PrefService& prefs = *profile_->GetPrefs();
  if (offer.expects != ReadCounter(prefs, kSyncRevisionPref)) {
    return std::nullopt;
  }
  {
    const base::AutoReset<bool> taking_over(&is_taking_over_, true);
    if (!WriteSyncLists(*profile_, offer.lists)) {
      // The offer gave a new Space a number that is no longer free. The next
      // one is made for the numbers that are free now.
      CountChange();
      return std::nullopt;
    }
  }
  WriteCounter(prefs, kSyncRevisionPref, offer.revision);
  WriteCounter(prefs, kSyncAppliedPref, offer.number);
  return Read();
}

void SyncMirror::Watch(KsKind kind) {
  known_[kind] = ReadSyncList(*profile_->GetPrefs(), kind).items;
  for (const char* pref : SyncListPrefs(kind)) {
    // Safe because the registrar is a member.
    prefs_.Add(pref, base::BindRepeating(&SyncMirror::OnPrefChanged,
                                         base::Unretained(this), kind));
  }
}

void SyncMirror::OnPrefChanged(KsKind kind) {
  if (is_taking_over_) {
    return;
  }
  auto items = ReadSyncList(*profile_->GetPrefs(), kind).items;
  if (items == known_[kind]) {
    return;
  }
  known_[kind] = std::move(items);
  CountChange();
}

void SyncMirror::CountChange() {
  PrefService& prefs = *profile_->GetPrefs();
  WriteCounter(prefs, kSyncRevisionPref,
               ReadCounter(prefs, kSyncRevisionPref) + 1);
  changed_.Run();
}

}  // namespace krypton_ui
