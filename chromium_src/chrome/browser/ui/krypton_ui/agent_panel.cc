// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/agent_panel.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>
#include <vector>

#include "base/compiler_specific.h"
#include "base/containers/span.h"
#include "base/functional/bind.h"
#include "base/numerics/safe_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/krypton_agent/agent_component.h"
#include "chrome/browser/krypton_agent/agent_session.h"
#include "chrome/browser/krypton_agent/choice_prefs.h"
#include "chrome/browser/krypton_agent/history_prefs.h"
#include "chrome/browser/krypton_agent/permission_level.h"
#include "chrome/browser/krypton_agent/programs/program_prefs.h"
#include "chrome/browser/krypton_agent/site_allowlist.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/krypton_ui/window_session.h"
#include "components/krypton_privacy_features/privacy_features.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/web_contents.h"
#include "krypton_ui/abi/ui.h"
#include "ui/gfx/geometry/rect.h"
#include "url/gurl.h"

namespace krypton_ui {

namespace agent = krypton_agent;
using records::Fits;
using records::Flag;
using records::Text;
using records::ToKr;

namespace {

constexpr size_t kMaxTextBytes = 512 * 1024;
constexpr size_t kMaxNameBytes = 256;
constexpr size_t kMaxInstances = 256;
constexpr float kMaxCoordinate = 1000000;
constexpr size_t kMaxContextTabs = 8;
constexpr uint64_t kMinChatWidth = 200;
constexpr uint64_t kMaxChatWidth = 4000;

// `reasoning` and what follows it were appended.
bool IsValid(const KrAgentCommand* command) {
  return command &&
         command->struct_size >= offsetof(KrAgentCommand, provider_count) +
                                     sizeof(command->provider_count) &&
         Fits(command->text, kMaxTextBytes) &&
         Fits(command->model, kMaxNameBytes) && Fits(command->name, 100) &&
         Fits(command->description, 500) &&
         command->provider_count <= kMaxInstances &&
         (!command->provider_count || command->providers) &&
         (!KR_HAS_FIELD(command, KrAgentCommand, reasoning) ||
          Fits(command->reasoning, kMaxNameBytes)) &&
         (!KR_HAS_FIELD(command, KrAgentCommand, context_tab_count) ||
          !command->context_tab_count ||
          (command->context_tabs &&
           command->context_tab_count <= kMaxContextTabs));
}

std::string_view Reasoning(const KrAgentCommand& command) {
  return KR_HAS_FIELD(&command, KrAgentCommand, reasoning)
             ? Text(command.reasoning)
             : std::string_view();
}

AgentQuestion ReadQuestion(const KrAgentCommand& command,
                           BrowserWindowInterface& window) {
  AgentQuestion question;
  question.provider = command.provider;
  question.reasoning = Reasoning(command);
  question.message.text = Text(command.text);
  question.message.model = Text(command.model);
  question.message.suggested = (command.flags & KR_AGENT_START_SUGGESTED) != 0;
  const size_t tabs = KR_HAS_FIELD(&command, KrAgentCommand, context_tab_count)
                          ? command.context_tab_count
                          : 0;
  // SAFETY: IsValid() checked the pointer, and the count is the interface's.
  for (const auto id : UNSAFE_BUFFERS(base::span(command.context_tabs, tabs))) {
    auto* tab = tabs::TabHandle(base::saturated_cast<int>(id)).Get();
    if (auto context =
            tab ? agent::ContextTab::Capture(*tab, window) : std::nullopt) {
      question.message.context_tabs.push_back(std::move(*context));
    } else {
      question.page_left_out = true;
    }
  }
  return question;
}

gfx::Rect InnerRect(KrRect bounds) {
  const auto valid = [](float start, float size) {
    return std::isfinite(start) && std::isfinite(size) && start >= 0 &&
           size >= 1 && start + size < kMaxCoordinate;
  };
  if (!valid(bounds.x, bounds.width) || !valid(bounds.y, bounds.height)) {
    return {};
  }
  const int x = static_cast<int>(std::ceil(bounds.x));
  const int y = static_cast<int>(std::ceil(bounds.y));
  return gfx::Rect(x, y,
                   static_cast<int>(std::floor(bounds.x + bounds.width)) - x,
                   static_cast<int>(std::floor(bounds.y + bounds.height)) - y);
}

uint32_t ToKr(agent::PermissionLevel level) {
  switch (level) {
    case agent::PermissionLevel::kReadOnly:
      return KR_AGENT_PERMISSION_READ_ONLY;
    case agent::PermissionLevel::kAskFirst:
      return KR_AGENT_PERMISSION_ASK_FIRST;
    case agent::PermissionLevel::kAuto:
      return KR_AGENT_PERMISSION_AUTO;
    case agent::PermissionLevel::kFullAccess:
      return KR_AGENT_PERMISSION_FULL_ACCESS;
  }
}

std::optional<agent::PermissionLevel> ReadPermissionLevel(uint64_t value) {
  switch (value) {
    case KR_AGENT_PERMISSION_READ_ONLY:
      return agent::PermissionLevel::kReadOnly;
    case KR_AGENT_PERMISSION_ASK_FIRST:
      return agent::PermissionLevel::kAskFirst;
    case KR_AGENT_PERMISSION_AUTO:
      return agent::PermissionLevel::kAuto;
    case KR_AGENT_PERMISSION_FULL_ACCESS:
      return agent::PermissionLevel::kFullAccess;
    default:
      return std::nullopt;
  }
}

// An interface without the levels has one choice about opening sites.
std::optional<agent::PermissionLevel> ReadNavigationPermission(uint64_t value) {
  switch (value) {
    case KR_AGENT_NAVIGATION_ASK:
      return agent::PermissionLevel::kAskFirst;
    case KR_AGENT_NAVIGATION_ALLOW:
      return agent::PermissionLevel::kAuto;
    case KR_AGENT_NAVIGATION_BLOCK:
      return agent::PermissionLevel::kReadOnly;
    default:
      return std::nullopt;
  }
}

uint32_t NavigationPermission(agent::PermissionLevel level) {
  return level == agent::PermissionLevel::kReadOnly ? KR_AGENT_NAVIGATION_BLOCK
         : level == agent::PermissionLevel::kAskFirst
             ? KR_AGENT_NAVIGATION_ASK
             : KR_AGENT_NAVIGATION_ALLOW;
}

}  // namespace

AgentPanel::AgentPanel(BrowserWindowInterface& window,
                       WindowSession& session,
                       BrowserPlugins& plugins)
    : window_(window),
      session_(session),
      ui_(session),
      providers_(*window.GetProfile(), ui_, *this),
      saved_(*window.GetProfile(), ui_, providers_, *this),
      sites_(*window.GetProfile(), ui_),
      skills_(window,
              ui_,
              providers_,
              base::BindRepeating(&AgentPanel::OnSkillChanged,
                                  base::Unretained(this))),
      chat_(window, ui_, providers_, saved_, plugins, *this),
      searches_(*window.GetProfile(),
                base::BindRepeating(&AgentPanel::PublishState,
                                    base::Unretained(this)))
#if BUILDFLAG(IS_WIN)
      ,
      programs_(window, ui_, providers_, chat_)
#endif
{
}

AgentPanel::~AgentPanel() = default;

Profile& AgentPanel::profile() const {
  return *window_->GetProfile();
}

bool AgentPanel::enabled() const {
  return profile().IsRegularProfile() && agent::IsProductionAgentEnabled();
}

void AgentPanel::Start() {
  if (profile().IsRegularProfile()) {
    prefs_.Init(profile().GetPrefs());
    for (const char* pref :
         {agent::kHistoryEnabled, agent::kArchiveAfterDays,
          agent::kDeleteAfterDays, agent::kProviderConsents,
          agent::kSiteAllowlist, agent::kPermissionLevel, agent::kVisualAnswers,
          agent::kSuggestPrompts, agent::kSuggestHandOver,
          agent::kProgramAccess, agent::kNewTabStart, agent::kLastUsedChat,
          agent::kNextModel, agent::kFavoriteModels, agent::kChatWidth,
          agent::kAllowedPrograms}) {
      prefs_.Add(pref, base::BindRepeating(&AgentPanel::OnPrefChanged,
                                           base::Unretained(this)));
    }
    if (!enabled()) {
      agent::ForgetChoices(*profile().GetPrefs());
    } else if (ui_.has_bar_chat()) {
      providers_.Restore();
      saved_.Refresh();
    }
#if BUILDFLAG(IS_WIN)
    programs_.Update();
#endif
  }
  UpdateActiveTab();
}

void AgentPanel::SetVisible(bool visible) {
  if (ui_.visible() == visible) {
    return;
  }
  ui_.set_visible(visible);
  if (!visible) {
    // What waits for the user stays until the chat is on screen again.
    SetBounds({});
    if (!ui_.has_bar_chat()) {
      chat_.Attach(0);
    }
  }
  UpdateActiveTab();
  if (!visible) {
    return;
  }
  if (!profile().IsRegularProfile()) {
    return;
  }
  sites_.Publish();
  providers_.Publish();
  if (enabled()) {
    saved_.Refresh();
    if (!ui_.has_bar_chat()) {
      providers_.Refresh(/*force=*/false);
    }
  }
  chat_.Publish();
}

void AgentPanel::SetBounds(KrRect bounds) {
  chat_.SetBounds(ui_.visible() ? InnerRect(bounds) : gfx::Rect());
}

void AgentPanel::SetLook(const agent::ChatLook& look) {
  chat_.SetLook(look);
}

void AgentPanel::SetDark(bool dark) {
  if (!ui_.has_bar_chat()) {
    chat_.SetLook({.dark = dark});
  }
}

void AgentPanel::UpdateActiveTab() {
  auto* tab = ui_.overview() ? window_->GetActiveTabInterface() : nullptr;
  Observe(tab ? tab->GetContents() : nullptr);
  PublishState();
}

void AgentPanel::DidFinishNavigation(content::NavigationHandle* navigation) {
  if (navigation->IsInPrimaryMainFrame() && navigation->HasCommitted()) {
    PublishState();
  }
}

void AgentPanel::WebContentsDestroyed() {
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(&AgentPanel::UpdateActiveTab, weak_factory_.GetWeakPtr()));
}

