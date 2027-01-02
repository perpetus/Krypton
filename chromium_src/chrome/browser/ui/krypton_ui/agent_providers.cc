// Copyright 2027 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/agent_providers.h"

#include <algorithm>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/krypton_agent/agent_component.h"
#include "chrome/browser/krypton_agent/agent_session.h"
#include "chrome/browser/krypton_agent/choice_prefs.h"
#include "chrome/browser/krypton_agent/panel_connection.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/krypton_ui/agent_provider_record.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/storage_partition.h"
#include "krypton_ui/abi/ui.h"

namespace krypton_ui {

using records::IsSet;
using records::Text;

namespace {

constexpr size_t kMaxInstances = 256;
// How long the component waits for more after the user's last chat.
constexpr base::TimeDelta kIdleTime = base::Minutes(5);
// A sign-in that took this long has run into the connection's limit.
constexpr base::TimeDelta kSignInLimit = base::Minutes(4);
// Marks a provider in a list whose program hasn't answered yet.
constexpr char kChecking[] = "checking";

// Whether Krypton can fetch the provider's program for the user.
bool CanFetch(const base::DictValue& provider) {
  return BUILDFLAG(IS_WIN) && Text(provider, "driver") == "codex" &&
         !IsSet(provider, "installed") && !IsSet(provider, kChecking);
}

}  // namespace

AgentProviders::AgentProviders(Profile& profile,
                               AgentUi& ui,
                               Delegate& delegate)
    : profile_(profile), ui_(ui), delegate_(delegate) {
  if (profile.IsRegularProfile()) {
    connection_ = std::make_unique<krypton_agent::PanelConnection>(
        profile, base::BindRepeating(&AgentProviders::OnConnectionEvent,
                                     weak_factory_.GetWeakPtr()));
  }
}

AgentProviders::~AgentProviders() = default;

void AgentProviders::Restore() {
  // The search bar offers AI only after the user turned it on, and that
  // setting names the download.
  connection_->set_downloads_component(true);
  if (!listed_) {
    Adopt(profile_->GetPrefs()->GetList(krypton_agent::kKnownProviders));
    Publish();
  }
}

bool AgentProviders::Prepare() {
  StayAwake();
  return current_ || asked_ || Refresh(/*force=*/false);
}

bool AgentProviders::Refresh(bool force) {
  if (!connection_->Request(force ? "providers.refresh" : "providers.list", {},
                            base::BindOnce(&AgentProviders::OnInventory,
                                           weak_factory_.GetWeakPtr()))) {
    return false;
  }
  asked_ = true;
  failed_ = false;
  error_.clear();
  StayAwake();
  return true;
}

void AgentProviders::Reset() {
  idle_.Stop();
  if (connection_) {
    connection_->Close();
  }
  listed_ = current_ = asked_ = failed_ = false;
  error_.clear();
  setups_.clear();
  providers_.clear();
  Publish();
}

void AgentProviders::Publish() {
  const auto* ui = ui_->overview();
  if (!ui) {
    return;
  }
  const auto& prefs = *profile_->GetPrefs();
  AgentRecords next;
  for (const auto& [id, record] : providers_) {
    auto provider = record.Clone();
    provider.Set(provider::kConsented, provider::HasConsent(prefs, record));
    provider.Set(provider::kFavorites, krypton_agent::GetFavoriteModels(
                                           prefs, Text(record, "instance_id")));
#if BUILDFLAG(IS_WIN)
    if (CanFetch(record)) {
      provider.Set(
          provider::kDownload,
          static_cast<double>(krypton_agent::CodexRuntime::DownloadBytes()));
    }
#endif
    if (const auto setup = setups_.find(id); setup != setups_.end()) {
      provider.Set(provider::kSetupProgress, setup->second.progress);
      provider.Set(provider::kSetup,
                   static_cast<int>(setup->second.updating
                                        ? KR_AGENT_SETUP_DOWNLOADING
                                        : setup->second.stage));
      provider.Set(provider::kSetupError,
                   static_cast<int>(setup->second.error));
      if (!setup->second.reason.empty()) {
        provider.Set("status", setup->second.reason);
      }
    }
    next.emplace(id, std::move(provider));
  }
  records::Reconcile(
      published_, std::move(next),
      [ui](KrAgentRecordId id, const base::DictValue& provider) {
        provider::Publish(*ui, id, provider);
      },
      [ui](KrAgentRecordId id) {
        if (KR_HAS_SLOT(ui, KrShellUI, remove_agent_provider) &&
            ui->remove_agent_provider) {
          ui->remove_agent_provider(ui->self, id);
        }
      });
}

const base::DictValue* AgentProviders::Find(KrAgentProviderId id) const {
  return records::Find(providers_, id);
}

KrAgentProviderId AgentProviders::IdOf(std::string_view instance) {
  return instance.empty() ? 0 : ids_.For(instance);
}

KrAgentProviderId AgentProviders::KnownId(std::string_view instance) const {
  return ids_.Find(instance);
}

base::ListValue AgentProviders::Instances() const {
  base::ListValue instances;
  for (const auto& [id, provider] : providers_) {
    instances.Append(Text(provider, "instance_id"));
  }
  return instances;
}

std::string_view AgentProviders::ProblemWith(
    const base::DictValue& provider) const {
  if (!IsSet(provider, "installed")) {
    return "This provider is not installed.";
  }
  if (!IsSet(provider, "signed_in")) {
    return "Sign in to this provider first.";
  }
  if ((!provider::IsBrowserOnly(provider) ||
       provider::HasWebAccess(provider)) &&
      !provider::HasConsent(*profile_->GetPrefs(), provider)) {
    return "Connect this provider first.";
  }
  return {};
}

bool AgentProviders::Connect(KrAgentProviderId id) {
  if (!Find(id)) {
    return false;
  }
  auto& setup = setups_[id];
  if (setup.attempt && setup.stage != KR_AGENT_SETUP_FAILED) {
    return true;
  }
  setup = Setup{.attempt = ++attempts_, .started = base::TimeTicks::Now()};
  StayAwake();
  ContinueConnecting(id);
  Publish();
  return true;
}

bool AgentProviders::CancelConnect(KrAgentProviderId id) {
  const auto setup = setups_.find(id);
  if (setup == setups_.end()) {
    return false;
  }
  bool signing_in = setup->second.login == Setup::Login::kRunning;
#if BUILDFLAG(IS_WIN)
  // That one ends with the setup.
  signing_in = signing_in && !setup->second.own_login;
#endif
  setups_.erase(setup);
  if (const auto* provider = Find(id); signing_in && provider) {
    connection_->AnswerLogin(base::DictValue().Set(
                                 "provider", Text(*provider, "instance_id")),
                             /*cancel=*/true);
  }
  Publish();
  return true;
}

void AgentProviders::ContinueConnecting(KrAgentProviderId id) {
  const auto* provider = Find(id);
  auto setup = setups_.find(id);
  if (setup == setups_.end() ||
      setup->second.stage != KR_AGENT_SETUP_SIGNING_IN) {
    return;
  }
  if (!provider) {
    setups_.erase(setup);
    return;
  }
  const bool installed = IsSet(*provider, "installed");
  if (installed && IsSet(*provider, "signed_in")) {
    SetConsent(id, true);
    return;
  }
  if (!current_) {
    // The profile's list can be old.
    if (!asked_ && !Refresh(/*force=*/false)) {
      FailConnecting(id, KR_AGENT_SETUP_ERROR_OTHER);
    }
    return;
  }
  if (setup->second.login == Setup::Login::kRunning ||
      IsSet(*provider, kChecking)) {
    return;
  }
#if BUILDFLAG(IS_WIN)
  if (CanFetch(*provider) && !setup->second.fetched) {
    FetchProgram(id);
    return;
  }
  if (installed && setup->second.login == Setup::Login::kNone &&
      StartOwnLogin(id, *provider)) {
    return;
  }
#endif
  if (!installed || setup->second.login == Setup::Login::kDone ||
      !connection_->Request(
          "auth.login",
          base::DictValue()
              .Set("source", "settings")
              .Set("provider", Text(*provider, "instance_id")),
          base::BindOnce(&AgentProviders::OnLogin, weak_factory_.GetWeakPtr(),
                         id, setup->second.attempt))) {
    FailConnecting(id, KR_AGENT_SETUP_ERROR_OTHER);
    return;
  }
  setup->second.login = Setup::Login::kRunning;
}

#if BUILDFLAG(IS_WIN)
// Ends when the user cancels, which drops the setup with its download.
void AgentProviders::FetchProgram(KrAgentProviderId id) {
  auto& setup = setups_[id];
  setup.fetched = true;
  setup.stage = KR_AGENT_SETUP_DOWNLOADING;
  setup.runtime = std::make_unique<krypton_agent::CodexRuntime>(
      profile_->GetDefaultStoragePartition()
          ->GetURLLoaderFactoryForBrowserProcess(),
      base::BindRepeating(
          [](AgentProviders* self, KrAgentProviderId id,
             krypton_agent::CodexRuntime::Step step, int percent) {
            auto& setup = self->setups_[id];
            const bool downloads =
                step == krypton_agent::CodexRuntime::Step::kDownloading;
            setup.stage = downloads ? KR_AGENT_SETUP_DOWNLOADING
                                    : KR_AGENT_SETUP_UNPACKING;
            setup.progress = downloads ? percent : -1;
            self->StayAwake();
            self->Publish();
          },
          base::Unretained(this), id),
      base::BindOnce(&AgentProviders::OnProgramFetched, base::Unretained(this),
                     id));
}

void AgentProviders::OnProgramFetched(
    KrAgentProviderId id,
    krypton_agent::CodexRuntime::Result result) {
  using Result = krypton_agent::CodexRuntime::Result;
  auto& setup = setups_[id];
  // It calls this last.
  base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(
      FROM_HERE, std::move(setup.runtime));
  setup.progress = -1;
  switch (result) {
    case Result::kReady:
      // The sign-in goes on with the next list, which has the program.
      setup.stage = KR_AGENT_SETUP_SIGNING_IN;
      setup.started = base::TimeTicks::Now();
      if (!Refresh(/*force=*/true)) {
        FailConnecting(id, KR_AGENT_SETUP_ERROR_OTHER);
      }
      break;
    case Result::kOffline:
      FailConnecting(id, KR_AGENT_SETUP_ERROR_OFFLINE);
      break;
    case Result::kNoSpace:
      FailConnecting(id, KR_AGENT_SETUP_ERROR_NO_SPACE);
      break;
    case Result::kNotVerified:
      FailConnecting(id, KR_AGENT_SETUP_ERROR_NOT_VERIFIED);
      break;
    case Result::kFailed:
      FailConnecting(id, KR_AGENT_SETUP_ERROR_OTHER);
      break;
  }
  Publish();
}

bool AgentProviders::StartOwnLogin(KrAgentProviderId id,
                                   const base::DictValue& provider) {
  const auto launch = provider::LaunchRequest(provider);
  if (!launch || !krypton_agent::ProgramLogin::Knows(launch->program.driver)) {
    return false;
  }
  auto& setup = setups_[id];
  setup.login = Setup::Login::kRunning;
  setup.own_login = std::make_unique<krypton_agent::ProgramLogin>(
      launch->program,
      base::BindOnce(&AgentProviders::OnOwnLogin, base::Unretained(this), id));
  return true;
}

void AgentProviders::OnOwnLogin(KrAgentProviderId id,
                                krypton_agent::ProgramLogin::Result result) {
  using Result = krypton_agent::ProgramLogin::Result;
  auto& setup = setups_[id];
  // It calls this last.
  base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(
      FROM_HERE, std::move(setup.own_login));
  setup.login = Setup::Login::kDone;
  if (result == Result::kTimedOut) {
    FailConnecting(id, KR_AGENT_SETUP_ERROR_TIMED_OUT);
  } else if (!Refresh(/*force=*/true)) {
    // The next list says whether the user signed in, however it ended.
    FailConnecting(id, KR_AGENT_SETUP_ERROR_OTHER);
  }
  Publish();
}
#endif

void AgentProviders::FailConnecting(KrAgentProviderId id,
                                    KrAgentSetupError error,
                                    std::string_view reason) {
  auto& setup = setups_[id];
  setup.stage = KR_AGENT_SETUP_FAILED;
  setup.error = error;
  setup.reason = reason;
}

void AgentProviders::OnLogin(KrAgentProviderId id,
                             unsigned attempt,
                             Answer result) {
  const auto setup = setups_.find(id);
  if (setup == setups_.end() || setup->second.attempt != attempt ||
      setup->second.stage != KR_AGENT_SETUP_SIGNING_IN) {
    return;
  }
  setup->second.login = Setup::Login::kDone;
  setup->second.updating = false;
  setup->second.page.reset();
  if (!result.has_value()) {
    FailConnecting(id,
                   base::TimeTicks::Now() - setup->second.started > kSignInLimit
                       ? KR_AGENT_SETUP_ERROR_TIMED_OUT
                       : KR_AGENT_SETUP_ERROR_OTHER,
                   result.error());
  } else if (!Refresh(/*force=*/true)) {
    FailConnecting(id, KR_AGENT_SETUP_ERROR_OTHER);
  }
  Publish();
}

// How far the sign-in is that OnLogin() waits for.
void AgentProviders::OnLoginStatus(const base::DictValue& status) {
  const auto instance = Text(status, "instance_id");
  const auto id = instance.empty() ? 0 : ids_.For(instance);
  const auto setup = setups_.find(id);
  if (setup == setups_.end() ||
      setup->second.login != Setup::Login::kRunning) {
    return;
  }
  setup->second.updating = Text(status, "phase") == "updating";
  const auto address = Text(status, "authorization_url");
  if (!address.empty() && !setup->second.page) {
    setup->second.page = AgentSignInPage::Open(
        *profile_, address,
        base::BindOnce(&AgentProviders::OnSignInPage,
                       weak_factory_.GetWeakPtr(), id, setup->second.attempt));
    if (!setup->second.page) {
      CancelConnect(id);
      FailConnecting(id, KR_AGENT_SETUP_ERROR_OTHER,
                     "The provider's sign-in page isn't one that Krypton "
                     "opens.");
    }
  }
  Publish();
}

void AgentProviders::OnSignInPage(KrAgentProviderId id,
                                  unsigned attempt,
                                  std::optional<std::string> answer) {
  const auto setup = setups_.find(id);
  const auto* provider = Find(id);
  if (setup == setups_.end() || setup->second.attempt != attempt || !provider) {
    return;
  }
  if (!answer) {
    CancelConnect(id);
    return;
  }
  connection_->AnswerLogin(
      base::DictValue()
          .Set("provider", Text(*provider, "instance_id"))
          .Set("callback_url", *std::move(answer)),
      /*cancel=*/false);
}

bool AgentProviders::SetConsent(KrAgentProviderId id, bool allowed) {
  const auto* provider = Find(id);
  if (!provider || !krypton_agent::SetAgentProviderConsent(
                       *profile_, Text(*provider, "instance_id"),
                       provider::HasWebAccess(*provider), allowed,
                       provider::RunsInJob(*provider))) {
    return false;
  }
  setups_.erase(id);
  Publish();
  return true;
}

bool AgentProviders::SignIn(KrAgentProviderId id) {
  const auto* provider = Find(id);
  return provider && IsSet(*provider, "can_sign_in") &&
         connection_->Request(
             "auth.login",
             base::DictValue()
                 .Set("source", "settings")
                 .Set("provider", Text(*provider, "instance_id")),
             base::BindOnce(&AgentProviders::OnSignIn,
                            weak_factory_.GetWeakPtr()));
}

void AgentProviders::OnSignIn(Answer result) {
  if (result.has_value()) {
    Refresh(/*force=*/false);
  } else {
    error_ = result.error();
  }
  delegate_->OnProvidersChanged();
}

bool AgentProviders::UpdateComponent() {
  return connection_->UpdateComponent();
}

bool AgentProviders::Request(std::string method,
                             base::DictValue params,
                             Reply reply) {
  StayAwake();
  return connection_->Request(std::move(method), std::move(params),
                              std::move(reply));
}

uint32_t AgentProviders::availability() const {
  if (!ui_->has_bar_chat()) {
    return component_busy()    ? KR_AGENT_INSTALLING
           : component_ready() ? KR_AGENT_READY
                               : KR_AGENT_UNAVAILABLE;
  }
  if (!krypton_agent::PinnedAgentComponent() || failed_) {
    return KR_AGENT_UNAVAILABLE;
  }
  // Looking for a list that the profile remembers changes nothing for the
  // user.
  return connection_->downloading() || (providers_.empty() && asked_)
             ? KR_AGENT_INSTALLING
             : KR_AGENT_READY;
}

int32_t AgentProviders::download_progress() const {
  return component_busy() && !verifying()
             ? static_cast<int32_t>(connection_->progress() * 100)
             : -1;
}

bool AgentProviders::verifying() const {
  return component_busy() && connection_->verifying();
}

bool AgentProviders::component_busy() const {
  return connection_ && connection_->busy();
}

bool AgentProviders::component_ready() const {
  return connection_ && connection_->ready();
}

void AgentProviders::OnConnectionEvent(base::DictValue event) {
  const auto name = Text(event, "event");
  if (name == "provider.changed") {
    if (ui_->overview()) {
      Refresh(/*force=*/false);
    }
    return;
  }
  if (name == "providers.checked") {
    // The whole list, after one without the slow programs. A list that is asked
    // for now has them as well.
    if (auto* list = event.FindDict("data"); list && !asked_) {
      OnList(std::move(*list));
    }
    return;
  }
  if (name == "auth.status") {
    if (const auto* status = event.FindDict("data")) {
      OnLoginStatus(*status);
    }
    return;
  }
  if (name == "component.error") {
    current_ = asked_ = false;
    failed_ = true;
    error_ = Text(event, "message");
  } else if (name == "component.ready") {
    Refresh(/*force=*/false);
  }
  delegate_->OnProvidersChanged();
}

void AgentProviders::OnInventory(Answer result) {
  const auto* list =
      result.has_value() ? result->FindList("providers") : nullptr;
  std::vector<std::string> instances;
  std::vector<krypton_agent::ProviderLaunchRequest> requests;
  bool needs_authorization = list && list->empty();
  bool complete = list && !list->empty();
  if (list) {
    for (const auto& value : *list) {
      const auto* record = value.GetIfDict();
      const auto instance =
          record ? Text(*record, "instance_id") : std::string_view();
      if (!instance.empty() && instance.size() <= 256 &&
          !std::ranges::contains(instances, instance)) {
        instances.emplace_back(instance);
      } else {
        complete = false;
      }
      const auto mode =
          record ? Text(*record, "sandbox_mode") : std::string_view();
      if (mode == "app_container" || mode == "lpac" || mode == "job") {
        needs_authorization = true;
        if (auto launch = provider::LaunchRequest(*record);
            launch && requests.size() < kMaxInstances) {
          requests.push_back(std::move(*launch));
        } else {
          complete = false;
          LOG(WARNING) << "Krypton Agent provider authorization skipped "
                          "[invalid_launch_description]";
        }
      }
    }
  }
  if (!complete) {
    // Valid entries can still be authorized. An incomplete list cannot retire
    // a provider from the profile.
    instances.clear();
  }
  if (!needs_authorization || !connection_->AuthorizeProviders(
                                  std::move(instances), std::move(requests),
                                  base::BindOnce(&AgentProviders::OnList,
                                                 weak_factory_.GetWeakPtr()))) {
    OnList(std::move(result));
  }
}

void AgentProviders::OnList(Answer result) {
  asked_ = false;
  const auto* list =
      result.has_value() ? result->FindList("providers") : nullptr;
  if (list) {
    Adopt(*list);
    listed_ = current_ = true;
    failed_ = false;
    error_.clear();
    const bool complete =
        std::ranges::none_of(*list, [](const base::Value& value) {
          const auto* record = value.GetIfDict();
          return record && IsSet(*record, kChecking);
        });
    if (complete && ui_->has_bar_chat()) {
      krypton_agent::RememberProviders(*profile_->GetPrefs(), *list);
    }
  } else if (error_.empty()) {
    error_ = result.has_value() ? "The AI component sent no providers."
                                : result.error();
  }
  std::vector<KrAgentProviderId> waiting;
  for (const auto& [id, setup] : setups_) {
    if (setup.stage == KR_AGENT_SETUP_SIGNING_IN) {
      waiting.push_back(id);
    }
  }
  for (const auto id : waiting) {
    if (list) {
      ContinueConnecting(id);
    } else {
      FailConnecting(id, KR_AGENT_SETUP_ERROR_OTHER, error_);
    }
  }
  Publish();
  delegate_->OnProvidersListed(list != nullptr);
  delegate_->OnProvidersChanged();
}

void AgentProviders::Adopt(const base::ListValue& list) {
  AgentRecords next;
  int order = 0;
  for (const auto& value : list) {
    const auto* record = value.GetIfDict();
    const auto instance =
        record ? Text(*record, "instance_id") : std::string_view();
    if (instance.empty() || instance.size() > 256 ||
        next.size() >= kMaxInstances) {
      continue;
    }
    const auto id = ids_.For(instance);
    const auto* known = IsSet(*record, kChecking) ? Find(id) : nullptr;
    next.insert_or_assign(
        id, (known ? *known : *record).Clone().Set(provider::kOrder, order++));
  }
  providers_ = std::move(next);
}

bool AgentProviders::connecting() const {
  return std::ranges::any_of(setups_, [](const auto& entry) {
    return entry.second.stage != KR_AGENT_SETUP_FAILED;
  });
}

void AgentProviders::StayAwake() {
  // Without a chat in the search bar, the component runs while the panel is
  // open.
  if (ui_->has_bar_chat()) {
    idle_.Start(FROM_HERE, kIdleTime,
                base::BindOnce(&AgentProviders::Sleep, base::Unretained(this)));
  }
}

void AgentProviders::Sleep() {
  if (connecting()) {
    StayAwake();
    return;
  }
  idle_.Stop();
  connection_->Close();
  current_ = asked_ = false;
  delegate_->OnProvidersChanged();
}

}  // namespace krypton_ui
