#include "chrome/browser/krypton_agent/agent_session_internal.h"

#include <algorithm>
#include <utility>

#include "base/strings/strcat.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/krypton_agent/agent_tools.h"
#include "chrome/browser/krypton_agent/browser_prompt_gate.h"
#include "chrome/browser/krypton_agent/help_topics.h"
#include "chrome/browser/krypton_agent/local_page_translation.h"
#include "chrome/browser/krypton_agent/tool_arguments.h"
#include "chrome/browser/krypton_agent/tool_labels.h"

namespace krypton_agent {

namespace session {

base::DictValue Envelope(std::string_view id) {
  return base::DictValue().Set("v", 1).Set("type", "response").Set("id", id);
}

base::DictValue ProtocolError(std::string_view id,
                              std::string_view code,
                              std::string_view message) {
  return Envelope(id).Set(
      "error", base::DictValue().Set("code", code).Set("message", message));
}

base::DictValue ToolResult(std::string_view id, std::string text, bool error) {
  return Envelope(id).Set(
      "result", base::DictValue()
                    .Set("content", base::ListValue().Append(
                                        base::DictValue()
                                            .Set("type", "text")
                                            .Set("text", std::move(text))))
                    .Set("isError", error));
}

}  // namespace session

using session::Envelope;
using session::Field;
using session::ProtocolError;
using session::ToolResult;

namespace {

constexpr size_t kMaxReads = 4;

CallLane LaneOf(std::string_view tool) {
  return tool == "web_search" || tool == "read_url" ? CallLane::kSearch
         : tool == "read_page" || tool == "find_on_page" ||
                 tool == "current_tab" || tool == "krypton_list_tabs" ||
                 tool == "html_guide" || tool == "krypton_help"
             ? CallLane::kRead
             : CallLane::kAlone;
}

}  // namespace

// What the chat was started with. The permission level decides about the steps
// themselves.
bool AgentSession::CanCall(std::string_view name) const {
  if (name == "krypton_help" || name == "more_tools") {
    return true;
  }
  if (name == "html_render" || name == "html_preview" || name == "html_guide" ||
      name == "show") {
    return chat_card_ &&
           (!options_ || options_->visual_answers != VisualAnswers::kOff);
  }
  if (name == "translate_page" && !CanTranslateLocally()) {
    return false;
  }
  if (name == "krypton_plugin_guide" || name == "krypton_write_plugin") {
    return options_ && options_->describe_plugins && options_->write_plugin;
  }
  if (!options_) {
    // Another program drives the tools on one tab.
    return name != "file_upload" && name != "save_pdf" &&
           name != "read_dialog" && name != "answer_dialog" &&
           !name.starts_with("krypton_");
  }
  if (options_->provider.empty() && !IsProgramTool(name)) {
    return false;
  }
  if (name == "krypton_search_history" || name == "krypton_search_chats") {
    return options_->allow_history;
  }
  if (const auto* operation = Organization::Find(name)) {
    return operation->step == Step::kSeeTabs
               ? options_->allow_tab_list || options_->allow_organize
               : options_->allow_organize;
  }
  if (name == "current_tab") {
    return options_->allow_tab_list;
  }
  if (name == "web_search" || name == "read_url" || name == "open_url") {
    return options_->allow_research;
  }
  return options_->allow_actions || name == "read_page" ||
         name == "find_on_page" || name == "request_handoff";
}

base::ListValue AgentSession::AvailableTools() const {
  return ListTools([this](std::string_view name) { return CanCall(name); });
}

std::optional<std::string> AgentSession::PrepareCall(PendingCall& call,
                                                     bool& error) const {
  error = true;
  const bool explains =
      call.name == "more_tools" && !call.arguments.FindDict("arguments");
  if (call.name == "more_tools") {
    const auto* name = call.arguments.FindString("name");
    if (!name) {
      return "name is missing. more_tools takes the name of a tool, and "
             "arguments to call it.";
    }
    std::string tool = *name;
    auto arguments = call.arguments.Extract("arguments");
    call.name = std::move(tool);
    call.arguments = arguments && arguments->is_dict()
                         ? std::move(arguments->GetDict())
                         : base::DictValue();
  }
  call.name = std::string(CanonicalTool(call.name));
  if (!CanCall(call.name) || call.name == "more_tools" ||
      !ToolSchema(call.name)) {
    return base::StrCat({"There is no tool ", call.name,
                         " in this chat. more_tools names "
                         "the ones that aren't in your list."});
  }
  if (explains) {
    const auto schema = ToolSchema(call.name);
    const auto* properties = schema->FindDict("properties");
    const auto* required = schema->FindList("required");
    if (required || (properties && !properties->empty())) {
      error = false;
      return ExplainTool(call.name);
    }
    // It takes no arguments, so a name alone is the whole call.
  }
  return FitArguments(call.name, call.arguments);
}

bool AgentSession::KnowsCall(std::string_view call_id) const {
  return HasCall(call_id) ||
         std::ranges::any_of(queued_calls_,
                             [call_id](const QueuedCall& queued) {
                               return queued.call.call_id == call_id;
                             });
}

void AgentSession::HandleMessage(base::DictValue message,
                                 ToolPipe::Reply reply) {
  const std::string id(Field(message, "id"));
  const std::string method(Field(message, "method"));
  if (!IsRunning()) {
    std::move(reply).Run(ToolResult(id, "The chat has ended.", true));
    Stop();
    return;
  }
  if (method == "tools.list") {
    std::move(reply).Run(Envelope(id).Set(
        "result", base::DictValue().Set("tools", AvailableTools())));
    return;
  }
  auto* params = message.FindDict("params");
  const std::string call_id(params ? Field(*params, "call_id") : "");
  if (call_id.empty() || call_id.size() > 128) {
    std::move(reply).Run(ToolResult(id, "A valid call ID is required.", true));
    return;
  }
  if (method == "tools.cancel") {
    CancelCall(id, call_id, std::move(reply));
    return;
  }
  if (method != "tools.call") {
    std::move(reply).Run(
        ProtocolError(id, "unknown_method", "Unknown pipe method."));
    return;
  }
  if (KnowsCall(call_id)) {
    std::move(reply).Run(
        ToolResult(id, "This call ID is already pending.", true));
    return;
  }
  auto* arguments = params->FindDict("arguments");
  PendingCall call(call_id, std::string(Field(*params, "name")),
                   arguments ? std::move(*arguments) : base::DictValue());
  bool error = false;
  if (auto answer = PrepareCall(call, error)) {
    std::move(reply).Run(ToolResult(id, std::move(*answer), error));
    return;
  }
  queued_calls_.push_back({id, std::move(call), std::move(reply)});
  ScheduleNextCall();
}

void AgentSession::CancelCall(std::string_view id,
                              std::string_view call_id,
                              ToolPipe::Reply reply) {
  constexpr std::string_view kCancelled = "The call was cancelled.";
  const auto queued =
      std::ranges::find_if(queued_calls_, [call_id](const QueuedCall& entry) {
        return entry.call.call_id == call_id;
      });
  if (queued != queued_calls_.end()) {
    auto cancelled = std::move(*queued);
    queued_calls_.erase(queued);
    std::move(cancelled.reply)
        .Run(ToolResult(cancelled.request_id, std::string(kCancelled), true));
  } else if (HasCall(call_id)) {
    const std::string ending(call_id);
    const std::string step =
        batch_ && batch_->call_id == ending ? batch_->step_id : ending;
    if (!acting_call_.empty() && acting_call_ == step) {
      // Letting go of the tab stops its action.
      ReleaseTab();
    }
    if (step != ending) {
      batch_.reset();
      Abort(step, kCancelled);
    }
    Abort(ending, kCancelled);
  } else {
    std::move(reply).Run(ProtocolError(id, "unknown_call",
                                       "No matching browser call is pending."));
    return;
  }
  std::move(reply).Run(Envelope(id).Set("result", base::DictValue()));
}

void AgentSession::FailQueuedCalls(std::string_view reason) {
  for (auto& queued : std::exchange(queued_calls_, {})) {
    std::move(queued.reply)
        .Run(ToolResult(queued.request_id, std::string(reason), true));
  }
}

void AgentSession::ScheduleNextCall() {
  if (stopped_ || dispatch_pending_ || queued_calls_.empty()) {
    return;
  }
  dispatch_pending_ = true;
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(&AgentSession::RunNextCalls, weak_factory_.GetWeakPtr()));
}