void AgentPanel::PrivacyChanged() {
  if (!profile().IsRegularProfile()) {
    PublishState();
    return;
  }
  if (!enabled()) {
    chat_.Reset();
    saved_.Reset();
    skills_.Reset();
    providers_.Reset();
    agent::ForgetChoices(*profile().GetPrefs());
  } else if (ui_.has_bar_chat()) {
    providers_.Restore();
    saved_.Refresh();
  } else if (ui_.visible()) {
    providers_.Refresh(/*force=*/false);
    saved_.Refresh();
  }
#if BUILDFLAG(IS_WIN)
  programs_.Update();
#endif
  sites_.Publish();
  PublishState();
}

void AgentPanel::FieldOpened(bool chat) {
  if (enabled()) {
    profile().GetPrefs()->SetBoolean(agent::kLastUsedChat, chat);
  }
}

bool AgentPanel::Show() {
  return enabled() && ui_.Show(/*focus=*/true);
}

std::string AgentPanel::TitleFor(const tabs::TabInterface& tab) const {
  return chat_.tab().Get() == &tab ? chat_.title() : std::string();
}

uint32_t AgentPanel::SiteFlags(KrStr entry) const {
  return enabled() ? sites_.Flags(entry) : 0;
}

KrResult AgentPanel::Respond(KrAgentRecordId id, uint32_t decision) {
  if (!enabled()) {
    return KR_ERR_INVALID_ARGUMENT;
  }
#if BUILDFLAG(IS_WIN)
  if (programs_.requests().Has(id)) {
    return programs_.requests().Respond(id, decision);
  }
#endif
  return chat_.requests().Respond(id, decision);
}

