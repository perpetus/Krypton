// Copyright 2027 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/agent_activity.h"

#include "krypton_ui/abi/agent.h"
#include "krypton_ui/abi/ui.h"

namespace krypton_ui {

using records::Text;
using records::ToKr;

AgentActivity::AgentActivity(AgentUi& ui) : ui_(ui) {}

AgentActivity::~AgentActivity() = default;

void AgentActivity::Record(const base::DictValue& activity) {
  const auto name = Text(activity, "id");
  if (name.empty() || ui_->has_bar_chat()) {
    return;
  }
  const auto id = ids_.For(name);
  activity_.insert_or_assign(id, activity.Clone());
  Upsert(id, activity);
}

void AgentActivity::Clear() {
  activity_.clear();
  ids_.Clear();
  Publish();
}

void AgentActivity::Publish() {
  const auto* ui = ui_->chat();
  if (KR_HAS_SLOT(ui, KrShellUI, clear_agent_activity) &&
      ui->clear_agent_activity) {
    ui->clear_agent_activity(ui->self);
  }
  for (const auto& [id, activity] : activity_) {
    Upsert(id, activity);
  }
}

void AgentActivity::Upsert(KrAgentRecordId id,
                           const base::DictValue& activity) {
  const auto* ui = ui_->chat();
  if (!KR_HAS_SLOT(ui, KrShellUI, upsert_agent_activity) ||
      !ui->upsert_agent_activity) {
    return;
  }
  const auto state = Text(activity, "state");
  const KrAgentActivity row{
      .struct_size = sizeof(KrAgentActivity),
      .id = id,
      .state = static_cast<uint32_t>(
          state == "done"     ? KR_AGENT_ACTIVITY_DONE
          : state == "failed" ? KR_AGENT_ACTIVITY_FAILED
          : state == "denied" ? KR_AGENT_ACTIVITY_DENIED
                              : KR_AGENT_ACTIVITY_RUNNING),
      .tool = ToKr(Text(activity, "tool"))};
  ui->upsert_agent_activity(ui->self, &row);
}

}  // namespace krypton_ui
