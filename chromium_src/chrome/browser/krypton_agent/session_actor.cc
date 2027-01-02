#include "chrome/browser/krypton_agent/agent_session_internal.h"

#include <utility>

#include "base/strings/strcat.h"
#include "base/task/bind_post_task.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/actor/actor_keyed_service.h"
#include "chrome/browser/actor/actor_metrics.h"
#include "chrome/browser/actor/enterprise_policy_checker.h"
#include "chrome/browser/krypton_agent/action_failures.h"
#include "chrome/browser/krypton_agent/browser_page_dialog.h"
#include "chrome/browser/krypton_agent/browser_prompt_gate.h"
#include "chrome/browser/krypton_agent/site_allowlist.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_change_type.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/common/actor/action_result.h"
#include "components/actor/core/task_source_info.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/web_contents.h"

namespace krypton_agent {
namespace {

// Long enough for what an action starts, such as a download or a slow page.
// After that the tab behaves as if the chat had never used it.
constexpr base::TimeDelta kReleaseDelay = base::Seconds(8);

}  // namespace

bool AgentSession::IsBound(const WorkTab& tab) const {
  return bound_tab_ == tab.id && actor_tab_bound_ && service_ &&
         service_->GetTask(task_id_) && gated_contents_ &&
         gated_contents_.get() == tab.contents();
}

// Returns whether the browser controls the tab already. Otherwise this takes
// the call, and it goes on in OnTabBound().
bool AgentSession::BindTab(PendingCall& call, WorkTab& tab) {
  release_.Stop();
  if (IsBound(tab)) {
    return true;
  }
  ReleaseTab();
  task_id_ = service_->CreateTaskWithOptions(
      actor::TaskSourceInfo(actor::TaskSourceInfo::Client::kKrypton, "krypton"),
      actor::GetNullEnterprisePolicyChecker(), nullptr, gate_.GetWeakPtr(),
      &ui_, std::nullopt,
      actor::ActorKeyedService::AllowedSchemes::kRequireHttpsOrHttp);
  auto* task = service_->GetTask(task_id_);
  if (!task) {
    Finish(call.call_id, "The browser couldn't take control of the tab.", true);
    return false;
  }
  bound_tab_ = tab.id;
  task_state_observation_ =
      service_->AddTaskStateChangedCallback(base::BindRepeating(
          &AgentSession::OnActorTaskStateChanged, weak_factory_.GetWeakPtr()));
  task->AddActorSurface(actor::ActorSurfaceHandle::From(tab.handle),
                        /*stop_task_on_detach=*/true,
                        base::BindPostTaskToCurrentDefault(base::BindOnce(
                            &AgentSession::OnTabBound,
                            weak_factory_.GetWeakPtr(), std::move(call))));
  return false;
}

void AgentSession::OnTabBound(PendingCall call,
                              actor::mojom::ActionResultPtr result) {
  if (!HasCall(call.call_id)) {
    return;
  }
  auto* tab = TabOf(call);
  if (!tab) {
    return;
  }
  if (!result || !actor::IsOk(*result) || bound_tab_ != tab->id ||
      !BindPageGates(*tab->contents())) {
    const std::string reason =
        result && !actor::IsOk(*result)
            ? DescribeActionFailure(result->code)
            : std::string("The browser couldn't take control of the tab.");
    ReleaseTab();
    Finish(call.call_id, reason, true);
    return;
  }
  SetActorTabBound(true);
  // A question of the page can have given the tab to the user already.
  if (!HasCall(call.call_id) || handed_off_) {
    return;
  }
  if (call.name == "open_url") {
    PerformAction(std::move(call), *tab, PageOutline());
  } else {
    LoadTab(std::move(call));
  }
}

bool AgentSession::BindPageGates(content::WebContents& contents) {
  const auto self = weak_factory_.GetWeakPtr();
  if (!BindBrowserPromptGate(
          contents,
          AgentTabGate(
              base::BindRepeating(
                  [](base::WeakPtr<AgentSession> session) {
                    return session && session->PauseForNativePrompt();
                  },
                  self),
              base::BindRepeating(
                  [](base::WeakPtr<AgentSession> session,
                     content::NavigationHandle& navigation, bool redirected) {
                    return session &&
                           session->OnAgentNavigation(navigation, redirected);
                  },
                  self),
              base::BindRepeating(
                  [](base::WeakPtr<AgentSession> session, const GURL& address) {
                    if (session) {
                      session->OnAgentNewWindow(address);
                    }
                  },
                  self),
              base::BindRepeating(
                  [](base::WeakPtr<AgentSession> session) {
                    return session && session->HoldPageDialog();
                  },
                  self)))) {
    return false;
  }
  gated_contents_ = contents.GetWeakPtr();
  if (auto* permissions =
          permissions::PermissionRequestManager::FromWebContents(&contents)) {
    permissions_observation_.Observe(permissions);
    if (permissions->IsRequestInProgress()) {
      OnPromptAdded();
    }
  }
  return true;
}

void AgentSession::ReleaseTab() {
  release_.Stop();
  acting_call_.clear();
  permissions_observation_.Reset();
  if (auto contents = std::exchange(gated_contents_, nullptr)) {
    UnbindBrowserPromptGate(*contents);
  }
  SetActorTabBound(false);
  task_state_observation_ = {};
  const auto task = std::exchange(task_id_, actor::TaskId());
  if (service_ && !task.is_null() && service_->GetTask(task)) {
    service_->StopTask(task, actor::ActorTask::StoppedReason::kStoppedByUser);
  }
  bound_tab_.clear();
  opening_site_.clear();
  may_leave_site_ = false;
  opening_navigation_.reset();
  passed_origin_.reset();
  shown_dialog_.clear();
}

void AgentSession::ReleaseTabLater() {
  if (!bound_tab_.empty() && acting_call_.empty()) {
    release_.Start(
        FROM_HERE, kReleaseDelay,
        base::BindOnce(&AgentSession::OnReleaseTime, base::Unretained(this)));
  }
}

void AgentSession::OnReleaseTime() {
  // Letting go stops a page that still loads, and answers an open dialog.
  if (handed_off_ ||
      (gated_contents_ && (gated_contents_->IsLoading() ||
                           ReadAgentPageDialog(*gated_contents_)))) {
    ReleaseTabLater();
  } else {
    ReleaseTab();
  }
}

void AgentSession::OnActorTaskStateChanged(actor::ActorTask& task) {
  if (task.id() == task_id_ && service_ && !service_->GetTask(task_id_)) {
    SetActorTabBound(false);
  }
}

void AgentSession::SetActorTabBound(bool bound) {
  if (std::exchange(actor_tab_bound_, bound) == bound) {
    return;
  }
  const auto* tab = FindTab(bound_tab_);
  if (!tab) {
    return;
  }
  // This can come while the tab strip changes, so the sign on the tab follows
  // once it's done.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](tabs::TabHandle handle, SessionID window_id) {
            auto* tab = handle.Get();
            auto* window = tab ? tab->GetBrowserWindowInterface() : nullptr;
            auto* strip = window && window->GetWindow() &&
                                  window->GetSessionID() == window_id
                              ? window->GetTabStripModel()
                              : nullptr;
            if (strip && strip->GetIndexOfTab(tab) != TabStripModel::kNoTab) {
              strip->NotifyTabChanged(tab, TabChangeType::kAll);
            }
          },
          tab->handle, window_id_));
}

