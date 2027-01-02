#include "chrome/browser/krypton_agent/panel_connection.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/task/bind_post_task.h"
#include "base/time/time.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/krypton_agent/helper_protocol.h"
#include "chrome/browser/krypton_agent/sidecar_process.h"
#include "chrome/browser/profiles/profile.h"
#include "components/os_crypt/async/browser/os_crypt_async.h"
#include "components/os_crypt/async/common/encryptor.h"
#include "content/public/browser/storage_partition.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"

namespace krypton_agent {
namespace {

// The user has five minutes for the sign-in itself. Before it, a program can
// update itself.
constexpr base::TimeDelta kLoginLimit = base::Minutes(10);

constexpr char kNotStarted[] = "The AI component could not start.";
constexpr char kStopped[] = "The AI component stopped.";
constexpr char kNoAnswer[] = "The AI component did not answer in time.";
constexpr char kNoReason[] = "The AI component could not do that.";
constexpr char kOtherVersion[] =
    "The AI component does not fit this version of Krypton.";

std::string_view ReasonFor(AgentComponent::Error error) {
  switch (error) {
    case AgentComponent::Error::kDisabled:
      return "AI is turned off.";
    case AgentComponent::Error::kNoPinnedRelease:
      return "This version of Krypton has no AI component.";
    case AgentComponent::Error::kBusy:
      return "The AI component is still being prepared.";
    case AgentComponent::Error::kDirectory:
      return "Krypton could not write to the folder of the AI component.";
    case AgentComponent::Error::kDownload:
      return "The AI component could not be downloaded.";
    case AgentComponent::Error::kVerification:
      return "The file of the AI component is damaged or not the expected one.";
  }
}

}  // namespace

PanelConnection::PanelConnection(Profile& profile, Events events)
    : profile_(profile), events_(std::move(events)) {}
PanelConnection::~PanelConnection() = default;

bool PanelConnection::Request(std::string method,
                              base::DictValue params,
                              Reply reply) {
  if (!profile_->IsRegularProfile() || !IsProductionAgentEnabled() ||
      !PinnedAgentComponent() || queue_.size() >= 16 || !reply ||
      (method != "providers.list" && method != "providers.refresh" &&
       method != "providers.authorize" && method != "auth.login" &&
       !method.starts_with("skills."))) {
    return false;
  }
  queue_.push_back({std::move(method), std::move(params), std::move(reply)});
  if (hello_) {
    Dispatch();
  } else if (!process_ && !installing_) {
    Connect();
  }
  return true;
}

bool PanelConnection::AuthorizeProviders(
    std::vector<std::string> instances,
    std::vector<ProviderLaunchRequest> requests,
    Reply reply) {
  if (!hello_ || !process_ || profile_token_.empty() || preparing_providers_ ||
      !IsProductionAgentEnabled()) {
    return false;
  }
  preparing_providers_ = process_->AuthorizeProviders(
      profile_token_, std::move(instances), std::move(requests),
      base::BindOnce(&PanelConnection::OnProvidersPrepared,
                     weak_factory_.GetWeakPtr(), std::move(reply)));
  return preparing_providers_;
}

void PanelConnection::OnProvidersPrepared(Reply reply, base::DictValue params) {
  preparing_providers_ = false;
  queue_.push_front(
      {"providers.authorize", std::move(params), std::move(reply)});
  Dispatch();
}

bool PanelConnection::UpdateComponent() {
  if (!profile_->IsRegularProfile() || !IsProductionAgentEnabled() ||
      !PinnedAgentComponent() || installing_ || !queue_.empty()) {
    return false;
  }
  Close();
  EnsureComponent(/*download=*/true);
  return true;
}

void PanelConnection::Connect() {
  EnsureComponent(downloads_component_);
}

void PanelConnection::EnsureComponent(bool download) {
  installing_ = true;
  component_.Ensure(
      download ? profile_->GetDefaultStoragePartition()
                     ->GetURLLoaderFactoryForBrowserProcess()
               : nullptr,
      base::BindPostTaskToCurrentDefault(base::BindOnce(
          &PanelConnection::OnComponent, weak_factory_.GetWeakPtr())),
      base::BindRepeating(&PanelConnection::OnProgress,
                          weak_factory_.GetWeakPtr()));
  Changed();
}

void PanelConnection::OnProgress(bool verifying, double progress) {
  verifying_ = verifying;
  downloading_ |= !verifying;
  progress_ = progress;
  Changed();
}

void PanelConnection::OnComponent(
    base::expected<base::FilePath, AgentComponent::Error> path) {
  installing_ = false;
  downloading_ = false;
  verifying_ = false;
  const auto* pin = PinnedAgentComponent();
  if (!path || !pin || !IsProductionAgentEnabled()) {
    Fail(path.has_value() ? std::string_view(kNotStarted)
                          : ReasonFor(path.error()));
    return;
  }
  verified_ = true;
  process_ = SidecarProcess::Start(
      *path, *pin, std::nullopt,
      base::BindRepeating(&PanelConnection::OnMessage,
                          weak_factory_.GetWeakPtr()),
      base::BindOnce(&PanelConnection::Fail, weak_factory_.GetWeakPtr(),
                     kStopped),
      base::BindOnce(&PanelConnection::OnReady, weak_factory_.GetWeakPtr()));
  if (!process_) {
    Fail(kNotStarted);
    return;
  }
  timeout_.Start(FROM_HERE, base::Seconds(20),
                 base::BindOnce(&PanelConnection::Fail,
                                weak_factory_.GetWeakPtr(), kNoAnswer));
  Changed();
}

void PanelConnection::OnReady(base::DictValue authorization) {
  auto* crypt = g_browser_process->os_crypt_async();
  if (!authorization.empty() || !crypt || !IsProductionAgentEnabled()) {
    Fail(kNotStarted);
    return;
  }
  crypt->GetInstance(base::BindOnce(&PanelConnection::OnEncryptor,
                                    weak_factory_.GetWeakPtr()));
}

void PanelConnection::OnEncryptor(
    scoped_refptr<os_crypt_async::Encryptor> encryptor) {
  if (!IsProductionAgentEnabled() ||
      !HistoryTaskRunner()->PostTaskAndReplyWithResult(
          FROM_HERE,
          base::BindOnce(&PrepareSettingsContext, profile_->GetPath(),
                         std::move(encryptor)),
          base::BindOnce(&PanelConnection::OnContext,
                         weak_factory_.GetWeakPtr()))) {
    Fail(kNotStarted);
  }
}

void PanelConnection::OnContext(std::optional<HistoryContext> context) {
  const auto* pin = PinnedAgentComponent();
  if (context) {
    profile_token_ = context->profile_token;
  }
  if (!context || !pin || !IsProductionAgentEnabled() ||
      !Send("b-panel-hello", "hello",
            base::DictValue()
                .Set("protocol_version", kHelperProtocol)
                .Set("profile_token", std::move(context->profile_token))
                .Set("diagnostics", pin->unsigned_development)
                .Set("credentials",
                     base::DictValue().Set(
                         "key", std::move(context->credential_key))))) {
    Fail(kNotStarted);
  }
}

void PanelConnection::OnMessage(base::DictValue message) {
  const auto* type = message.FindString("type");
  const auto* id = message.FindString("id");
  const auto* result = message.FindDict("result");
  if (!type || !IsProductionAgentEnabled()) {
    Fail(kStopped);
    return;
  }
  if (!hello_) {
    const auto* pin = PinnedAgentComponent();
    if (*type != "response" || !id || *id != "b-panel-hello" || !pin ||
        !result || !IsHelperWelcome(*result, pin->version)) {
      Fail(kOtherVersion);
      return;
    }
    hello_ = true;
    timeout_.Stop();
    if (queue_.empty()) {
      events_.Run(base::DictValue().Set("event", "component.ready"));
    }
    Dispatch();
    return;
  }
  if (*type == "event") {
    const auto* event = message.FindString("event");
    if (event &&
        (*event == "provider.changed" || *event == "providers.checked" ||
         *event == "auth.status")) {
      events_.Run(std::move(message));
    }
    return;
  }
  if (*type != "response" || !id || *id != request_id_ || queue_.empty()) {
    return;
  }
  timeout_.Stop();
  request_id_.clear();
  auto reply = std::move(queue_.front().reply);
  queue_.pop_front();
  auto weak = weak_factory_.GetWeakPtr();
  if (result) {
    std::move(reply).Run(result->Clone());
  } else {
    const auto* error = message.FindDict("error");
    const auto* reason = error ? error->FindString("message") : nullptr;
    std::move(reply).Run(
        base::unexpected(reason && !reason->empty() ? *reason : kNoReason));
  }
  if (weak) {
    weak->Dispatch();
  }
}

void PanelConnection::Dispatch() {
  if (!hello_ || preparing_providers_ || queue_.empty() ||
      !request_id_.empty()) {
    return;
  }
  auto& request = queue_.front();
  request_id_ = base::StrCat({"b-panel-", base::NumberToString(++sequence_)});
  if (!Send(request_id_, request.method, std::move(request.params))) {
    Fail(kStopped);
    return;
  }
  timeout_.Start(
      FROM_HERE,
      request.method == "auth.login" ? kLoginLimit : base::Seconds(20),
      base::BindOnce(&PanelConnection::Fail, weak_factory_.GetWeakPtr(),
                     kNoAnswer));
}

void PanelConnection::AnswerLogin(base::DictValue params, bool cancel) {
  if (hello_) {
    // Nobody waits for the reply: the login itself ends with the outcome.
    Send(base::StrCat({"b-login-", base::NumberToString(++sequence_)}),
         cancel ? "auth.cancel" : "auth.callback", std::move(params));
  }
}

bool PanelConnection::Send(std::string_view id,
                           std::string_view method,
                           base::DictValue params) {
  return process_ &&
         process_->Send(HelperRequest(id, method, std::move(params)));
}

void PanelConnection::Close() {
  weak_factory_.InvalidateWeakPtrs();
  timeout_.Stop();
  component_.Cancel();
  process_.reset();
  queue_.clear();
  request_id_.clear();
  profile_token_.clear();
  preparing_providers_ = false;
  hello_ = false;
  installing_ = false;
  downloading_ = false;
  verifying_ = false;
  verified_ = false;
  progress_ = 0;
}

void PanelConnection::Fail(std::string_view reason) {
  auto queue = std::move(queue_);
  Close();
  auto weak = weak_factory_.GetWeakPtr();
  events_.Run(
      base::DictValue().Set("event", "component.error").Set("message", reason));
  for (auto& request : queue) {
    if (!weak) {
      return;
    }
    std::move(request.reply).Run(base::unexpected(std::string(reason)));
  }
}

void PanelConnection::Changed() {
  events_.Run(base::DictValue().Set("event", "component.changed"));
}

}  // namespace krypton_agent