bool AgentSession::CanStart(CallLane lane) const {
  if (handed_off_) {
    return false;
  }
  size_t reads = 0;
  for (const auto& [id, call] : running_) {
    if (lane == CallLane::kAlone || call.lane == CallLane::kAlone ||
        (lane == CallLane::kSearch && call.lane == CallLane::kSearch)) {
      return false;
    }
    reads += call.lane == CallLane::kRead;
  }
  return lane != CallLane::kRead || reads < kMaxReads;
}

void AgentSession::RunNextCalls() {
  dispatch_pending_ = false;
  const auto self = weak_factory_.GetWeakPtr();
  // In the order in which they came: an action waits for the reads before it.
  while (self && !stopped_ && !queued_calls_.empty()) {
    if (!IsRunning()) {
      Stop();
      return;
    }
    if (!CanStart(LaneOf(queued_calls_.front().call.name))) {
      return;
    }
    auto next = std::move(queued_calls_.front());
    queued_calls_.pop_front();
    StartCall(std::move(next));
  }
}

void AgentSession::StartCall(QueuedCall queued) {
  ResetIdleTimer();
  auto& call = queued.call;
  RunningCall running;
  running.lane = LaneOf(call.name);
  running.request_id = std::move(queued.request_id);
  running.tool = call.name;
  running.detail = GetToolDetail(call.name, call.arguments);
  running.reply = std::move(queued.reply);
  auto& entry =
      running_.insert_or_assign(call.call_id, std::move(running)).first->second;
  if (call.name != "act_batch") {
    // The steps of a batch show up themselves.
    ToolActivity(entry, "running");
  }
  Dispatch(std::move(call));
}