KrResult AgentPanel::ActOnProgram(const KrAgentProgramAction* action) {
#if BUILDFLAG(IS_WIN)
  return programs_.Act(action);
#else
  return KR_ERR_UNSUPPORTED;
#endif
}

KrResult AgentPanel::Command(const KrAgentCommand* command) {
  if (!IsValid(command)) {
    return KR_ERR_INVALID_ARGUMENT;
  }
  if (!enabled()) {
    return KR_ERR_UNSUPPORTED;
  }
  return Run(*command) ? KR_OK : KR_ERR_INVALID_ARGUMENT;
}

bool AgentPanel::Run(const KrAgentCommand& command) {
  const bool on = command.value != 0;
  switch (command.kind) {
    case KR_AGENT_COMMAND_START:
      return StartAllowed(command);
    case KR_AGENT_COMMAND_ASK:
      return Ask(command);
    case KR_AGENT_COMMAND_SEND:
      return chat_.Send(ReadQuestion(command, *window_));
    case KR_AGENT_COMMAND_RESUME_SESSION:
      return ui_.has_bar_chat()
                 ? chat_.Resume(command.id, ReadQuestion(command, *window_))
                 : ResumeAllowed(command);
    case KR_AGENT_COMMAND_OPEN_SESSION:
      return ui_.has_bar_chat()
                 ? saved_.Find(command.id) &&
                       session_->Defer(
                           base::BindOnce(base::IgnoreResult(&AgentChat::Open),
                                          chat_.GetWeakPtr(), command.id))
                 : ui_.visible() && !agent::HasRunningAgentSession(*window_) &&
                       chat_.Open(command.id);
    case KR_AGENT_COMMAND_STOP:
      return chat_.Stop();
    case KR_AGENT_COMMAND_NEW_SESSION:
      chat_.Close();
      return true;
    case KR_AGENT_COMMAND_SET_SURFACE:
      return FillTab(command.value);
    case KR_AGENT_COMMAND_SET_CONTEXT_TAB:
      if (!chat_.Attach(command.id)) {
        return false;
      }
      PublishState();
      return true;

    case KR_AGENT_COMMAND_PREPARE:
      return providers_.Prepare();
    case KR_AGENT_COMMAND_REFRESH_PROVIDERS:
      return providers_.Refresh(/*force=*/true);
    case KR_AGENT_COMMAND_CONNECT:
      return providers_.Connect(command.provider);
    case KR_AGENT_COMMAND_CANCEL_CONNECT:
      return providers_.CancelConnect(command.provider);
    case KR_AGENT_COMMAND_SET_CONSENT:
      return command.value <= 1 && providers_.SetConsent(command.provider, on);
    case KR_AGENT_COMMAND_SIGN_IN:
      return providers_.SignIn(command.provider);
    case KR_AGENT_COMMAND_UPDATE_COMPONENT:
      return !agent::HasRunningAgentSession(*window_) &&
             providers_.UpdateComponent();

    case KR_AGENT_COMMAND_ARCHIVE_SESSION:
      return command.value <= 1 && saved_.SetArchived(command.id, on);
    case KR_AGENT_COMMAND_DELETE_SESSION:
      return saved_.Delete(command.id);
    case KR_AGENT_COMMAND_DELETE_HISTORY:
      return saved_.DeleteAll();

    case KR_AGENT_COMMAND_SET_HISTORY:
      return SetFlag(agent::kHistoryEnabled, command.value);
    case KR_AGENT_COMMAND_SET_ARCHIVE_AFTER:
      return SetDays(agent::kArchiveAfterDays, command.value);
    case KR_AGENT_COMMAND_SET_DELETE_AFTER:
      return SetDays(agent::kDeleteAfterDays, command.value);
    case KR_AGENT_COMMAND_SET_NAVIGATION_PERMISSION:
      return SetPermission(ReadNavigationPermission(command.value));
    case KR_AGENT_COMMAND_SET_PERMISSION_LEVEL:
      return SetPermission(ReadPermissionLevel(command.value));
    case KR_AGENT_COMMAND_SET_VISUAL_ANSWERS:
      return SetChoice(agent::kVisualAnswers, command.value,
                       KR_AGENT_VISUALS_AUTOMATIC, KR_AGENT_VISUALS_OFF);
    case KR_AGENT_COMMAND_SET_PROMPT_SUGGESTIONS:
      return SetFlag(agent::kSuggestPrompts, command.value);
    case KR_AGENT_COMMAND_SET_HAND_OVER_SUGGESTIONS:
      return SetFlag(agent::kSuggestHandOver, command.value);
    case KR_AGENT_COMMAND_SET_PROGRAM_ACCESS:
      return SetFlag(agent::kProgramAccess, command.value);
    case KR_AGENT_COMMAND_SET_NEXT_MODEL:
      return SetNextModel(command);
    case KR_AGENT_COMMAND_SET_FAVORITE_MODEL:
      return SetFavoriteModel(command);
    case KR_AGENT_COMMAND_SET_CHAT_WIDTH:
      return SetChoice(agent::kChatWidth, command.value,
                       command.value ? kMinChatWidth : 0, kMaxChatWidth);

    case KR_AGENT_COMMAND_SUGGEST_SEARCHES:
      searches_.Suggest(Text(command.text));
      return true;

    case KR_AGENT_COMMAND_ADD_SITE:
      return sites_.Add(command.text, command.flags);
    case KR_AGENT_COMMAND_REMOVE_SITE:
      return sites_.Remove(command.id);
    default:
      return RunSkill(command);
  }
}

