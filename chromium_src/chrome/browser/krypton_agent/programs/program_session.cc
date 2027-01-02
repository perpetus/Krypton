#include "chrome/browser/krypton_agent/programs/program_session.h"

#include <algorithm>
#include <set>
#include <utility>

#include "base/no_destructor.h"
#include "chrome/browser/actor/actor_keyed_service.h"
#include "chrome/browser/krypton_agent/agent_session_internal.h"
#include "chrome/browser/krypton_agent/agent_tools.h"
#include "chrome/browser/krypton_agent/local_page_translation.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"

namespace krypton_agent {
namespace {

std::set<AgentSession*>& Sessions() {
  static base::NoDestructor<std::set<AgentSession*>> sessions;
  return *sessions;
}

}  // namespace

base::ListValue ListProgramTools(bool has_task) {
  auto tools = ListTools([](std::string_view name) {
    return IsProgramTool(name) &&
           (name != "translate_page" || CanTranslateLocally());
  });
  if (has_task) {
    tools.Insert(
        tools.begin(),
        base::Value(
            base::DictValue()
                .Set("name", kGetTaskTool)
                .Set("description",
                     "The task that the user handed over to you, in their own "
                     "words, with the tabs that belong to it.")
                .Set("inputSchema", base::DictValue()
                                        .Set("type", "object")
                                        .Set("properties", base::DictValue()))
                .Set("annotations",
                     base::DictValue().Set("readOnlyHint", true))));
  }
  return tools;
}

std::unique_ptr<ProgramSession> ProgramSession::Start(
    BrowserWindowInterface& window,
    SessionOptions options,
    SessionEvent events) {
  auto* profile = window.GetProfile();
  auto* service = profile && profile->IsRegularProfile() &&
                          !window.IsDeleteScheduled() &&
                          IsProductionAgentEnabled()
                      ? actor::ActorKeyedService::Get(profile)
                      : nullptr;
  if (!service) {
    return nullptr;
  }
  auto session = std::make_unique<AgentSession>(window, *service);
  session->StartProgram(std::move(options), std::move(events));
  return std::unique_ptr<ProgramSession>(
      new ProgramSession(std::move(session)));
}

ProgramSession::ProgramSession(std::unique_ptr<AgentSession> session)
    : session_(std::move(session)) {
  Sessions().insert(session_.get());
}

ProgramSession::~ProgramSession() {
  Sessions().erase(session_.get());
}

bool ProgramSession::running() const {
  return !session_->stopped();
}

void ProgramSession::SetLevel(PermissionLevel level) {
  session_->SetLevel(level);
}

std::string ProgramSession::Introduce(const ChatMessage& task) {
  return session_->ProviderText(task);
}

void ProgramSession::Receive(base::DictValue message, ToolPipe::Reply reply) {
  session_->HandleMessage(std::move(message), std::move(reply));
}

bool IsProgramWorkingOnTab(const tabs::TabInterface& tab) {
  return std::ranges::any_of(Sessions(), [&tab](const AgentSession* session) {
    return session->ShowsWorkingOn(tab);
  });
}

}  // namespace krypton_agent