void AgentSession::Dispatch(PendingCall call) {
  const auto& name = call.name;
  const auto* operation = Organization::Find(name);
  if (name == "web_search" || name == "read_url") {
    RunResearch(std::move(call));
  } else if (name == "krypton_help" || name == "html_guide") {
    RunSimpleTool(call);
  } else if (name == "current_tab" ||
             (operation && operation->step == Step::kSeeTabs)) {
    RunTabListCall(std::move(call));
  } else if (operation) {
    RunOrganization(std::move(call));
  } else if (name == "html_render" || name == "html_preview") {
    RunHtmlTool(std::move(call));
  } else if (name == "show") {
    ShowReadyForm(std::move(call));
  } else if (name == "krypton_search_history" ||
             name == "krypton_search_chats") {
    RunHistorySearch(std::move(call));
  } else if (name == "read_dialog" || name == "answer_dialog") {
    RunPageDialog(std::move(call));
  } else if (name == "request_handoff") {
    if (auto* tab = DefaultTab(); !call.arguments.contains("tab") && !tab) {
      BeginHandoff(Field(call.arguments, "reason"), call.call_id);
    } else if (ChooseTab(call)) {
      BeginHandoff(Field(call.arguments, "reason"), call.call_id);
    }
  } else if (name == "krypton_plugin_guide" || name == "krypton_write_plugin") {
    RunPluginTool(call);
  } else if (name == "act_batch") {
    StartBatch(std::move(call));
  } else if (name == "open_url") {
    OpenPage(std::move(call));
  } else {
    RunPageCall(std::move(call));
  }
}

void AgentSession::RunSimpleTool(const PendingCall& call) {
  const auto topic = Field(call.arguments, "topic");
  if (call.name == "krypton_help") {
    Finish(call.call_id, std::string(GetKryptonHelp(topic)));
    return;
  }
  auto guide = GetHtmlGuide(topic);
  const bool missing = !guide;
  Finish(call.call_id, guide ? std::move(*guide) : "The guide isn't available.",
         missing);
}

bool AgentSession::HasCall(std::string_view call_id) const {
  return running_.contains(call_id);
}