bool AgentPanel::RunSkill(const KrAgentCommand& command) {
  if (command.kind == KR_AGENT_COMMAND_IMPORT_SKILL) {
    return command.value <= 1 && skills_.Import(/*archive=*/command.value != 0);
  }
  return skills_.Change(command);
}

bool AgentPanel::Ask(const KrAgentCommand& command) {
  auto question = ReadQuestion(command, *window_);
  if (question.message.text.empty() || !providers_.Find(command.provider)) {
    return false;
  }
  // It can open a tab.
  return session_->Defer(
      base::BindOnce(&AgentChat::Ask, chat_.GetWeakPtr(), std::move(question),
                     (command.flags & KR_AGENT_START_IN_NEW_TAB) != 0));
}

bool AgentPanel::FillTab(uint64_t value) {
  if (value > 1) {
    return false;
  }
  if (ui_.has_bar_chat()) {
    return session_->Defer(
        base::BindOnce(&AgentChat::FillTab, chat_.GetWeakPtr(), value != 0));
  }
  // A tab that the older interface opened for a chat starts with an empty one.
  const auto* tab = window_->GetActiveTabInterface();
  if (value && tab && ui_.visible() && chat_.has_transcript() &&
      chat_.home() != tabs::TabHandle::Null() &&
      chat_.home() != tab->GetHandle() &&
      tab->GetContents()->GetVisibleURL() == GURL(agent::kAgentNewTabUrl)) {
    chat_.Close();
  }
  return true;
}

