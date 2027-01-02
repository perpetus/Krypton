// Copyright 2027 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_AGENT_PROVIDERS_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_AGENT_PROVIDERS_H_

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "base/functional/callback.h"
#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/values.h"
#include "build/build_config.h"
#include "chrome/browser/krypton_agent/helper_answer.h"
#include "chrome/browser/ui/krypton_ui/agent_records.h"
#include "chrome/browser/ui/krypton_ui/agent_sign_in_page.h"
#include "krypton_ui/abi/agent.h"

#if BUILDFLAG(IS_WIN)
#include "chrome/browser/krypton_agent/codex_runtime.h"
#include "chrome/browser/krypton_agent/programs/program_login.h"
#endif

class Profile;

namespace krypton_agent {
class PanelConnection;
}

namespace krypton_ui {

// What can answer the user: the provider list of the assistant's component,
// and connecting a provider for the first time.
class AgentProviders {
 public:
  class Delegate {
   public:
    // Something that the assistant's state shows has changed.
    virtual void OnProvidersChanged() = 0;
    // The component sent its list, or couldn't.
    virtual void OnProvidersListed(bool listed) = 0;

   protected:
    virtual ~Delegate() = default;
  };

  AgentProviders(Profile& profile, AgentUi& ui, Delegate& delegate);
  ~AgentProviders();

  AgentProviders(const AgentProviders&) = delete;
  AgentProviders& operator=(const AgentProviders&) = delete;

  // Shows the providers that the profile remembers. Finding out what is there
  // now takes the component, which waits for the user.
  void Restore();
  // The user is about to ask something. False when no list will come.
  bool Prepare();
  // `force` makes the component look again for programs and accounts.
  bool Refresh(bool force);
  // The user turned AI off.
  void Reset();

  void Publish();

  const base::DictValue* Find(KrAgentProviderId id) const;
  const AgentRecords& records() const { return providers_; }
  KrAgentProviderId IdOf(std::string_view instance);
  // Zero for a provider that was never listed.
  KrAgentProviderId KnownId(std::string_view instance) const;
  base::ListValue Instances() const;
  // Whether the list says how to start the providers.
  bool listed() const { return listed_; }
  // Why `provider` can't answer yet. Empty when it can.
  std::string_view ProblemWith(const base::DictValue& provider) const;

  // Lets the user sign in where that's missing, and records their consent.
  bool Connect(KrAgentProviderId id);
  bool CancelConnect(KrAgentProviderId id);
  bool SetConsent(KrAgentProviderId id, bool allowed);
  bool SignIn(KrAgentProviderId id);
  bool UpdateComponent();

  // Sends the component a request about its settings.
  using Answer = krypton_agent::HelperAnswer;
  using Reply = krypton_agent::HelperReply;
  bool Request(std::string method, base::DictValue params, Reply reply);

  // KrAgentAvailability, while AI is on.
  uint32_t availability() const;
  // 0 to 100 while the component downloads, and -1 otherwise.
  int32_t download_progress() const;
  bool verifying() const;
  bool component_busy() const;
  bool component_ready() const;
  const std::string& error() const { return error_; }

 private:
  struct Setup {
    enum class Login { kNone, kRunning, kDone };
    uint32_t stage = KR_AGENT_SETUP_SIGNING_IN;
    uint32_t error = KR_AGENT_SETUP_ERROR_OTHER;
    Login login = Login::kNone;
    unsigned attempt = 0;
    base::TimeTicks started;
    // What the component said about a failure.
    std::string reason;
    // The provider's program updates itself first.
    bool updating = false;
#if BUILDFLAG(IS_WIN)
    // Fetches the program for a user who doesn't have it, once.
    std::unique_ptr<krypton_agent::CodexRuntime> runtime;
    bool fetched = false;
    // The sign-in of programs that have a command for it.
    std::unique_ptr<krypton_agent::ProgramLogin> own_login;
#endif
    int progress = -1;
    std::unique_ptr<AgentSignInPage> page;
  };

  void OnConnectionEvent(base::DictValue event);
  void OnInventory(Answer result);
  void OnList(Answer result);
  void Adopt(const base::ListValue& list);
  void ContinueConnecting(KrAgentProviderId id);
  void FailConnecting(KrAgentProviderId id,
                      KrAgentSetupError error,
                      std::string_view reason = {});
#if BUILDFLAG(IS_WIN)
  void FetchProgram(KrAgentProviderId id);
  void OnProgramFetched(KrAgentProviderId id,
                        krypton_agent::CodexRuntime::Result result);
  // False for a program whose sign-in the component knows.
  bool StartOwnLogin(KrAgentProviderId id, const base::DictValue& provider);
  void OnOwnLogin(KrAgentProviderId id,
                  krypton_agent::ProgramLogin::Result result);
#endif
  void OnLogin(KrAgentProviderId id, unsigned attempt, Answer result);
  void OnLoginStatus(const base::DictValue& status);
  void OnSignInPage(KrAgentProviderId id,
                    unsigned attempt,
                    std::optional<std::string> answer);
  void OnSignIn(Answer result);
  bool connecting() const;
  void StayAwake();
  void Sleep();

  const raw_ref<Profile> profile_;
  const raw_ref<AgentUi> ui_;
  const raw_ref<Delegate> delegate_;
  // None in a private or guest window.
  std::unique_ptr<krypton_agent::PanelConnection> connection_;
  AgentIds ids_;
  AgentRecords providers_;
  AgentRecords published_;
  std::map<KrAgentProviderId, Setup> setups_;
  std::string error_;
  unsigned attempts_ = 0;
  // The component sent a list since AI was turned on, and its process that
  // sent it still runs.
  bool listed_ = false;
  bool current_ = false;
  bool asked_ = false;
  bool failed_ = false;
  base::OneShotTimer idle_;
  base::WeakPtrFactory<AgentProviders> weak_factory_{this};
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_AGENT_PROVIDERS_H_
