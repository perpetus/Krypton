// Copyright 2027 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_AGENT_REQUESTS_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_AGENT_REQUESTS_H_

#include <map>
#include <set>
#include <string>
#include <string_view>

#include "base/functional/callback.h"
#include "base/memory/raw_ref.h"
#include "base/values.h"
#include "chrome/browser/krypton_agent/programs/program_identity.h"
#include "chrome/browser/krypton_agent/session_options.h"
#include "krypton_ui/abi/core/types.h"

class Profile;
struct KrShellUI;

namespace krypton_agent {
enum class ProgramAnswer;
}

namespace krypton_ui {

class AgentUi;

// Who asks. A program has the number of its connection and a name.
struct AgentAsker {
  KrAgentRecordId connection = 0;
  std::string name = "The chat";
};

// What the chat, or a program outside of the browser, may only do once the user
// has agreed.
class AgentRequests {
 public:
  using Decision = base::OnceCallback<void(bool)>;
  using SignInAnswer = base::OnceCallback<void(krypton_agent::SignInDecision)>;
  using ConnectAnswer = base::OnceCallback<void(krypton_agent::ProgramAnswer)>;
  using Asker = AgentAsker;

  class Delegate {
   public:
    // A request came, or was answered.
    virtual void OnRequestsChanged() = 0;
    // The user won't do the step that the agent left to them.
    virtual void OnHandoffDeclined() = 0;

   protected:
    virtual ~Delegate() = default;
  };

  // The requests of programs show without the chat.
  enum class Of { kChat, kPrograms };
  AgentRequests(Profile& profile, AgentUi& ui, Delegate& delegate, Of of);
  // Declines what still waits.
  ~AgentRequests();

  AgentRequests(const AgentRequests&) = delete;
  AgentRequests& operator=(const AgentRequests&) = delete;

  // `action` has the words that the user reads (krypton_agent::Question), and
  // the address where it opens one.
  void AskAction(const base::DictValue& action,
                 Decision decision,
                 const Asker& asker = {});
  // `reason` says what only the user can do, on the page with this title.
  void AskHandoff(std::string_view reason,
                  std::string_view page,
                  Decision decision,
                  const Asker& asker = {});
  void AskSignIn(std::string site,
                 SignInAnswer answer,
                 const Asker& asker = {});
  // Whether the program may use the browser at all.
  void AskConnect(const krypton_agent::ProgramIdentity& program,
                  ConnectAnswer answer,
                  const Asker& asker);

  bool Has(KrAgentRecordId id) const { return requests_.contains(id); }
  KrResult Respond(KrAgentRecordId id, uint32_t decision);
  void Clear();
  // Declines what this connection still asks.
  void Clear(KrAgentRecordId connection);
  // Shows the chat's requests, now that it's on screen.
  void Publish();

  bool empty() const { return requests_.empty(); }

 private:
  struct Request {
    uint32_t kind;
    uint32_t flags = 0;
    std::string title;
    std::string detail;
    std::string target;
    // The origin that "always allow" adds to the list.
    std::string always_allow;
    KrAgentRecordId connection = 0;
    // One of them.
    Decision decision;
    SignInAnswer sign_in_answer;
    ConnectAnswer connect_answer;
  };

  static void Decline(Request request);
  const KrShellUI* Surface() const;

  // Whether the user can see a request now, or will once the chat opens.
  bool CanAsk() const;
  void Add(Request request);
  void Upsert(KrAgentRecordId id, const Request& request);
  void Remove(KrAgentRecordId id);

  const raw_ref<Profile> profile_;
  const raw_ref<AgentUi> ui_;
  const raw_ref<Delegate> delegate_;
  const Of of_;
  std::map<KrAgentRecordId, Request> requests_;
  std::set<KrAgentRecordId> published_;
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_AGENT_REQUESTS_H_
