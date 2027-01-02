// Copyright 2027 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/agent_skills.h"

#include <utility>
#include <vector>

#include "base/compiler_specific.h"
#include "base/containers/span.h"
#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/task/bind_post_task.h"
#include "chrome/browser/krypton_agent/skill_import_picker.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/krypton_ui/agent_providers.h"
#include "components/tabs/public/tab_interface.h"
#include "krypton_ui/abi/ui.h"

namespace krypton_ui {

using krypton_agent::SkillImportPicker;
using records::Flag;
using records::IsSet;
using records::Text;
using records::ToKr;

namespace {

const char* MethodFor(uint32_t command) {
  switch (command) {
    case KR_AGENT_COMMAND_SAVE_SKILL:
      return "skills.save";
    case KR_AGENT_COMMAND_SET_SKILL_PROVIDERS:
      return "skills.set_providers";
    case KR_AGENT_COMMAND_RESET_SKILL:
      return "skills.reset";
    case KR_AGENT_COMMAND_REMOVE_SKILL:
      return "skills.remove";
    case KR_AGENT_COMMAND_APPROVE_SKILL:
      return "skills.approve";
    default:
      return nullptr;
  }
}

}  // namespace

AgentSkills::AgentSkills(BrowserWindowInterface& window,
                         AgentUi& ui,
                         AgentProviders& providers,
                         Changed changed)
    : window_(window),
      ui_(ui),
      providers_(providers),
      changed_(std::move(changed)) {}

AgentSkills::~AgentSkills() = default;

void AgentSkills::Refresh() {
  if (const auto* ui = ui_->chat();
      KR_HAS_SLOT(ui, KrShellUI, upsert_agent_skill) &&
      ui->upsert_agent_skill) {
    providers_->Request(
        "skills.list",
        base::DictValue().Set("instances", providers_->Instances()),
        base::BindOnce(&AgentSkills::OnList, weak_factory_.GetWeakPtr()));
  }
}

void AgentSkills::Reset() {
  picker_.reset();
  Publish({});
}

void AgentSkills::OnList(krypton_agent::HelperAnswer result) {
  const auto* list = result.has_value() ? result->FindList("skills") : nullptr;
  if (!list) {
    return;
  }
  AgentRecords next;
  for (const auto& value : *list) {
    const auto* skill = value.GetIfDict();
    if (const auto name = skill ? Text(*skill, "id") : std::string_view();
        !name.empty()) {
      next.insert_or_assign(ids_.For(name), skill->Clone());
    }
  }
  Publish(std::move(next));
}

void AgentSkills::Publish(AgentRecords next) {
  const auto* ui = ui_->chat();
  if (!ui) {
    return;
  }
  records::Reconcile(
      skills_, std::move(next),
      [this, ui](KrAgentRecordId id, const base::DictValue& skill) {
        if (!KR_HAS_SLOT(ui, KrShellUI, upsert_agent_skill) ||
            !ui->upsert_agent_skill) {
          return;
        }
        std::vector<KrAgentProviderId> enabled;
        if (const auto* instances = skill.FindList("enabled_instances")) {
          for (const auto& value : *instances) {
            const auto* instance = value.GetIfString();
            if (const auto provider =
                    instance ? providers_->KnownId(*instance) : 0) {
              enabled.push_back(provider);
            }
          }
        }
        const auto origin = Text(skill, "origin");
        const KrAgentSkill row{
            .struct_size = sizeof(KrAgentSkill),
            .id = id,
            .origin = static_cast<uint32_t>(
                origin == "built-in"   ? KR_AGENT_SKILL_BUILT_IN
                : origin == "imported" ? KR_AGENT_SKILL_IMPORTED
                                       : KR_AGENT_SKILL_USER),
            .flags = Flag(IsSet(skill, "edited"), KR_AGENT_SKILL_EDITED) |
                     Flag(IsSet(skill, "needs_review") ||
                              Text(skill, "hash_state") == "changed",
                          KR_AGENT_SKILL_NEEDS_REVIEW) |
                     Flag(IsSet(skill, "plugin"), KR_AGENT_SKILL_PLUGIN),
            .name = ToKr(Text(skill, "name")),
            .description = ToKr(Text(skill, "description")),
            .instructions = ToKr(Text(skill, "instructions")),
            .ignored = ToKr(Text(skill, "ignored")),
            .enabled = enabled.data(),
            .enabled_count = enabled.size()};
        ui->upsert_agent_skill(ui->self, &row);
      },
      [ui](KrAgentRecordId id) {
        if (KR_HAS_SLOT(ui, KrShellUI, remove_agent_skill) &&
            ui->remove_agent_skill) {
          ui->remove_agent_skill(ui->self, id);
        }
      });
}

bool AgentSkills::Import(bool archive) {
  auto* tab = window_->GetActiveTabInterface();
  if (!tab || !tab->GetContents() || !providers_->component_ready() ||
      picker_) {
    return false;
  }
  picker_ = std::make_unique<SkillImportPicker>();
  const bool open =
      picker_->Open(*tab->GetContents(),
                    archive ? SkillImportPicker::Kind::kZip
                            : SkillImportPicker::Kind::kFolder,
                    base::BindPostTaskToCurrentDefault(base::BindOnce(
                        &AgentSkills::OnPicked, weak_factory_.GetWeakPtr())));
  if (!open) {
    picker_.reset();
  }
  return open;
}

void AgentSkills::OnPicked(base::FilePath path) {
  if (std::exchange(picker_, nullptr) && !path.empty()) {
    providers_->Request(
        "skills.import", base::DictValue().Set("path", path.AsUTF8Unsafe()),
        base::BindOnce(&AgentSkills::OnChanged, weak_factory_.GetWeakPtr()));
  }
}

bool AgentSkills::Change(const KrAgentCommand& command) {
  const char* method = MethodFor(command.kind);
  const auto* skill = records::Find(skills_, command.id);
  const bool saves = command.kind == KR_AGENT_COMMAND_SAVE_SKILL;
  if (!method || (!skill && !(saves && command.id == 0))) {
    return false;
  }
  auto params = base::DictValue().Set("id", skill ? Text(*skill, "id") : "new");
  if (saves || command.kind == KR_AGENT_COMMAND_SET_SKILL_PROVIDERS) {
    base::ListValue instances;
    for (const auto id : UNSAFE_BUFFERS(
             base::span(command.providers, command.provider_count))) {
      const auto* provider = providers_->Find(id);
      if (!provider) {
        return false;
      }
      instances.Append(Text(*provider, "instance_id"));
    }
    params.Set("instances", std::move(instances));
    // With the whole list, a built-in skill can be off for one that has it by
    // default.
    params.Set("all_instances", providers_->Instances());
  }
  if (saves) {
    params.Set("name", Text(command.name));
    params.Set("description", Text(command.description));
    params.Set("instructions", Text(command.text));
  }
  return providers_->Request(
      method, std::move(params),
      base::BindOnce(&AgentSkills::OnChanged, weak_factory_.GetWeakPtr()));
}

void AgentSkills::OnChanged(krypton_agent::HelperAnswer result) {
  changed_.Run(result.has_value() ? std::string_view() : result.error());
}

}  // namespace krypton_ui
