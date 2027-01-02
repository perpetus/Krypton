// Copyright 2027 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/agent_chat.h"

#include <algorithm>
#include <tuple>
#include <utility>

#include "base/functional/bind.h"
#include "base/numerics/safe_conversions.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "build/build_config.h"
#include "chrome/browser/krypton_agent/agent_session.h"
#include "chrome/browser/krypton_agent/chat/chat_card.h"
#include "chrome/browser/krypton_agent/choice_prefs.h"
#include "chrome/browser/krypton_agent/history_prefs.h"
#include "chrome/browser/krypton_agent/suggested_prompt.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/krypton_ui/agent_provider_record.h"
#include "chrome/browser/ui/krypton_ui/agent_providers.h"
#include "chrome/browser/ui/krypton_ui/agent_records.h"
#include "chrome/browser/ui/krypton_ui/agent_saved_chats.h"
#include "chrome/browser/ui/krypton_ui/browser_plugins.h"
#include "chrome/browser/ui/krypton_ui/start_page.h"
#include "chrome/common/webui_url_constants.h"
#include "components/prefs/pref_service.h"
#include "ui/base/page_transition_types.h"
#include "url/gurl.h"

namespace krypton_ui {

using krypton_agent::ChatCard;
using krypton_agent::ChatMessage;
using krypton_agent::ContextTab;
using records::Text;

namespace {

constexpr std::string_view kUnavailable = "The AI component is unavailable.";
constexpr std::string_view kNotStarted = "The chat could not start. Try again.";
constexpr std::string_view kPageLeftOut =
    "The page changed or can't be shared, so the question went without it.";
constexpr std::string_view kStartsAnew =
    "This starts a new conversation. The model doesn't know what was said "
    "before.";

// The most that the next question takes along from the ones that no provider
// got.
constexpr size_t kMaxUnsentBytes = 100000;
constexpr size_t kMaxTitleBytes = 128;
constexpr size_t kMaxTaskBytes = 20000;

std::string TitleFor(std::string_view question) {
  // The spaces that go may make room for more words.
  std::string title = base::CollapseWhitespaceASCII(
      base::TruncateUTF8ToByteSize(question, 4 * kMaxTitleBytes),
      /*trim_sequences_with_line_breaks=*/false);
  return std::string(base::TruncateUTF8ToByteSize(title, kMaxTitleBytes));
}

}  // namespace

AgentChat::Shown::Shown() = default;
AgentChat::Shown::Shown(Shown&&) = default;
AgentChat::Shown& AgentChat::Shown::operator=(Shown&&) = default;
AgentChat::Shown::~Shown() = default;

AgentChat::AgentChat(BrowserWindowInterface& window,
                     AgentUi& ui,
                     AgentProviders& providers,
                     AgentSavedChats& saved,
                     BrowserPlugins& plugins,
                     Delegate& delegate)
    : window_(window),
      ui_(ui),
      providers_(providers),
      saved_(saved),
      plugins_(plugins),
      delegate_(delegate),
      requests_(*window.GetProfile(), ui, *this, AgentRequests::Of::kChat),
      activity_(ui),
      tab_(window,
           base::BindRepeating(&AgentChat::OnTabLost, base::Unretained(this))),
      transcript_(*window.GetProfile()) {}

AgentChat::~AgentChat() {
  weak_factory_.InvalidateWeakPtrs();
  SetBounds({});
  Reset();
}

Profile& AgentChat::profile() const {
  return *window_->GetProfile();
}

void AgentChat::Ask(AgentQuestion question, bool in_new_tab) {
  AttachPage(question);
  Reset();
  if (in_new_tab) {
    OpenStartPage();
  }
  shown_.id = saved_->NewId();
  shown_.title = TitleFor(question.message.text);
  Place();
  Begin(std::move(question));
}

bool AgentChat::Send(AgentQuestion question) {
  if (!shown_.id || busy() || question.message.text.empty()) {
    return false;
  }
  if (!question.provider) {
    question.provider = provider();
  }
  if (krypton_agent::HasRunningAgentSession(*window_)) {
    const auto* provider = providers_->Find(question.provider);
    if (provider && Text(*provider, "instance_id") == shown_.provider) {
      AttachPage(question);
      shown_.notice =
          question.page_left_out ? kPageLeftOut : std::string_view();
      auto& message = question.message;
      std::tie(message.reasoning_option, message.reasoning) =
          provider::ReasoningChoice(*provider, message.model,
                                    question.reasoning);
      const std::string model = message.model;
      RememberTask(message);
      if (krypton_agent::SendAgentMessage(*window_, std::move(message))) {
        if (!model.empty()) {
          shown_.model = model;
        }
        shown_.error.clear();
        shown_.status = KR_AGENT_RUNNING;
        delegate_->OnChatChanged();
        return true;
      }
    }
    EndSession();
  }
  Begin(std::move(question));
  return true;
}

bool AgentChat::Resume(KrAgentRecordId id, AgentQuestion question) {
  if ((shown_.id != id && !Open(id)) || busy()) {
    return false;
  }
  if (!question.provider) {
    question.provider = provider();
  }
  if (question.message.model.empty()) {
    question.message.model = shown_.model;
  }
  Begin(std::move(question));
  return true;
}

bool AgentChat::Open(KrAgentRecordId id) {
  const auto* record = saved_->Find(id);
  if (!record) {
    return false;
  }
  if (id != shown_.id) {
    Shown chat;
    chat.id = id;
    chat.session = Text(*record, "session_id");
    chat.provider = Text(*record, "provider");
    chat.first_model = Text(*record, "model");
    chat.model = chat.first_model;
    chat.title = Text(*record, "title");
    chat.recoverable = !Text(*record, "native_thread_id").empty();
    chat.saved = chat.began = chat.listed = true;
    Reset();
    shown_ = std::move(chat);
    MakeCard();
    if (!thread_.card ||
        !transcript_.Open(shown_.session, *thread_.card,
                          base::BindOnce(&AgentChat::OnTranscript,
                                         weak_factory_.GetWeakPtr()))) {
      OnTranscript(AgentTranscript::Result::kUnreadable, 0);
    }
  }
  Place();
  delegate_->OnChatChanged();
  return true;
}

bool AgentChat::Stop() {
  if (!pending_) {
    return krypton_agent::StopAgentTurn(*window_);
  }
  pending_.reset();
  if (thread_.card) {
    thread_.card->SetWorking(false);
  }
  shown_.status = KR_AGENT_STOPPED;
  delegate_->OnChatChanged();
  return true;
}

void AgentChat::Close() {
  auto* tab = tab_.Get();
  Reset();
  tab_.Set(tab);
  delegate_->OnChatChanged();
}

void AgentChat::Reset() {
  ++generation_;
  transcript_.Cancel();
  pending_.reset();
  requests_.Clear();
  activity_.Clear();
  krypton_agent::CloseAgentChat(*window_);
  thread_ = {};
  if (shown_.temporary && !shown_.session.empty()) {
    saved_->Forget(shown_.session);
  }
  shown_ = {};
  saved_->SetActive({});
  context_tab_ = tabs::TabHandle::Null();
  home_ = tabs::TabHandle::Null();
  tab_.Set(nullptr);
}

void AgentChat::FillTab(bool fill) {
  if (fill) {
    OpenStartPage();
    Place();
  } else {
    tab_.Set(nullptr);
  }
  delegate_->OnChatChanged();
}

void AgentChat::OpenStartPage() {
  auto* tab = window_->GetActiveTabInterface();
  if (!tab || !ShowsStartPage(*tab->GetContents())) {
    chrome::AddSelectedTabWithURL(&*window_, GURL(chrome::kChromeUINewTabURL),
                                  ui::PAGE_TRANSITION_AUTO_TOPLEVEL);
  }
}

void AgentChat::Place() {
  if (!ui_->has_bar_chat()) {
    return;
  }
  tab_.Set(window_->GetActiveTabInterface());
  if (!tab_.Get() && !ui_->visible()) {
    ui_->Show(/*focus=*/true);
  }
}

bool AgentChat::Attach(KrTabId tab) {
  const tabs::TabHandle handle(base::saturated_cast<int>(tab));
  auto* page = tab ? handle.Get() : nullptr;
  if (busy() || (tab && (!page || !ContextTab::Capture(*page, *window_)))) {
    return false;
  }
  context_tab_ = page ? handle : tabs::TabHandle::Null();
  return true;
}

void AgentChat::AttachPage(AgentQuestion& question) {
  const auto handle = std::exchange(context_tab_, tabs::TabHandle::Null());
  auto& tabs = question.message.context_tabs;
  if (handle == tabs::TabHandle::Null() || !tabs.empty()) {
    return;
  }
  auto* tab = handle.Get();
  if (auto context = tab ? ContextTab::Capture(*tab, *window_) : std::nullopt) {
    tabs.push_back(std::move(*context));
  } else {
    question.page_left_out = true;
  }
}

void AgentChat::Begin(AgentQuestion question) {
  auto& message = question.message;
  shown_.saved = false;
  shown_.error.clear();
  AttachPage(question);
  shown_.notice = question.page_left_out ? kPageLeftOut : std::string_view();
  if (message.model.empty()) {
    message.model = shown_.model;
  } else {
    shown_.model = message.model;
  }
  if (!message.text.empty()) {
    if (shown_.unsent.size() + message.text.size() > kMaxUnsentBytes) {
      shown_.unsent.clear();
    }
    base::StrAppend(&shown_.unsent,
                    {shown_.unsent.empty() ? "" : "\n\n", message.text});
  }
  RememberTask(message);
  shown_.status = KR_AGENT_STARTING;
  pending_.emplace(std::move(question));
  ShowPending();
  delegate_->OnChatChanged();
  Continue();
}

void AgentChat::RememberTask(const ChatMessage& message) {
  if (!message.suggested && !message.text.empty() &&
      shown_.asked.size() + message.text.size() <= kMaxTaskBytes) {
    base::StrAppend(&shown_.asked,
                    {shown_.asked.empty() ? "" : "\n\n", message.text});
  }
  for (const auto& context : message.context_tabs) {
    if (!std::ranges::contains(shown_.tabs, context.tab, &ContextTab::tab)) {
      shown_.tabs.push_back(context);
    }
  }
}

ChatMessage AgentChat::TaskSoFar() const {
  ChatMessage task;
  task.text = shown_.asked;
  for (const auto& context : shown_.tabs) {
    // The tab can be gone, or show something else by now.
    auto* tab = context.tab.Get();
    if (auto now = tab ? ContextTab::Capture(*tab, *window_) : std::nullopt) {
      task.context_tabs.push_back(std::move(*now));
    }
  }
  return task;
}

void AgentChat::HandedOver(std::string_view program) {
  if (!shown_.id) {
    return;
  }
  Stop();
  shown_.notice =
      base::StrCat({program, " goes on with this in its own window."});
  delegate_->OnChatChanged();
}

void AgentChat::ShowPending() {
  // The question belongs below what is still on its way.
  if (!pending_ || pending_->shown || transcript_.busy()) {
    return;
  }
  pending_->shown = true;
  if (!thread_.card) {
    MakeCard();
  }
  const auto& text = pending_->question.message.text;
  if (!thread_.card || text.empty()) {
    return;
  }
  const auto id =
      base::StrCat({"user-", base::NumberToString(++thread_.sequence)});
  thread_.card->Append(id, text);
  thread_.card->Finish(id);
  thread_.card->SetWorking(true);
}

void AgentChat::Continue() {
  if (!pending_ || transcript_.busy()) {
    return;
  }
  if (!providers_->listed()) {
    if (!providers_->Prepare()) {
      Fail(kUnavailable);
    }
    return;
  }
  auto question = std::move(pending_->question);
  pending_.reset();
  if (const auto reason = Start(std::move(question)); !reason.empty()) {
    Fail(reason);
  }
}

std::string_view AgentChat::Start(AgentQuestion question) {
  const auto* provider = providers_->Find(question.provider);
  if (!provider) {
    return "This provider is no longer available.";
  }
  if (const auto problem = providers_->ProblemWith(*provider);
      !problem.empty()) {
    return problem;
  }
  auto launch = provider::LaunchRequest(*provider);
  const auto instance = Text(*provider, "instance_id");
  const bool resumes = shown_.recoverable && shown_.provider == instance;
  auto& message = question.message;
  if (!launch || (message.text.empty() && !resumes)) {
    return kNotStarted;
  }
  if (!message.text.empty()) {
    // The transcript shows all of it, so the provider has to know it too.
    message.text = shown_.unsent;
  }
  std::tie(message.reasoning_option, message.reasoning) =
      provider::ReasoningChoice(*provider, message.model, question.reasoning);
  if (!resumes && !shown_.session.empty()) {
    if (shown_.began) {
      AddNotice(kStartsAnew);
    }
    if (!shown_.began || shown_.temporary) {
      saved_->Forget(shown_.session);
    }
    shown_.id = saved_->NewId();
    shown_.session.clear();
    shown_.began = shown_.listed = shown_.recoverable = false;
  }

  const auto& prefs = *profile().GetPrefs();
  const auto allows = [&question](uint32_t flag) {
    return !question.allowed || (*question.allowed & flag) != 0;
  };
  const auto mode = Text(*provider, "sandbox_mode");
  krypton_agent::SessionOptions options;
  options.provider = instance;
  options.temporary = !prefs.GetBoolean(krypton_agent::kHistoryEnabled);
  options.visual_answers = krypton_agent::GetVisualAnswers(prefs);
  options.suggest_hand_over =
      BUILDFLAG(IS_WIN) && prefs.GetBoolean(krypton_agent::kSuggestHandOver);
  options.allow_actions = allows(KR_AGENT_START_ALLOW_ACTIONS);
  options.allow_research = allows(KR_AGENT_START_ALLOW_RESEARCH);
  options.allow_tab_list = allows(KR_AGENT_START_ALLOW_TAB_LIST);
  options.allow_organize = allows(KR_AGENT_START_ALLOW_ORGANIZE);
  options.allow_history = allows(KR_AGENT_START_ALLOW_HISTORY);
  options.approved_program = std::move(launch->program);
  options.isolation = launch->isolation;
  options.unsandboxed_development_provider =
      mode == "none" ||
      (mode.empty() && Text(*provider, "sandbox") == "not_sandboxed");
  options.restricted_provider = !provider::IsBrowserOnly(*provider);
  options.provider_web_access = provider::HasWebAccess(*provider);
  if (resumes) {
    options.resume_session_id = shown_.session;
    options.resume_model = shown_.first_model;
  }
  options.message = std::move(message);
  options.thread = std::move(thread_);

  const unsigned generation = ++generation_;
  const auto weak = weak_factory_.GetWeakPtr();
  options.review = base::BindRepeating(&AgentChat::OnReview, weak, generation);
  options.handoff =
      base::BindRepeating(&AgentChat::OnHandoff, weak, generation);
  options.review_sign_in =
      base::BindRepeating(&AgentChat::OnReviewSignIn, weak, generation);
  options.suggest_prompt =
      base::BindRepeating(&AgentChat::OnPromptSuggested, weak);
  if (plugins_->can_write()) {
    // The chat ends before the window does, and the plugins after both.
    options.describe_plugins = base::BindRepeating(
        &BrowserPlugins::Describe, base::Unretained(&*plugins_));
    options.write_plugin = base::BindRepeating(&BrowserPlugins::Write,
                                               base::Unretained(&*plugins_));
  }

  shown_.provider = instance;
  if (!resumes) {
    shown_.first_model = options.message.model;
    shown_.temporary = options.temporary;
  }
  if (!krypton_agent::StartAgentSession(
          *window_, std::move(options),
          base::BindRepeating(&AgentChat::OnEvent, weak, generation))) {
    thread_ = std::move(options.thread);
    return kNotStarted;
  }
  const auto* tab = tab_.Get() ? tab_.Get() : window_->GetActiveTabInterface();
  home_ = tab ? tab->GetHandle() : tabs::TabHandle::Null();
  krypton_agent::SetAgentChatLook(*window_, look_);
  krypton_agent::SetAgentChatBounds(*window_, bounds_);
  delegate_->OnChatChanged();
  return {};
}

void AgentChat::Fail(std::string_view reason) {
  pending_.reset();
  if (thread_.card) {
    thread_.card->SetWorking(false);
  }
  shown_.status = KR_AGENT_FAILED;
  shown_.error = reason;
  delegate_->OnChatChanged();
}

void AgentChat::EndSession() {
  // What it still reports is about an answer that nobody waits for.
  ++generation_;
  requests_.Clear();
  krypton_agent::StopAgentTurn(*window_);
  TakeThread();
}

void AgentChat::TakeThread() {
  if (krypton_agent::HasRunningAgentSession(*window_)) {
    return;
  }
  thread_ = krypton_agent::TakeAgentChat(*window_);
  if (thread_.card) {
    HandleCard();
  }
  saved_->SetActive({});
}

void AgentChat::MakeCard() {
  thread_ = krypton_agent::ChatThread(ChatCard::Create(profile(), {}), 0);
  if (thread_.card) {
    HandleCard();
    thread_.card->SetLook(look_);
    krypton_agent::PlaceAgentChatCard(*thread_.card, *window_, bounds_);
  }
}

void AgentChat::HandleCard() {
  thread_.card->SetLinkHandler(
      base::BindRepeating(&AgentChat::OnLink, weak_factory_.GetWeakPtr()));
  thread_.card->SetPromptSuggestionHandler(base::BindRepeating(
      [](base::WeakPtr<AgentChat> self, std::string text) {
        if (self) {
          self->OnPromptSuggested(krypton_agent::CleanSuggestedPrompt(text));
        }
      },
      weak_factory_.GetWeakPtr()));
}

void AgentChat::AddNotice(std::string_view text) {
  if (thread_.card) {
    const auto id =
        base::StrCat({"notice-", base::NumberToString(++thread_.sequence)});
    thread_.card->Append(id, text);
    thread_.card->Finish(id);
  }
}

void AgentChat::OnProvidersListed(bool listed) {
  if (listed) {
    Continue();
  } else if (pending_ && !transcript_.busy()) {
    Fail(kUnavailable);
  }
}

void AgentChat::OnSavedChatsChanged() {
  if (shown_.session.empty()) {
    return;
  }
  if (const auto* record = saved_->Find(shown_.id)) {
    shown_.listed = true;
    shown_.recoverable |= !Text(*record, "native_thread_id").empty();
    if (const auto title = Text(*record, "title"); shown_.title != title) {
      shown_.title = title;
      tab_.TitleChanged();
    }
  } else if (shown_.listed && !pending_ &&
             !krypton_agent::HasRunningAgentSession(*window_)) {
    // The user deleted it, or its time was over.
    Close();
  }
}

void AgentChat::Publish() {
  activity_.Publish();
  requests_.Publish();
}

void AgentChat::SetBounds(const gfx::Rect& bounds) {
  bounds_ = bounds;
  if (thread_.card) {
    krypton_agent::PlaceAgentChatCard(*thread_.card, *window_, bounds_);
  } else {
    krypton_agent::SetAgentChatBounds(*window_, bounds_);
  }
}

void AgentChat::SetLook(const krypton_agent::ChatLook& look) {
  if (look_ == look) {
    return;
  }
  look_ = look;
  if (thread_.card) {
    thread_.card->SetLook(look_);
  } else {
    krypton_agent::SetAgentChatLook(*window_, look_);
  }
}

uint32_t AgentChat::status() const {
  const bool working =
      shown_.status == KR_AGENT_STARTING || shown_.status == KR_AGENT_RUNNING;
  return working && !requests_.empty() ? KR_AGENT_WAITING : shown_.status;
}

bool AgentChat::busy() const {
  return shown_.status == KR_AGENT_STARTING ||
         shown_.status == KR_AGENT_RUNNING || shown_.status == KR_AGENT_WAITING;
}

KrAgentProviderId AgentChat::provider() const {
  return providers_->KnownId(shown_.provider);
}

bool AgentChat::has_transcript() const {
  return thread_.card || krypton_agent::HasAgentChat(*window_);
}

KrTabId AgentChat::context_tab() const {
  const auto* tab = context_tab_.Get();
  return tab && tab->GetBrowserWindowInterface() == &*window_
             ? static_cast<KrTabId>(context_tab_.raw_value())
             : 0;
}

void AgentChat::OnRequestsChanged() {
  delegate_->OnChatChanged();
}

void AgentChat::OnHandoffDeclined() {
  krypton_agent::StopAgentTurn(*window_);
}

void AgentChat::OnEvent(unsigned generation, base::DictValue event) {
  const auto* data = event.FindDict("data");
  if (generation != generation_ || !data) {
    return;
  }
  const auto name = Text(event, "event");
  const auto message = Text(*data, "message");
  if (name == "browser.tool_activity") {
    activity_.Record(*data);
    return;
  }
  if (name == "session.identity") {
    shown_.session = Text(*data, "session_id");
    saved_->Assign(shown_.session, shown_.id);
    saved_->SetActive(shown_.session);
    saved_->Refresh();
  } else if (name == "session.title") {
    // The list brings the name back; see OnSavedChatsChanged().
    saved_->Refresh();
    return;
  } else if (name == "session.hand_over") {
    delegate_->OnHandOverSuggested(std::string(Text(*data, "reason")));
    return;
  } else if (name == "session.recoverable") {
    shown_.recoverable = true;
    saved_->Refresh();
  } else if (name == "session.done") {
    saved_->Refresh();
  } else if (name == "session.user_content") {
    shown_.notice = message;
    delegate_->OnUserContentSeen();
  } else if (name == "session.origin_boundary") {
    // The chat goes on without that page.
    shown_.notice = message;
    requests_.Clear();
  } else if (name == "session.error") {
    shown_.status = KR_AGENT_FAILED;
    shown_.error =
        message.empty() ? "The agent session could not continue." : message;
    requests_.Clear();
  } else if (name == "session.state") {
    const auto state = Text(*data, "state");
    OnState(state.empty() ? message : state);
  } else {
    return;
  }
  delegate_->OnChatChanged();
}

void AgentChat::OnState(std::string_view state) {
  if (state == "starting") {
    shown_.status = KR_AGENT_STARTING;
  } else if (state == "running") {
    shown_.status = KR_AGENT_RUNNING;
    shown_.began = true;
    shown_.unsent.clear();
  } else if (state == "waiting_for_user") {
    shown_.status = KR_AGENT_WAITING;
  } else if (state == "idle") {
    shown_.status = KR_AGENT_IDLE;
  } else if (state == "failed") {
    shown_.status = KR_AGENT_FAILED;
    requests_.Clear();
    saved_->Refresh();
  } else if (state == "stopped") {
    // A session also ends some time after its last answer.
    if (busy()) {
      shown_.status = KR_AGENT_STOPPED;
    }
    requests_.Clear();
    TakeThread();
    saved_->Refresh();
  }
}

void AgentChat::OnReview(unsigned generation,
                         base::DictValue action,
                         AgentRequests::Decision decision) {
  if (generation == generation_) {
    requests_.AskAction(action, std::move(decision));
  } else {
    std::move(decision).Run(false);
  }
}

void AgentChat::OnHandoff(unsigned generation,
                          std::string reason,
                          std::string page,
                          AgentRequests::Decision decision) {
  if (generation == generation_) {
    requests_.AskHandoff(reason, page, std::move(decision));
  } else {
    std::move(decision).Run(false);
  }
}

void AgentChat::OnReviewSignIn(unsigned generation,
                               std::string site,
                               AgentRequests::SignInAnswer answer) {
  if (generation == generation_) {
    requests_.AskSignIn(std::move(site), std::move(answer));
  } else {
    std::move(answer).Run(krypton_agent::SignInDecision::kDeny);
  }
}

void AgentChat::OnPromptSuggested(std::string text) {
  if (!text.empty()) {
    delegate_->OnPromptSuggested(text);
  }
}

void AgentChat::OnTranscript(AgentTranscript::Result result, int sequence) {
  thread_.sequence = sequence;
  if (result != AgentTranscript::Result::kComplete) {
    shown_.error = result == AgentTranscript::Result::kPartly
                       ? "The rest of the saved transcript could not be opened."
                       : "The saved transcript could not be opened.";
  }
  ShowPending();
  delegate_->OnChatChanged();
  Continue();
}

void AgentChat::OnTabLost(bool closed) {
  if (closed) {
    Close();
  } else {
    delegate_->OnChatChanged();
  }
}

void AgentChat::OnLink(const GURL& url) {
  if (link_pending_) {
    return;
  }
  link_pending_ = true;
  requests_.AskAction(krypton_agent::LinkReview(url),
                      base::BindOnce(&AgentChat::OnLinkReviewed,
                                     weak_factory_.GetWeakPtr(), url));
}

void AgentChat::OnLinkReviewed(const GURL& url, bool allowed) {
  link_pending_ = false;
  if (allowed) {
    chrome::AddSelectedTabWithURL(&*window_, url, ui::PAGE_TRANSITION_LINK);
  }
}

}  // namespace krypton_ui
