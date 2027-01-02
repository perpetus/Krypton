// Copyright 2027 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_AGENT_ACTIVITY_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_AGENT_ACTIVITY_H_

#include "base/memory/raw_ref.h"
#include "base/values.h"
#include "chrome/browser/ui/krypton_ui/agent_records.h"

namespace krypton_ui {

// The browser tools that the shown chat used. Only an interface without a chat
// in its search bar lists them.
class AgentActivity {
 public:
  explicit AgentActivity(AgentUi& ui);
  ~AgentActivity();

  AgentActivity(const AgentActivity&) = delete;
  AgentActivity& operator=(const AgentActivity&) = delete;

  void Record(const base::DictValue& activity);
  void Clear();
  // Shows the whole list, now that the chat is on screen.
  void Publish();

 private:
  void Upsert(KrAgentRecordId id, const base::DictValue& activity);

  const raw_ref<AgentUi> ui_;
  AgentIds ids_;
  AgentRecords activity_;
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_AGENT_ACTIVITY_H_