// Decides about a navigation in the tab that the browser controls, before its
// request goes out. The user's own don't come here.
bool AgentSession::OnAgentNavigation(content::NavigationHandle& navigation,
                                     bool redirected) {
  const GURL& url = navigation.GetURL();
  const auto* tab = FindTab(bound_tab_);
  if (!IsRunning() || handed_off_ || !tab ||
      navigation.GetWebContents() != tab->contents() ||
      !navigation.IsInPrimaryMainFrame() ||
      !ConfirmationGate::IsWebNavigation(url)) {
    return false;
  }
  const auto site = AgentSite(url);
  const auto id = navigation.GetNavigationId();
  bool allowed = site == tab->Site() || opening_navigation_ == id;
  if (!allowed && !opening_navigation_ && !redirected &&
      (may_leave_site_ || (!opening_site_.empty() && site == opening_site_))) {
    // Where its redirects lead is up to the site. Reading what comes out there
    // needs access again.
    opening_navigation_ = id;
    allowed = true;
  }
  if (!allowed) {
    allowed = CheckAddress(Step::kOpenSite, url) == Permission::kAllow;
  }
  if (allowed) {
    passed_origin_ = url::Origin::Create(url);
  }
  return allowed;
}

// The browser refuses the window. Its address opens as a tab of the chat once
// the action is through, like any other address.
void AgentSession::OnAgentNewWindow(const GURL& address) {
  if (!acting_call_.empty() && ConfirmationGate::IsWebNavigation(address)) {
    new_window_ = address;
  }
}

