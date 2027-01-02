#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/task/bind_post_task.h"
#include "chrome/browser/krypton_agent/agent_session_internal.h"

namespace krypton_agent {

// The user decides about each plugin on a card of Krypton's own, which shows
// what it may do. So it needs no question of the chat.
void AgentSession::RunPluginTool(const PendingCall& call) {
  if (call.name == "krypton_plugin_guide") {
    Finish(call.call_id, options_->describe_plugins.Run(
                             session::Field(call.arguments, "id")));
    return;
  }
  if (careful()) {
    Finish(call.call_id,
           "A page in this chat tried to give you orders, so this chat can't "
           "change Krypton. Suggest a new chat to the user.",
           true);
    return;
  }
  options_->write_plugin.Run(
      std::string(session::Field(call.arguments, "manifest")),
      base::BindPostTaskToCurrentDefault(
          base::BindOnce(&AgentSession::OnPluginDecided,
                         weak_factory_.GetWeakPtr(), call.call_id)));
}

void AgentSession::OnPluginDecided(std::string call_id,
                                   std::string answer,
                                   bool failed) {
  Finish(call_id, std::move(answer), failed);
}

}  // namespace krypton_agent
