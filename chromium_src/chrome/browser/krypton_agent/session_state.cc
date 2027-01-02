#include "chrome/browser/krypton_agent/agent_session_internal.h"

#include <utility>

#include "base/time/time.h"
#include "chrome/browser/actor/actor_keyed_service.h"
#include "chrome/browser/krypton_agent/history_maintenance.h"
#include "chrome/browser/krypton_agent/sidecar_process.h"
#include "chrome/browser/krypton_agent/suggested_prompt.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "content/public/browser/storage_partition.h"
#include "services/network/public/mojom/clear_data_filter.mojom.h"
#include "services/network/public/mojom/network_context.mojom.h"
#include "third_party/blink/public/common/storage_key/storage_key.h"
#include "ui/gfx/geometry/rect.h"

namespace krypton_agent {

AgentSession::AgentSession(BrowserWindowInterface& window,
                           actor::ActorKeyedService& service)
    : window_(window.GetWeakPtr()),
      window_id_(window.GetSessionID()),
      profile_(window.GetProfile()),
      window_closed_(window.RegisterBrowserDidClose(
          base::BindRepeating(&AgentSession::OnWindowClosed,
                              base::Unretained(this)))),
      service_(service.GetWeakPtr()) {
  gate_.SetOriginCheck(base::BindRepeating(&AgentSession::OnOriginCheck,
                                           base::Unretained(this)));
}

AgentSession::~AgentSession() {
  events_.Reset();
  Stop();
}

ChatThread AgentSession::TakeThread() {
  return ChatThread(std::move(chat_card_), chat_sequence_);
}

bool AgentSession::SetChatBounds(BrowserWindowInterface& window,
                                 const gfx::Rect& bounds) {
  if (!chat_card_ || !OwnsChatWindow(window)) {
    return false;
  }
  return PlaceAgentChatCard(*chat_card_, window, bounds);
}

bool AgentSession::OwnsChatWindow(BrowserWindowInterface& window) const {
  return IsProductionAgentEnabled() && window.GetSessionID() == window_id_ &&
         window.GetProfile() && window.GetProfile()->GetPath() == profile_path_;
}

bool AgentSession::ShowsWorkingOn(const tabs::TabInterface& tab) const {
  const auto* bound = actor_tab_bound_ ? FindTab(bound_tab_) : nullptr;
  return bound && bound->handle == tab.GetHandle();
}

void AgentSession::StopTurn() {
  Stop();
}

void AgentSession::StartDevelopment(tabs::TabInterface& tab) {
  if (auto* work = AdoptTab(tab)) {
    work->AllowReading(work->Site());
    work->AllowUse(work->Site());
    current_tab_ = work->id;
  }
  OpenToolPipe();
}

void AgentSession::StartProgram(SessionOptions&& options, SessionEvent events) {
  options_.emplace(std::move(options));
  events_ = std::move(events);
  profile_path_ = profile().GetPath();
  // Nothing of it is saved.
  careful_saved_ = true;
  ResetIdleTimer();
}

void AgentSession::SetLevel(PermissionLevel level) {
  if (options_) {
    options_->level = level;
  }
}

bool AgentSession::IsRunning() const {
  return !stopped_ && window_ && profile_ && service_;
}

void AgentSession::OnWindowClosed(BrowserWindowInterface*) {
  Stop();
}

void AgentSession::Stop() {
  if (std::exchange(stopped_, true)) {
    return;
  }
  FailQueuedCalls("The chat ended.");
  batch_.reset();
  while (!running_.empty()) {
    Abort(std::string(running_.begin()->first), "The chat ended.");
  }
  idle_.Stop();
  pending_handoff_.Reset();
  questions_.clear();
  weak_factory_.InvalidateWeakPtrs();
  ReleaseTab();
  work_tabs_.clear();
  handshake_.Stop();
  component_.Cancel();
  sidecar_.reset();
  pipe_.reset();
  history_context_.reset();
  sandbox_.reset();
  FinishChatReply();
  chat_writer_.Reset();
  if (chat_card_) {
    chat_card_->SetWorking(false);
  }
  filter_.Clear();
  links_.clear();
  link_numbers_.clear();
  ClearResearchStorage();
  profile_ = nullptr;
  Notify("session.state", "stopped");
  if (!profile_path_.empty()) {
    RescheduleHistoryMaintenance(profile_path_);
  }
}

void AgentSession::ClearResearchStorage() {
  research_cache_.clear();
  research_cache_aliases_.clear();
  research_sign_in_walls_.clear();
  research_sign_in_grants_.clear();
  research_sign_in_denials_.clear();
  research_output_.clear();
  if (research_partition_.empty() || !profile_) {
    return;
  }
  const auto partition = content::StoragePartitionConfig::Create(
      profile_, std::exchange(research_partition_, {}), "research",
      /*in_memory=*/true);
  if (auto* storage =
          profile_->GetStoragePartition(partition, /*can_create=*/false)) {
    storage->ClearData(content::StoragePartition::REMOVE_DATA_MASK_ALL,
                       blink::StorageKey(), base::Time(), base::Time::Max(),
                       base::DoNothing());
    storage->GetNetworkContext()->ClearHttpCache(
        base::Time(), base::Time::Max(), nullptr, base::DoNothing());
  }
}

void AgentSession::ResetIdleTimer() {
  idle_.Start(FROM_HERE, base::Minutes(10),
              base::BindOnce(&AgentSession::Stop, base::Unretained(this)));
}

void AgentSession::SuggestPrompt(std::string text) {
  if (!IsRunning() || !options_ || !options_->suggest_prompt) {
    return;
  }
  if (auto prompt = CleanSuggestedPrompt(text); !prompt.empty()) {
    options_->suggest_prompt.Run(std::move(prompt));
  }
}

}  // namespace krypton_agent