bool AgentPanel::StartAllowed(const KrAgentCommand& command) {
  const auto* provider = providers_.Find(command.provider);
  if (!ui_.visible() || !provider || !providers_.component_ready() ||
      !providers_.ProblemWith(*provider).empty() || chat_.loading() ||
      !agent::CanStartAgentSession(*window_) || !command.text.size) {
    return false;
  }
  auto question = ReadQuestion(command, *window_);
  question.allowed = command.flags;
  chat_.Ask(std::move(question), /*in_new_tab=*/false);
  return true;
}

bool AgentPanel::ResumeAllowed(const KrAgentCommand& command) {
  const auto* chat = saved_.Find(command.id);
  if (!ui_.visible() || !chat || Text(*chat, "native_thread_id").empty() ||
      !providers_.component_ready()) {
    return false;
  }
  auto question = ReadQuestion(command, *window_);
  question.provider = providers_.KnownId(Text(*chat, "provider"));
  question.message.model.clear();
  question.allowed = command.flags;
  return chat_.Resume(command.id, std::move(question));
}

bool AgentPanel::SetNextModel(const KrAgentCommand& command) {
  const auto* provider = providers_.Find(command.provider);
  if (!provider || !command.model.size) {
    return false;
  }
  agent::SetNextModel(*profile().GetPrefs(),
                      {.provider = std::string(Text(*provider, "instance_id")),
                       .model = std::string(Text(command.model)),
                       .reasoning = std::string(Reasoning(command))});
  return true;
}

