// Copyright 2027 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/agent_records.h"

#include "chrome/browser/ui/krypton_ui/window_session.h"
#include "krypton_ui/abi/ui.h"

namespace krypton_ui {

AgentIds::AgentIds() = default;
AgentIds::~AgentIds() = default;

KrAgentRecordId AgentIds::For(std::string_view name) {
  if (const auto known = Find(name)) {
    return known;
  }
  ids_.emplace(name, ++last_);
  return last_;
}

KrAgentRecordId AgentIds::Find(std::string_view name) const {
  const auto known = ids_.find(name);
  return known == ids_.end() ? 0 : known->second;
}

void AgentIds::Assign(std::string_view name, KrAgentRecordId id) {
  ids_.insert_or_assign(std::string(name), id);
}

AgentUi::AgentUi(WindowSession& session) : session_(session) {}

bool AgentUi::has_bar_chat() const {
  const auto* ui = session_->api();
  return KR_HAS_SLOT(ui, KrShellUI, set_agent_suggestions) &&
         ui->set_agent_suggestions;
}

const KrShellUI* AgentUi::overview() const {
  return visible_ || has_bar_chat() ? session_->api() : nullptr;
}

const KrShellUI* AgentUi::chat() const {
  return visible_ ? session_->api() : nullptr;
}

bool AgentUi::Show(bool focus) const {
  const auto* ui = session_->api();
  return KR_HAS_SLOT(ui, KrShellUI, show_agent_panel) && ui->show_agent_panel &&
         ui->show_agent_panel(ui->self, true, focus) == KR_OK;
}

namespace records {

std::string_view Text(const base::DictValue& record, std::string_view key) {
  const auto* value = record.FindString(key);
  return value ? std::string_view(*value) : std::string_view();
}

std::string_view Text(KrStr value) {
  return value.data ? std::string_view(value.data, value.size)
                    : std::string_view();
}

KrStr ToKr(std::string_view value) {
  return {value.data(), value.size()};
}

bool Fits(KrStr value, size_t max_bytes) {
  return value.size <= max_bytes && (value.size == 0 || value.data);
}

bool IsSet(const base::DictValue& record, std::string_view key) {
  return record.FindBool(key).value_or(false);
}

uint32_t Flag(bool set, uint32_t bit) {
  return set ? bit : 0u;
}

const base::DictValue* Find(const AgentRecords& records, KrAgentRecordId id) {
  const auto record = records.find(id);
  return record == records.end() ? nullptr : &record->second;
}

}  // namespace records
}  // namespace krypton_ui
