#include "chrome/browser/krypton_agent/agent_session_internal.h"

#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/logging.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/bind_post_task.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "base/unguessable_token.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/krypton_agent/chat/chat_card.h"
#include "chrome/browser/krypton_agent/helper_protocol.h"
#include "chrome/browser/krypton_agent/history_maintenance.h"
#include "chrome/browser/krypton_agent/history_prefs.h"
#include "chrome/browser/krypton_agent/history_space.h"
#include "chrome/browser/krypton_agent/sidecar_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/krypton_ui/workspace_session.h"
#include "components/os_crypt/async/browser/os_crypt_async.h"
#include "components/os_crypt/async/common/encryptor.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/storage_partition.h"
#include "content/public/browser/web_contents.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"

namespace krypton_agent {

namespace session {

std::string_view Field(const base::DictValue& data, std::string_view key) {
  const auto* value = data.FindString(key);
  return value ? std::string_view(*value) : std::string_view();
}

bool PromptFits(std::string_view text) {
  // A UTF-8 byte encodes at most one UTF-16 code unit.
  return text.size() <= kMaxPromptChars ||
         base::UTF8ToUTF16(text).size() <= kMaxPromptChars;
}

namespace {

std::optional<base::DictValue> ReasoningParams(ChatMessage& message) {
  if (message.reasoning.empty()) {
    return std::nullopt;
  }
  return base::DictValue()
      .Set("option", std::move(message.reasoning_option))
      .Set("value", std::move(message.reasoning));
}

}  // namespace

}  // namespace session

using session::Field;
using session::ReasoningParams;

namespace {

constexpr std::string_view kStartFailed = "The AI component did not start.";

// The browser's requests to the component, in the order they are sent.
constexpr std::string_view kHelloRequest = "b-1";
constexpr std::string_view kStartRequest = "b-2";

std::string_view VisualAnswersName(VisualAnswers choice) {
  switch (choice) {
    case VisualAnswers::kAutomatic:
      return "automatic";
    case VisualAnswers::kOnRequest:
      return "on_request";
    case VisualAnswers::kOff:
      return "off";
  }
}

// A rejected tool connection shows nowhere else.
void LogRelayDecision(ToolPipe::ClientDecision decision) {
  const auto name = [decision] {
    switch (decision) {
      case ToolPipe::ClientDecision::kAccepted:
        return "accepted";
      case ToolPipe::ClientDecision::kWrongAppContainerSid:
        return "rejected, another sandbox";
      case ToolPipe::ClientDecision::kWrongImage:
        return "rejected, another program";
      case ToolPipe::ClientDecision::kFailedSignatureCheck:
        return "rejected, the signature check failed";
      case ToolPipe::ClientDecision::kBadToken:
        return "rejected, wrong token";
    }
  }();
  LOG(WARNING) << "Krypton Agent tool connection: " << name;
}

}  // namespace

void AgentSession::StartProduction(SessionOptions&& options,
                                   SessionEvent events) {
  options_.emplace(std::move(options));
  events_ = std::move(events);
  profile_path_ = profile().GetPath();
  auto* active = window()->GetActiveTabInterface();
  auto* page = active ? active->GetContents() : nullptr;
  auto catalog =
      page ? krypton_ui::WorkspaceCatalogForTab(page) : std::string();
  if (catalog.empty()) {
    catalog = profile_path_.BaseName().AsUTF8Unsafe();
  }
  space_id_ =
      HistorySpaceKey(catalog, page ? krypton_ui::WorkspaceForTab(page) : 0);
  auto on_link = base::BindRepeating(&AgentSession::ReviewChatLink,
                                     weak_factory_.GetWeakPtr());
  if (options_->thread.card) {
    chat_card_ = std::move(options_->thread.card);
    chat_card_->SetLinkHandler(std::move(on_link));
    chat_sequence_ = options_->thread.sequence;
    prompt_shown_ = !options_->message.text.empty();
  } else {
    chat_card_ = ChatCard::Create(profile(), std::move(on_link));
  }
  if (options_->message.suggested) {
    gate_.FlagPageInstructions();
  }
  if (chat_card_ && options_->suggest_prompt) {
    chat_card_->SetPromptSuggestionHandler(base::BindRepeating(
        &AgentSession::SuggestPrompt, weak_factory_.GetWeakPtr()));
  }
  component_.Ensure(
      profile()
          .GetDefaultStoragePartition()
          ->GetURLLoaderFactoryForBrowserProcess(),
      base::BindOnce(&AgentSession::OnComponent, weak_factory_.GetWeakPtr()));
}

bool AgentSession::SendMessage(ChatMessage message) {
  if (!session_ready_ || !IsRunning() || message.text.empty() ||
      !session::PromptFits(message.text)) {
    return false;
  }
  if (message.suggested) {
    gate_.FlagPageInstructions();
  }
  ResetIdleTimer();
  RecordHistoryActivity();
  auto params = base::DictValue()
                    .Set("session_id", session_id_)
                    .Set("turn_id", NextTurn())
                    .Set("user_message", ProviderText(message));
  if (!message.model.empty()) {
    params.Set("model", std::move(message.model));
  }
  if (auto reasoning = ReasoningParams(message)) {
    params.Set("reasoning", std::move(*reasoning));
  }
  if (!SendSidecar("session.send", std::move(params))) {
    return false;
  }
  AddChatPrompt(message.text);
  sources_.StartTurn();
  return true;
}

void AgentSession::OpenToolPipe() {
  auto handler = base::BindRepeating(&AgentSession::HandleMessage,
                                     weak_factory_.GetWeakPtr());
  if (options_) {
    const auto* pin = PinnedAgentComponent();
    if (!pin || !sandbox_) {
      Fail(kStartFailed);
      return;
    }
    const bool unsandboxed =
        pin->unsigned_development && options_->unsandboxed_development_provider;
    pipe_ = ToolPipe::StartVerified(
        std::move(handler), component_path_, *pin,
        unsandboxed || !sandbox_->sid
            ? std::nullopt
            : std::make_optional(sandbox_->sid->Clone()),
        base::BindOnce(&AgentSession::OnEndpoint, weak_factory_.GetWeakPtr()),
        pin->unsigned_development ? base::BindRepeating(&LogRelayDecision)
                                  : ToolPipe::ReportDecision(),
        sandbox_->isolation == ProviderIsolation::kJob);
  } else {
    pipe_ = ToolPipe::Start(std::move(handler));
  }
  if (!pipe_) {
    Fail(kStartFailed);
    return;
  }
  ResetIdleTimer();
}

void AgentSession::OnComponent(
    base::expected<base::FilePath, AgentComponent::Error> result) {
  if (!result || !IsProductionAgentEnabled() || !IsRunning()) {
    Fail("The verified AI component is unavailable.");
    return;
  }
  component_path_ = std::move(*result);
  auto* os_crypt = g_browser_process->os_crypt_async();
  if (!os_crypt) {
    Fail(kStartFailed);
    return;
  }
  os_crypt->GetInstance(base::BindOnce(&AgentSession::OnHistoryEncryptor,
                                       weak_factory_.GetWeakPtr()));
}

void AgentSession::OnHistoryEncryptor(
    scoped_refptr<os_crypt_async::Encryptor> encryptor) {
  if (!IsProductionAgentEnabled() || !IsRunning()) {
    Fail(kStartFailed);
    return;
  }
  const bool resume = !options_->resume_session_id.empty();
  session_id_ = resume ? options_->resume_session_id
                       : base::UnguessableToken::Create().ToString();
  const bool scheduled = HistoryTaskRunner()->PostTaskAndReplyWithResult(
      FROM_HERE,
      base::BindOnce(
          resume ? &ResumeHistorySession : &CreateHistorySession, profile_path_,
          std::move(encryptor),
          NewHistorySession{
              session_id_, options_->provider,
              resume ? options_->resume_model : options_->message.model,
              space_id_, options_->message.text, options_->temporary}),
      base::BindOnce(&AgentSession::OnHistoryCreated,
                     weak_factory_.GetWeakPtr()));
  if (!scheduled) {
    Fail(kStartFailed);
  }
}

void AgentSession::OnHistoryCreated(std::optional<HistoryContext> context) {
  if (!context || !IsProductionAgentEnabled() || !IsRunning()) {
    Fail("The browser could not save the session key.");
    return;
  }
  history_context_ = std::move(context);
  if (!options_->temporary) {
    chat_writer_ = base::SequenceBound<ChatWriter>(
        HistoryTaskRunner(), profile_path_, session_id_,
        std::move(history_context_->chat_key));
  }
  if (options_->resume_session_id.empty()) {
    AddChatPrompt(options_->message.text);
  }
  Emit(base::DictValue()
           .Set("event", "session.identity")
           .Set("data", base::DictValue().Set("session_id", session_id_)));
  if (history_context_->instruction_like) {
    gate_.FlagPageInstructions();
    careful_saved_ = true;
  }
  RescheduleHistoryMaintenance(profile_path_);
  if (!base::ThreadPool::PostTaskAndReplyWithResult(
          FROM_HERE, {base::MayBlock()},
          base::BindOnce(&PrepareProviderSandbox, options_->approved_program,
                         history_context_->profile_token, options_->provider,
                         options_->isolation, nullptr),
          base::BindOnce(&AgentSession::OnSandbox,
                         weak_factory_.GetWeakPtr()))) {
    Fail(kStartFailed);
  }
}

void AgentSession::OnSandbox(std::optional<ProviderSandbox> sandbox) {
  if (!sandbox || !IsProductionAgentEnabled() || !IsRunning()) {
    Fail("The selected provider sandbox is unavailable.");
    return;
  }
  sandbox_ = std::move(sandbox);
  OpenToolPipe();
}

void AgentSession::OnEndpoint(ToolPipe::Endpoint endpoint) {
  const auto* pin = PinnedAgentComponent();
  if (endpoint.name.empty() || !IsProductionAgentEnabled() || !IsRunning() ||
      !pin || !sandbox_) {
    Fail(kStartFailed);
    return;
  }
  endpoint_ = std::move(endpoint);
  sidecar_ = SidecarProcess::Start(
      component_path_, *pin, std::move(*sandbox_),
      base::BindRepeating(&AgentSession::OnSidecarMessage,
                          weak_factory_.GetWeakPtr()),
      base::BindOnce(&AgentSession::Fail, weak_factory_.GetWeakPtr(),
                     "The AI component stopped unexpectedly."),
      base::BindOnce(&AgentSession::OnSidecarReady,
                     weak_factory_.GetWeakPtr()));
  sandbox_.reset();
  if (!sidecar_) {
    Fail(kStartFailed);
  }
}

bool AgentSession::SendSidecar(std::string_view method,
                               base::DictValue params) {
  if (!sidecar_) {
    return false;
  }
  const auto id = base::StrCat({"b-", base::NumberToString(++message_id_)});
  return sidecar_->Send(HelperRequest(id, method, std::move(params)));
}

std::string AgentSession::NextTurn() {
  return base::StrCat({"turn-", base::NumberToString(++turn_)});
}

void AgentSession::OnSidecarReady(base::DictValue authorization) {
  const auto* pin = PinnedAgentComponent();
  launch_authorization_ = std::move(authorization);
  if (!pin || !history_context_ || !IsRunning() ||
      !SendSidecar(
          "hello",
          base::DictValue()
              .Set("protocol_version", kHelperProtocol)
              .Set("profile_token", history_context_->profile_token)
              .Set("credentials",
                   base::DictValue().Set(
                       "key", std::move(history_context_->credential_key)))
              // Testing mode: the locally pinned component keeps a session
              // log of its traffic in the agent folder.
              .Set("diagnostics", pin->unsigned_development))) {
    Fail(kStartFailed);
    return;
  }
  handshake_.Start(FROM_HERE, base::Seconds(15),
                   base::BindOnce(&AgentSession::Fail,
                                  weak_factory_.GetWeakPtr(), kStartFailed));
}

void AgentSession::OnSidecarMessage(base::DictValue message) {
  if (!IsRunning() || !IsProductionAgentEnabled()) {
    Stop();
    return;
  }
  const auto type = Field(message, "type");
  if (type == "event") {
    if (session_ready_) {
      OnSessionEvent(std::move(message));
    }
    return;
  }
  const auto id = Field(message, "id");
  const auto* result = message.FindDict("result");
  if (!hello_ && id == kHelloRequest) {
    OnWelcome(result);
  } else if (hello_ && !session_ready_ && id == kStartRequest) {
    if (!result) {
      const auto* error = message.FindDict("error");
      const auto reason = error ? Field(*error, "message") : std::string_view();
      Fail(reason.empty() ? kStartFailed : reason);
      return;
    }
    session_ready_ = true;
    handshake_.Stop();
    OnSessionReady();
  } else if (session_ready_ && message.FindDict("error")) {
    // Only a message can be refused now.
    AddChatNotice(Field(*message.FindDict("error"), "message"));
    Notify("session.state", "idle");
  }
}

void AgentSession::OnWelcome(const base::DictValue* result) {
  const auto* pin = PinnedAgentComponent();
  if (!pin || !result || !history_context_ ||
      !IsHelperWelcome(*result, pin->version)) {
    Fail("The AI component protocol did not match.");
    return;
  }
  hello_ = true;
  base::ListValue tools;
  for (const auto& item : AvailableTools()) {
    if (const auto* name = item.GetDict().FindString("name")) {
      tools.Append(*name);
    }
  }
  const bool resume = !options_->resume_session_id.empty();
  auto& first = options_->message;
  auto params =
      base::DictValue()
          .Set("session_id", session_id_)
          .Set("provider", options_->provider)
          .Set("model", resume ? options_->resume_model : first.model)
          .Set("launch_authorization", std::move(launch_authorization_))
          .Set("relay",
               base::DictValue()
                   .Set("program", component_path_.AsUTF8Unsafe())
                   .Set("pipe", endpoint_.name)
                   .Set("token_file", endpoint_.token_file.AsUTF8Unsafe()))
          .Set("tools", std::move(tools))
          .Set("visual_answers", VisualAnswersName(options_->visual_answers))
          .Set("picture_numbers", CanCall("show"))
          .Set("options",
               base::DictValue().Set("citation_instructions",
                                     "Cite claims with the source IDs from "
                                     "page readings, for example [S3]."));
  // A saved chat opens as it was. Its next message follows once it is ready.
  if (resume) {
    auto& saved = history_context_->provider_session;
    params.Set("provider_session_id", std::move(saved.session));
    params.Set("native_thread_id", std::move(saved.thread));
  } else {
    if (auto reasoning = ReasoningParams(first)) {
      params.Set("reasoning", std::move(*reasoning));
    }
    params.Set("turn_id", NextTurn());
    params.Set("prompt", ProviderText(first));
    params.Set("save_provider_session", true);
    // Only the user's own words name the chat.
    params.Set("title_from", first.text);
    params.Set("suggest_hand_over",
               options_->suggest_hand_over && !first.suggested);
  }
  history_context_.reset();
  if (!SendSidecar(resume ? "session.resume" : "session.start",
                   std::move(params))) {
    Fail(kStartFailed);
    return;
  }
  // The provider's program starts now, which takes a while on a cold disk.
  handshake_.Start(
      FROM_HERE, base::Seconds(60),
      base::BindOnce(&AgentSession::Fail, weak_factory_.GetWeakPtr(),
                     "The AI provider took too long to start."));
}

void AgentSession::OnSessionEvent(base::DictValue message) {
  const auto event = Field(message, "event");
  const auto* data = message.FindDict("data");
  if (!data || Field(*data, "session_id") != session_id_) {
    return;
  }
  ResetIdleTimer();  // A long answer isn't idle.
  if (event == "session.recoverable") {
    RecordHistoryActivity(
        ProviderSessionRef{std::string(Field(*data, "provider_session_id")),
                           std::string(Field(*data, "native_thread_id"))});
    Notify("session.recoverable", "This session can be reopened.");
    return;
  }
  if (event == "session.title") {
    NameChat(std::string(Field(*data, "title")));
    return;
  }
  if (event == "session.hand_over") {
    // Only an offer: nothing starts before the user agreed on the card.
    if (options_->suggest_hand_over) {
      events_.Run(std::move(message));
    }
    return;
  }
  if (event == "session.item") {
    AddChatItem(*data);
    return;
  }
  if (event == "session.delta") {
    ExtendChatReply(Field(*data, "text"));
  } else if (event == "session.error") {
    AddChatNotice(Field(*data, "message"));
  } else if (event == "session.state") {
    if (chat_card_) {
      chat_card_->SetWorking(Field(*data, "state") == "running");
    }
  } else if (event == "session.done") {
    FailQueuedCalls("The answer ended before this tool could run.");
    FinishChatReply();
    RecordHistoryActivity();
    if (chat_card_) {
      chat_card_->SetWorking(false);
    }
  } else {
    return;
  }
  events_.Run(std::move(message));
}

void AgentSession::OnSessionReady() {
  if (!options_->resume_session_id.empty()) {
    auto first = std::move(options_->message);
    if (first.text.empty()) {
      Notify("session.state", "idle");
      return;
    }
    if (!SendMessage(std::move(first))) {
      Fail("The message could not be sent.");
      return;
    }
  }
  if (chat_card_) {
    chat_card_->SetWorking(true);
  }
  Notify("session.state", "running");
}

void AgentSession::Emit(base::DictValue message) {
  if (events_) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(events_, std::move(message)));
  }
}

void AgentSession::Notify(std::string_view event, std::string_view text) {
  Emit(base::DictValue()
           .Set("v", 1)
           .Set("type", "event")
           .Set("event", event)
           .Set("data", base::DictValue().Set("message", text)));
}

void AgentSession::Fail(std::string_view reason) {
  Notify("session.error", reason);
  Stop();
}

}  // namespace krypton_agent
