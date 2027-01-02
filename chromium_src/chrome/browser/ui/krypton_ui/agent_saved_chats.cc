// Copyright 2027 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/agent_saved_chats.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/json/values_util.h"
#include "base/time/time.h"
#include "chrome/browser/krypton_agent/agent_session.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/krypton_ui/agent_providers.h"
#include "krypton_ui/abi/agent.h"
#include "krypton_ui/abi/ui.h"

namespace krypton_ui {

using records::Flag;
using records::IsSet;
using records::Text;
using records::ToKr;

namespace {

// Added to a chat's record for the interface.
constexpr char kActive[] = "panel_active";
constexpr char kProvider[] = "panel_provider";

}  // namespace

AgentSavedChats::AgentSavedChats(Profile& profile,
                                 AgentUi& ui,
                                 AgentProviders& providers,
                                 Delegate& delegate)
    : profile_(profile), ui_(ui), providers_(providers), delegate_(delegate) {}

AgentSavedChats::~AgentSavedChats() = default;

void AgentSavedChats::Refresh() {
  if (ui_->overview()) {
    krypton_agent::ListAgentSavedSessions(
        *profile_, base::BindOnce(&AgentSavedChats::OnList,
                                  weak_factory_.GetWeakPtr(), ++generation_));
  }
}

void AgentSavedChats::Reset() {
  ++generation_;
  error_.clear();
  active_.clear();
  chats_.clear();
  Publish();
}

void AgentSavedChats::OnList(unsigned generation,
                             std::optional<base::ListValue> list) {
  // A list that can't be read now leaves the chats on screen.
  if (generation != generation_ || !list) {
    return;
  }
  AgentRecords next;
  for (auto& value : *list) {
    if (!value.is_dict()) {
      continue;
    }
    if (const auto session = Text(value.GetDict(), "session_id");
        !session.empty()) {
      next.insert_or_assign(ids_.For(session), std::move(value).TakeDict());
    }
  }
  chats_ = std::move(next);
  Publish();
  delegate_->OnSavedChatsChanged();
}

void AgentSavedChats::SetActive(std::string_view session) {
  if (active_ != session) {
    active_ = session;
    Publish();
  }
}

void AgentSavedChats::Publish() {
  const auto* ui = ui_->overview();
  if (!ui) {
    return;
  }
  AgentRecords next;
  for (const auto& [id, chat] : chats_) {
    const auto instance = Text(chat, "provider");
    const auto* provider = providers_->Find(providers_->KnownId(instance));
    next.emplace(
        id, chat.Clone()
                .Set(kActive, Text(chat, "session_id") == active_)
                .Set(kProvider, provider ? Text(*provider, "name") : instance));
  }
  records::Reconcile(
      published_, std::move(next),
      [this, ui](KrAgentRecordId id, const base::DictValue& chat) {
        if (!KR_HAS_SLOT(ui, KrShellUI, upsert_agent_session) ||
            !ui->upsert_agent_session) {
          return;
        }
        const auto used = base::ValueToTime(chat.Find("activity"));
        const KrAgentSession row{
            .struct_size = sizeof(KrAgentSession),
            .id = id,
            .flags = Flag(IsSet(chat, "archived"), KR_AGENT_SESSION_ARCHIVED) |
                     Flag(!Text(chat, "native_thread_id").empty(),
                          KR_AGENT_SESSION_RECOVERABLE) |
                     Flag(IsSet(chat, kActive), KR_AGENT_SESSION_ACTIVE),
            .provider = providers_->IdOf(Text(chat, "provider")),
            .updated = used ? used->InMillisecondsSinceUnixEpoch() : 0,
            .title = ToKr(Text(chat, "title")),
            .detail = ToKr(Text(chat, kProvider))};
        ui->upsert_agent_session(ui->self, &row);
      },
      [ui](KrAgentRecordId id) {
        if (KR_HAS_SLOT(ui, KrShellUI, remove_agent_session) &&
            ui->remove_agent_session) {
          ui->remove_agent_session(ui->self, id);
        }
      });
}

const base::DictValue* AgentSavedChats::Find(KrAgentRecordId id) const {
  return records::Find(chats_, id);
}

bool AgentSavedChats::SetArchived(KrAgentRecordId id, bool archived) {
  const auto* chat = Find(id);
  return chat &&
         krypton_agent::SetAgentSessionArchived(
             *profile_, std::string(Text(*chat, "session_id")), archived,
             base::BindOnce(&AgentSavedChats::OnChanged,
                            weak_factory_.GetWeakPtr()));
}

bool AgentSavedChats::Delete(KrAgentRecordId id) {
  const auto* chat = Find(id);
  return chat &&
         krypton_agent::DeleteAgentSavedSessions(
             *profile_, std::string(Text(*chat, "session_id")), std::nullopt,
             base::BindOnce(&AgentSavedChats::OnChanged,
                            weak_factory_.GetWeakPtr()));
}

bool AgentSavedChats::DeleteAll() {
  return krypton_agent::DeleteAgentSavedSessions(
      *profile_, std::nullopt, std::nullopt,
      base::BindOnce(&AgentSavedChats::OnChanged, weak_factory_.GetWeakPtr()));
}

void AgentSavedChats::Forget(const std::string& session) {
  krypton_agent::DeleteAgentSavedSessions(
      *profile_, session, std::nullopt,
      base::BindOnce(&AgentSavedChats::OnChanged, weak_factory_.GetWeakPtr()));
}

void AgentSavedChats::OnChanged(bool success) {
  if (success) {
    error_.clear();
    Refresh();
    return;
  }
  error_ = "The browser could not update saved sessions.";
  delegate_->OnSavedChatsChanged();
}

}  // namespace krypton_ui
