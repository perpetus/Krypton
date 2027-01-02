// Copyright 2027 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_AGENT_SKILLS_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_AGENT_SKILLS_H_

#include <memory>
#include <optional>
#include <string_view>

#include "base/functional/callback.h"
#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "base/values.h"
#include "chrome/browser/krypton_agent/helper_answer.h"
#include "chrome/browser/ui/krypton_ui/agent_records.h"
#include "krypton_ui/abi/agent.h"

class BrowserWindowInterface;

namespace base {
class FilePath;
}

namespace krypton_agent {
class SkillImportPicker;
}

namespace krypton_ui {

class AgentProviders;

// The instructions that the user can add for the assistant's providers.
class AgentSkills {
 public:
  // Runs after a change, with why the component refused it or nothing.
  using Changed = base::RepeatingCallback<void(std::string_view problem)>;

  AgentSkills(BrowserWindowInterface& window,
              AgentUi& ui,
              AgentProviders& providers,
              Changed changed);
  ~AgentSkills();

  AgentSkills(const AgentSkills&) = delete;
  AgentSkills& operator=(const AgentSkills&) = delete;

  void Refresh();
  // The user turned AI off.
  void Reset();

  bool Import(bool archive);
  // One of the commands that change a skill.
  bool Change(const KrAgentCommand& command);

 private:
  void OnList(krypton_agent::HelperAnswer result);
  void Publish(AgentRecords next);
  void OnPicked(base::FilePath path);
  void OnChanged(krypton_agent::HelperAnswer result);

  const raw_ref<BrowserWindowInterface> window_;
  const raw_ref<AgentUi> ui_;
  const raw_ref<AgentProviders> providers_;
  const Changed changed_;
  std::unique_ptr<krypton_agent::SkillImportPicker> picker_;
  AgentIds ids_;
  AgentRecords skills_;
  base::WeakPtrFactory<AgentSkills> weak_factory_{this};
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_AGENT_SKILLS_H_