bool AgentPanel::SetFavoriteModel(const KrAgentCommand& command) {
  const auto* provider = providers_.Find(command.provider);
  return provider && command.model.size && command.value <= 1 &&
         agent::SetFavoriteModel(
             *profile().GetPrefs(), Text(*provider, "instance_id"),
             Text(command.model), /*favorite=*/command.value != 0);
}

bool AgentPanel::SetPermission(std::optional<agent::PermissionLevel> level) {
  return level &&
         SetChoice(agent::kPermissionLevel, static_cast<uint64_t>(*level), 0,
                   static_cast<uint64_t>(agent::PermissionLevel::kMaxValue));
}

bool AgentPanel::SetFlag(const char* pref, uint64_t value) {
  auto& prefs = *profile().GetPrefs();
  if (value > 1 || prefs.IsManagedPreference(pref)) {
    return false;
  }
  prefs.SetBoolean(pref, value != 0);
  return true;
}

bool AgentPanel::SetChoice(const char* pref,
                           uint64_t value,
                           uint64_t first,
                           uint64_t last) {
  auto& prefs = *profile().GetPrefs();
  if (value < first || value > last || prefs.IsManagedPreference(pref)) {
    return false;
  }
  prefs.SetInteger(pref, static_cast<int>(value));
  return true;
}

bool AgentPanel::SetDays(const char* pref, uint64_t days) {
  constexpr uint64_t kDays[] = {0, 1, 7, 30, 90};
  return std::ranges::contains(kDays, days) &&
         SetChoice(pref, days, 0, std::ranges::max(kDays));
}

void AgentPanel::OnProvidersChanged() {
  PublishState();
}

void AgentPanel::OnProvidersListed(bool listed) {
  if (listed) {
    skills_.Refresh();
    // The chats name their providers.
    saved_.Publish();
  }
  chat_.OnProvidersListed(listed);
#if BUILDFLAG(IS_WIN)
  programs_.OnProvidersListed(listed);
#endif
}

void AgentPanel::OnSavedChatsChanged() {
  chat_.OnSavedChatsChanged();
  PublishState();
}

void AgentPanel::OnChatChanged() {
  PublishState();
}

void AgentPanel::OnUserContentSeen() {
  sites_.Publish();
}

void AgentPanel::OnPromptSuggested(const std::string& text) {
  if (const auto* ui = ui_.chat();
      enabled() && KR_HAS_SLOT(ui, KrShellUI, suggest_agent_prompt) &&
      ui->suggest_agent_prompt) {
    ui->suggest_agent_prompt(ui->self, ToKr(text));
  }
}

void AgentPanel::OnHandOverSuggested(const std::string& reason) {
#if BUILDFLAG(IS_WIN)
  programs_.Suggest(reason);
#endif
}

void AgentPanel::OnSkillChanged(std::string_view problem) {
  skill_error_ = problem;
  if (problem.empty()) {
    providers_.Refresh(/*force=*/false);
  }
  PublishState();
}

void AgentPanel::OnPrefChanged() {
  PublishState();
  if (enabled()) {
    providers_.Publish();
    sites_.Publish();
#if BUILDFLAG(IS_WIN)
    programs_.OnPrefsChanged();
#endif
  }
}

