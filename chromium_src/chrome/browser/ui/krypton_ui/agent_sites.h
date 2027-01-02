// Copyright 2027 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_AGENT_SITES_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_AGENT_SITES_H_

#include "base/memory/raw_ref.h"
#include "chrome/browser/ui/krypton_ui/agent_records.h"
#include "krypton_ui/abi/core/types.h"

class Profile;

namespace krypton_ui {

// The sites that the assistant opens without asking.
class AgentSites {
 public:
  AgentSites(Profile& profile, AgentUi& ui);
  ~AgentSites();

  AgentSites(const AgentSites&) = delete;
  AgentSites& operator=(const AgentSites&) = delete;

  void Publish();
  // `flags` and the result are KrAgentSiteFlags.
  bool Add(KrStr entry, uint32_t flags);
  bool Remove(KrAgentRecordId id);
  uint32_t Flags(KrStr entry) const;

 private:
  const raw_ref<Profile> profile_;
  const raw_ref<AgentUi> ui_;
  AgentIds ids_;
  AgentRecords sites_;
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_AGENT_SITES_H_