// The actor framework asks again before a page of another origin may commit.
bool AgentSession::OnOriginCheck(const url::Origin& origin) {
  const auto* tab = FindTab(bound_tab_);
  return IsRunning() && !handed_off_ && tab &&
         (origin == passed_origin_ ||
          origin ==
              url::Origin::Create(tab->contents()->GetLastCommittedURL()));
}

bool AgentSession::PauseForNativePrompt() {
  if (handed_off_ || !IsRunning() || bound_tab_.empty()) {
    return false;
  }
  acting_call_.clear();
  if (const auto* call = AloneCall()) {
    Abort(std::string(*call),
          "The browser asks the user something, so they have control of the "
          "tab. Wait for them, then read the page again.");
  }
  BeginHandoff("take_over", {});
  return true;
}

void AgentSession::BeginHandoff(std::string_view reason,
                                std::string_view call_id) {
  const std::string id(call_id);
  const auto call = running_.find(id);
  const std::string tab_id = !bound_tab_.empty()      ? bound_tab_
                             : call != running_.end() ? call->second.tab
                                                      : std::string();
  auto* tab = FindTab(tab_id.empty() ? current_tab_ : tab_id);
  if (tab) {
    tab->page.reset();
  }
  if (!options_ || !options_->handoff) {
    Finish(id, "Only the user can do this step, and this session can't ask.",
           true);
    return;
  }
  handed_off_ = true;
  handoff_call_ = id;
  opening_site_.clear();
  may_leave_site_ = false;
  if (auto* task = service_ ? service_->GetTask(task_id_) : nullptr;
      task && task->IsUnderActorControl()) {
    task->Pause(/*from_actor=*/true);
  }
  options_->handoff.Run(
      std::string(reason), tab ? TabTitle(*tab) : "",
      base::BindPostTaskToCurrentDefault(base::BindOnce(
          &AgentSession::OnHandoffDecision, weak_factory_.GetWeakPtr(), id)));
}

void AgentSession::EndHandoff() {
  handed_off_ = false;
  handoff_call_.clear();
  pending_handoff_.Reset();
  if (auto* task = service_ ? service_->GetTask(task_id_) : nullptr;
      task && task->IsUnderUserControl()) {
    task->Resume();
  }
  ReleaseTabLater();
}

void AgentSession::OnHandoffDecision(std::string call_id, bool done) {
  // An answer to an earlier question says nothing about this one.
  if (!IsRunning() || !handed_off_ || handoff_call_ != call_id) {
    return;
  }
  if (const auto* permissions = permissions_observation_.GetSource();
      permissions && permissions->IsRequestInProgress()) {
    pending_handoff_ =
        base::BindOnce(&AgentSession::OnHandoffDecision,
                       weak_factory_.GetWeakPtr(), std::move(call_id), done);
    return;
  }
  EndHandoff();
  Notify("session.handoff_result", done ? "completed" : "declined");
  ScheduleNextCall();
  // The other steps of a batch were planned for the page before this.
  const bool in_batch = batch_ && batch_->step_id == call_id;
  Finish(call_id,
         done ? "The user is done. Read the page again."
              : "The user didn't do this step. Ask how to go on.",
         /*error=*/in_batch);
}

void AgentSession::OnPermissionRequestManagerDestructed() {
  permissions_observation_.Reset();
}

void AgentSession::OnPromptAdded() {
  PauseForNativePrompt();
}

void AgentSession::OnRequestsFinalized() {
  if (pending_handoff_) {
    std::move(pending_handoff_).Run();
  }
}

}  // namespace krypton_agent
