// Copyright 2027 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_AGENT_PROGRAMS_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_AGENT_PROGRAMS_H_

#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "base/values.h"
#include "chrome/browser/krypton_agent/launch_authorization.h"
#include "chrome/browser/krypton_agent/programs/program_prefs.h"
#include "chrome/browser/krypton_agent/programs/programs.h"
#include "chrome/browser/krypton_agent/skill_import_picker.h"
#include "chrome/browser/ui/krypton_ui/agent_records.h"
#include "chrome/browser/ui/krypton_ui/agent_requests.h"
#include "krypton_ui/abi/agent_programs.h"

class BrowserWindowInterface;
class PrefService;

namespace krypton_ui {

class AgentChat;
class AgentProviders;
class AgentUi;

// The user's own agent programs in one window: the card that hands them a task,
// what they ask, who uses the browser, and the list in the settings.
class AgentPrograms final : public krypton_agent::ProgramWindow,
                            public AgentRequests::Delegate {
 public:
  AgentPrograms(BrowserWindowInterface& window,
                AgentUi& ui,
                AgentProviders& providers,
                AgentChat& chat);
  ~AgentPrograms() override;

  AgentPrograms(const AgentPrograms&) = delete;
  AgentPrograms& operator=(const AgentPrograms&) = delete;

  // The interface takes calls from now on, or the user turned AI on or off.
  void Update();
  // A choice of the user changed.
  void OnPrefsChanged();
  void OnProvidersListed(bool listed);
  // The small model thinks that one of the programs fits better, for `reason`.
  void Suggest(const std::string& reason);

  KrResult Act(const KrAgentProgramAction* action);
  AgentRequests& requests() { return requests_; }

 private:
  struct Card {
    KrAgentRecordId id = 0;
    uint32_t flags = 0;
    KrAgentRecordId program = 0;
    std::string reason;
    std::string task;
    base::FilePath folder;
  };
  // A program that can start, by the ID of its provider.
  struct Startable {
    KrAgentRecordId id = 0;
    std::string name;
    std::string icon;
    krypton_agent::ProviderProgram program;
  };
  enum class Change { kRuns, kFailed };

  // krypton_agent::ProgramWindow:
  BrowserWindowInterface& browser() override;
  void AskAboutProgram(
      int connection,
      const krypton_agent::ProgramIdentity& program,
      base::OnceCallback<void(krypton_agent::ProgramAnswer)> answer) override;
  void BindQuestions(int connection,
                     const std::string& program,
                     krypton_agent::SessionOptions& options) override;
  void DropQuestions(int connection) override;
  void OnConnectionsChanged() override;
  // AgentRequests::Delegate:
  void OnRequestsChanged() override {}
  void OnHandoffDeclined() override {}

  PrefService& prefs() const;
  bool enabled() const;
  // The installed programs that Krypton knows.
  std::vector<Startable> Installed() const;
  const Startable* FindProgram(const std::vector<Startable>& programs,
                               KrAgentRecordId id) const;

  void Offer(std::string task, std::string reason, uint32_t flags);
  void ShowCard();
  void HideCard();
  bool Start(const KrAgentProgramAction& action);
  void OnStarted(KrAgentRecordId card, std::string name, bool started);
  bool ChooseFolder(KrAgentRecordId card);
  void OnFolder(KrAgentRecordId card, base::FilePath folder);

  void List();
  void OnIdentified(
      std::vector<std::pair<std::string, krypton_agent::ProgramIdentity>>
          found);
  void PublishList();
  bool ChangeTools(KrAgentRecordId id, bool add);
  void OnToolsChanged(std::string path, bool add, bool done);
  // The allowed program that the interface knows by this ID.
  std::optional<krypton_agent::AllowedProgram> FindAllowed(
      KrAgentRecordId id) const;
  bool SetAccess(const KrAgentProgramAction& action);
  bool Forget(KrAgentRecordId id);
  void CopySetup();

  const raw_ref<BrowserWindowInterface> window_;
  const raw_ref<AgentUi> ui_;
  const raw_ref<AgentProviders> providers_;
  const raw_ref<AgentChat> chat_;
  AgentRequests requests_;
  bool added_ = false;

  std::optional<Card> card_;
  KrAgentRecordId last_card_ = 0;
  // An offer that waits for the list of programs.
  std::optional<Card> waiting_;
  // The chat where the user wants no more offers.
  KrAgentRecordId settled_chat_ = 0;
  krypton_agent::SkillImportPicker folder_picker_;

  // The connections as the interface knows them.
  std::map<int, base::DictValue> published_;

  // The settings, once they were on screen.
  bool listing_ = false;
  AgentIds ids_;  // By path or, for a program that isn't there, by key.
  std::map<std::string, krypton_agent::ProgramIdentity> identities_;
  std::map<std::string, Change> changes_;

  base::WeakPtrFactory<AgentPrograms> weak_factory_{this};
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_AGENT_PROGRAMS_H_