const std::string* AgentSession::AloneCall() const {
  if (batch_ && running_.contains(batch_->step_id)) {
    return &batch_->step_id;
  }
  const auto found = std::ranges::find_if(running_, [](const auto& entry) {
    return entry.second.lane == CallLane::kAlone;
  });
  return found == running_.end() ? nullptr : &found->first;
}

void AgentSession::SetCallDetail(std::string_view call_id, std::string detail) {
  const auto call = running_.find(call_id);
  if (call != running_.end() && call->second.detail != detail) {
    call->second.detail = std::move(detail);
    ToolActivity(call->second, "running");
  }
}

void AgentSession::Finish(const std::string& call_id,
                          std::string text,
                          bool error) {
  const auto call = running_.find(call_id);
  if (call == running_.end()) {
    return;
  }
  if (!error && options_ && careful() && !careful_saved_) {
    // A page tried to give the chat orders. The chat has to stay careful when
    // it's opened again, so that is saved before the model goes on.
    const bool posted = HistoryTaskRunner()->PostTaskAndReplyWithResult(
        FROM_HERE,
        base::BindOnce(&UpdateHistorySession, profile_path_, session_id_, true,
                       std::optional<ProviderSessionRef>()),
        base::BindOnce(&AgentSession::OnCarefulSaved,
                       weak_factory_.GetWeakPtr(), call_id, std::move(text)));
    if (!posted) {
      Stop();
    }
    return;
  }
  const std::string_view state = !error                ? "done"
                                 : call->second.denied ? "denied"
                                                       : "failed";
  auto response = ToolResult({}, std::move(text), error);
  Answer(call_id, state, std::move(*response.FindDict("result")));
}

void AgentSession::OnCarefulSaved(std::string call_id,
                                  std::string text,
                                  bool saved) {
  careful_saved_ |= saved;
  Finish(
      call_id,
      saved ? std::move(text) : "The browser couldn't save this chat's state.",
      !saved);
}

void AgentSession::FinishImage(const std::string& call_id,
                               base::Value image,
                               base::ListValue content,
                               base::DictValue details) {
  content.Append(base::DictValue()
                     .Set("type", "image")
                     .Set("mimeType", "image/png")
                     .Set("data", std::move(image)));
  auto result = base::DictValue()
                    .Set("content", std::move(content))
                    .Set("isError", false);
  if (!details.empty()) {
    result.Set("structuredContent", std::move(details));
  }
  Answer(call_id, "done", std::move(result));
}

void AgentSession::Abort(const std::string& call_id, std::string_view message) {
  if (HasCall(call_id)) {
    auto response = ToolResult({}, std::string(message), true);
    Answer(call_id, "failed", std::move(*response.FindDict("result")));
  }
}

void AgentSession::Answer(const std::string& call_id,
                          std::string_view state,
                          base::DictValue result) {
  auto node = running_.extract(call_id);
  if (node.empty()) {
    return;
  }
  auto& call = node.mapped();
  if (!call.entry.empty()) {
    ToolActivity(call, state);
  }
  CleanUp(node.key(), call.tool);
  ReleaseTabLater();
  ScheduleNextCall();
  std::move(call.reply)
      .Run(Envelope(call.request_id).Set("result", std::move(result)));
}

void AgentSession::CleanUp(std::string_view call_id, std::string_view tool) {
  if (handed_off_ && handoff_call_ == call_id && !stopped_) {
    EndHandoff();  // Nobody waits for the user any more.
  }
  if (research_batch_ && research_batch_->call_id == call_id) {
    research_batch_.reset();
  } else if (tool == "show" || tool == "html_render") {
    picture_loads_.clear();
    picture_output_.clear();
    pictures_ready_.Reset();
  }
  if ((tool == "html_render" || tool == "html_preview") && chat_card_) {
    chat_card_->CancelPreview();
  } else if (tool == "krypton_search_history") {
    history_query_.TryCancelAll();
  } else if (tool == "capture_page") {
    capture_activity_.RunAndReset();
    capture_timeout_.Stop();
  } else if (tool == "file_upload") {
    DisarmAgentFilePicker(gated_contents_.get());
  }
}

}  // namespace krypton_agent
