#ifndef CHROME_BROWSER_KRYPTON_AGENT_CONFIRMATION_GATE_H_
#define CHROME_BROWSER_KRYPTON_AGENT_CONFIRMATION_GATE_H_

#include <string_view>
#include <utility>

#include "base/functional/callback.h"
#include "chrome/browser/actor/actor_task_delegate.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace krypton_agent {

// Answers what the actor framework asks on its own. Everything that the user
// has to decide goes through the session's questions instead.
class ConfirmationGate final : public actor::ActorTaskDelegate {
 public:
  using OriginCheck = base::RepeatingCallback<bool(const url::Origin&)>;

  ConfirmationGate();
  ~ConfirmationGate() override;

  // Says whether a navigation that the session has let pass may also commit.
  // Without one the answer is no.
  void SetOriginCheck(OriginCheck check) { origin_check_ = std::move(check); }

  static bool IsWebNavigation(const GURL& url);
  // A page tried to give the agent orders, so the chat asks more often.
  void FlagPageInstructions() { flagged_ = true; }
  bool requires_confirmation() const { return flagged_; }
  static void LogDenial(std::string_view action);

  void OnTabAddedToTask(actor::TaskId, const tabs::TabHandle&) override;
  void OnTaskTabsVisibilityChanged(actor::TaskId, bool) override;
  void RequestToShowCredentialSelectionDialog(
      actor::TaskId,
      const base::flat_map<std::string, gfx::Image>&,
      const std::vector<actor_login::Credential>&,
      CredentialSelectedCallback callback) override;
  void RequestToShowUserConfirmationDialog(
      actor::TaskId,
      const url::Origin&,
      bool,
      UserConfirmationDialogCallback callback) override;
  void RequestToConfirmNavigation(actor::TaskId,
                                  const url::Origin&,
                                  NavigationConfirmationCallback) override;
  void RequestToShowAutofillSuggestionsDialog(
      actor::TaskId,
      std::vector<autofill::ActorFormFillingRequest>,
      base::WeakPtr<actor::AutofillSelectionDialogEventHandler>,
      AutofillSuggestionSelectedCallback callback) override;
  void RequestToShowGmailOtpOptInDialog(
      actor::TaskId,
      GmailOtpOptInCallback callback) override;
  void RequestToShowGmailOtpConfirmationDialog(
      actor::TaskId,
      const std::string&,
      GmailOtpConfirmationCallback callback) override;

  base::WeakPtr<actor::ActorTaskDelegate> GetWeakPtr() {
    return weak_factory_.GetWeakPtr();
  }

 private:
  OriginCheck origin_check_;
  bool flagged_ = false;
  base::WeakPtrFactory<ConfirmationGate> weak_factory_{this};
};

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_CONFIRMATION_GATE_H_