void AgentPanel::PublishState() {
  const auto* ui = ui_.overview();
  if (!KR_HAS_SLOT(ui, KrShellUI, set_agent_state) || !ui->set_agent_state) {
    return;
  }
  constexpr auto kFeature = krypton::privacy::Id::kAiAgent;
  const bool on = enabled();
  const auto& prefs = *profile().GetPrefs();
  const auto flag = [on, &prefs](const char* pref, uint32_t bit) {
    return Flag(on && prefs.GetBoolean(pref), bit);
  };
  const auto days = [&prefs](const char* pref) {
    return static_cast<uint32_t>(std::max(0, prefs.GetInteger(pref)));
  };
  const auto* pin = agent::PinnedAgentComponent();
  const bool transcript = chat_.has_transcript();
  const auto next = on ? agent::GetNextModel(prefs) : std::nullopt;
  const auto level = agent::GetPermissionLevel(prefs);

  std::string_view error;
  if (on) {
    error = !pin ? "A signed AI component is unavailable."
            : !providers_.error().empty() ? std::string_view(providers_.error())
            : !chat_.error().empty()      ? std::string_view(chat_.error())
            : !saved_.error().empty()     ? std::string_view(saved_.error())
                                          : std::string_view(skill_error_);
  }

  std::vector<KrStr> searches;
  for (const auto& search : searches_.searches()) {
    searches.push_back(ToKr(search));
  }

  const KrAgentState state{
      .struct_size = sizeof(KrAgentState),
      .availability =
          on ? providers_.availability() : static_cast<uint32_t>(KR_AGENT_OFF),
      .status = chat_.status(),
      .flags =
          flag(agent::kHistoryEnabled, KR_AGENT_HISTORY_ENABLED) |
          Flag(on && agent::CanStartAgentSession(*window_) && !chat_.loading(),
               KR_AGENT_CAN_START) |
          Flag(transcript, KR_AGENT_TRANSCRIPT) |
          Flag(transcript && chat_.saved(), KR_AGENT_SAVED_TRANSCRIPT) |
          Flag(on && pin && !providers_.component_busy() &&
                   !providers_.component_ready() &&
                   !agent::HasRunningAgentSession(*window_),
               KR_AGENT_COMPONENT_UPDATE) |
          Flag(on && providers_.verifying(), KR_AGENT_COMPONENT_VERIFYING) |
          flag(agent::kSuggestPrompts, KR_AGENT_SUGGESTS_PROMPTS) |
          flag(agent::kSuggestHandOver, KR_AGENT_SUGGESTS_HAND_OVER) |
          flag(agent::kProgramAccess, KR_AGENT_ACCEPTS_PROGRAMS) |
          Flag(on && agent::NewTabStartsWithChat(prefs), KR_AGENT_NEW_TAB_CHAT),
      .component_progress = on ? providers_.download_progress() : -1,
      // A build without the assistant has no switch for it either.
      .privacy_feature = krypton::privacy::PrefName(kFeature).empty()
                             ? KrPrivacyFeatureId{0}
                             : static_cast<KrPrivacyFeatureId>(kFeature),
      .provider = chat_.provider(),
      .session = chat_.id(),
      .archive_after_days = days(agent::kArchiveAfterDays),
      .delete_after_days = days(agent::kDeleteAfterDays),
      .model = ToKr(chat_.model()),
      .title = ToKr(chat_.title()),
      .notice = ToKr(chat_.notice()),
      .error = ToKr(error),
      .component_version =
          ToKr(on && providers_.component_ready() && pin ? pin->version
                                                         : std::string_view()),
      .user_content_warning = ToKr(agent::kUserContentWarning),
      .navigation_permission = NavigationPermission(level),
      .context_tab = chat_.context_tab(),
      .next_provider = next ? providers_.KnownId(next->provider) : 0,
      .next_model =
          ToKr(next ? std::string_view(next->model) : std::string_view()),
      .next_reasoning =
          ToKr(next ? std::string_view(next->reasoning) : std::string_view()),
      .visual_answers = static_cast<uint32_t>(agent::GetVisualAnswers(prefs)),
      .permission_level =
          on ? ToKr(level)
             : static_cast<uint32_t>(KR_AGENT_PERMISSION_UNAVAILABLE),
      .chat_tab = chat_.tab().id(),
      .chat_width = static_cast<uint32_t>(
          std::max(0, prefs.GetInteger(agent::kChatWidth))),
      .search_text = ToKr(searches_.text()),
      .searches = searches.data(),
      .search_count = searches.size()};
  ui->set_agent_state(ui->self, &state);
}

}  // namespace krypton_ui
