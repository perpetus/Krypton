#include "chrome/browser/krypton_agent/confirmation_gate.h"

#include <utility>

#include "base/logging.h"
#include "chrome/common/actor_webui.mojom.h"
#include "net/base/url_util.h"

namespace krypton_agent {
namespace {
namespace mojom = actor::webui::mojom;

}  // namespace

ConfirmationGate::ConfirmationGate() = default;
ConfirmationGate::~ConfirmationGate() = default;

bool ConfirmationGate::IsWebNavigation(const GURL& url) {
  return url.is_valid() && url.SchemeIsHTTPOrHTTPS() && !url.has_username() &&
         !url.has_password();
}

void ConfirmationGate::LogDenial(std::string_view action) {
  LOG(WARNING) << "Krypton Agent denied an action requiring confirmation: "
               << action;
}

void ConfirmationGate::OnTabAddedToTask(actor::TaskId, const tabs::TabHandle&) {
}
void ConfirmationGate::OnTaskTabsVisibilityChanged(actor::TaskId, bool) {}

void ConfirmationGate::RequestToShowCredentialSelectionDialog(
    actor::TaskId,
    const base::flat_map<std::string, gfx::Image>&,
    const std::vector<actor_login::Credential>&,
    CredentialSelectedCallback callback) {
  LogDenial("credential selection");
  std::move(callback).Run(nullptr);
}

void ConfirmationGate::RequestToShowUserConfirmationDialog(
    actor::TaskId,
    const url::Origin& origin,
    bool for_sensitive_origin,
    UserConfirmationDialogCallback callback) {
  // The framework calls every page on this computer sensitive. The session has
  // asked the user about them before it gets this far.
  const bool granted = for_sensitive_origin &&
                       net::IsLocalhost(origin.GetURL()) && origin_check_ &&
                       origin_check_.Run(origin);
  if (!granted) {
    LogDenial("framework confirmation");
  }
  std::move(callback).Run(mojom::UserConfirmationDialogResponse::New(
      mojom::ConfirmationRequestResult::NewPermissionGranted(granted)));
}

void ConfirmationGate::RequestToConfirmNavigation(
    actor::TaskId,
    const url::Origin& origin,
    NavigationConfirmationCallback callback) {
  const bool granted = origin_check_ && origin_check_.Run(origin);
  if (!granted) {
    LogDenial("navigation");
  }
  std::move(callback).Run(mojom::NavigationConfirmationResponse::New(
      mojom::ConfirmationRequestResult::NewPermissionGranted(granted)));
}

void ConfirmationGate::RequestToShowAutofillSuggestionsDialog(
    actor::TaskId,
    std::vector<autofill::ActorFormFillingRequest>,
    base::WeakPtr<actor::AutofillSelectionDialogEventHandler>,
    AutofillSuggestionSelectedCallback callback) {
  LogDenial("autofill");
  std::move(callback).Run(nullptr);
}

void ConfirmationGate::RequestToShowGmailOtpOptInDialog(
    actor::TaskId,
    GmailOtpOptInCallback callback) {
  LogDenial("one-time code opt-in");
  std::move(callback).Run(mojom::GmailOtpOptInResult::NewResponse(
      mojom::GmailOtpOptInResponse::New(false)));
}

void ConfirmationGate::RequestToShowGmailOtpConfirmationDialog(
    actor::TaskId,
    const std::string&,
    GmailOtpConfirmationCallback callback) {
  LogDenial("one-time code");
  std::move(callback).Run(mojom::GmailOtpConfirmationResult::NewResponse(
      mojom::GmailOtpConfirmationResponse::New(false)));
}

}  // namespace krypton_agent
