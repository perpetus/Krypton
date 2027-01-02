// Copyright 2027 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/agent_provider_record.h"

#include <vector>

#include "base/files/file_path.h"
#include "base/strings/strcat.h"
#include "chrome/browser/krypton_agent/history_prefs.h"
#include "chrome/browser/ui/krypton_ui/agent_records.h"
#include "components/prefs/pref_service.h"
#include "krypton_ui/abi/agent.h"
#include "krypton_ui/abi/ui.h"

namespace krypton_ui::provider {

using records::Flag;
using records::IsSet;
using records::Text;
using records::ToKr;

bool RunsInJob(const base::DictValue& provider) {
  return Text(provider, "sandbox_mode") == "job";
}

bool HasWebAccess(const base::DictValue& provider) {
  return provider.FindBool("provider_side_web_access").value_or(true);
}

bool IsBrowserOnly(const base::DictValue& provider) {
  const auto tier = Text(provider, "tier");
  return !RunsInJob(provider) &&
         (tier == "browser_only" || tier == "browser-only");
}

bool HasConsent(const PrefService& prefs, const base::DictValue& provider) {
  const int required = RunsInJob(provider) ? 3 : HasWebAccess(provider) ? 2 : 1;
  return prefs.GetDict(krypton_agent::kProviderConsents)
             .FindInt(Text(provider, "instance_id"))
             .value_or(0) >= required;
}

namespace {

// The programs that Windows' app sandbox can't run: OpenCode needs a local
// server, and the others ask for paths that it never gives. They run with the
// user's rights, which the user agrees to first.
bool MayRunInJob(std::string_view driver) {
  return driver == "opencode" || driver == "codex" || driver == "acp" ||
         driver == "antigravity";
}

}  // namespace

std::optional<krypton_agent::ProviderLaunchRequest> LaunchRequest(
    const base::DictValue& provider) {
  const auto instance = Text(provider, "instance_id");
  const auto mode = Text(provider, "sandbox_mode");
  const auto driver = Text(provider, "driver");
  const auto path = [](const base::DictValue& record, std::string_view key) {
    return base::FilePath::FromUTF8Unsafe(Text(record, key));
  };
  auto program = path(provider, "program_path");
  if (instance.empty() || !program.IsAbsolute() || program.ReferencesParent() ||
      (mode == "job" && !MayRunInJob(driver)) ||
      (!mode.empty() && mode != "app_container" && mode != "lpac" &&
       mode != "job" && mode != "none")) {
    return std::nullopt;
  }
  krypton_agent::ProviderLaunchRequest launch{
      .instance = std::string(instance),
      .program = {.executable = std::move(program),
                  // Only the sandbox has to be let into the user's folder.
                  .cli_directory = driver == "claude" && mode != "job"
                                       ? path(provider, "cli_folder")
                                       : base::FilePath(),
                  .driver = std::string(driver)},
      .isolation = mode == "job" ? krypton_agent::ProviderIsolation::kJob
                   : mode == "lpac"
                       ? krypton_agent::ProviderIsolation::kLpac
                       : krypton_agent::ProviderIsolation::kAppContainer};
  if (mode == "job" && driver == "opencode") {
    launch.usage_database_path = Text(provider, "usage_database_path");
  }
  if (const auto* runtime = provider.FindDict("runtime_set")) {
    if (!base::FilePath::CompareEqualIgnoreCase(
            launch.program.executable.value(),
            path(*runtime, "interpreter").value())) {
      return std::nullopt;
    }
    launch.program.script = path(*runtime, "script");
    launch.program.package_root = path(*runtime, "package_root");
    if (launch.program.script.empty() || launch.program.package_root.empty()) {
      return std::nullopt;
    }
  }
  return launch;
}

std::pair<std::string, std::string> ReasoningChoice(
    const base::DictValue& provider,
    std::string_view model,
    std::string_view level) {
  const auto* models = provider.FindList("models");
  if (level.empty() || !models) {
    return {};
  }
  for (const auto& value : *models) {
    const auto* entry = value.GetIfDict();
    if (!entry || Text(*entry, "id") != model) {
      continue;
    }
    const auto* reasoning = entry->FindDict("reasoning");
    const auto* choices = reasoning ? reasoning->FindList("choices") : nullptr;
    const auto option =
        reasoning ? Text(*reasoning, "option") : std::string_view();
    if (!choices || option.empty()) {
      return {};
    }
    for (const auto& item : *choices) {
      const auto* choice = item.GetIfDict();
      if (choice && Text(*choice, "id") == level) {
        return {std::string(option), std::string(level)};
      }
    }
    return {};
  }
  return {};
}

namespace {

std::vector<KrAgentChoice> ReasoningLevels(const base::DictValue& model) {
  std::vector<KrAgentChoice> levels;
  const auto* reasoning = model.FindDict("reasoning");
  const auto* choices = reasoning ? reasoning->FindList("choices") : nullptr;
  if (choices) {
    for (const auto& item : *choices) {
      if (const auto* choice = item.GetIfDict()) {
        levels.push_back({sizeof(KrAgentChoice), ToKr(Text(*choice, "id")),
                          ToKr(Text(*choice, "name")),
                          IsSet(*choice, "default")});
      }
    }
  }
  return levels;
}

}  // namespace

void Publish(const KrShellUI& ui,
             KrAgentProviderId id,
             const base::DictValue& provider) {
  if (!KR_HAS_SLOT(&ui, KrShellUI, upsert_agent_provider) ||
      !ui.upsert_agent_provider) {
    return;
  }
  std::vector<KrAgentModel> models;
  // Reserved, so that the models can point at their levels.
  std::vector<std::vector<KrAgentChoice>> levels;
  const auto* favorites = provider.FindList(kFavorites);
  if (const auto* list = provider.FindList("models")) {
    models.reserve(list->size());
    levels.reserve(list->size());
    for (const auto& value : *list) {
      if (const auto* model = value.GetIfDict()) {
        const auto& choices = levels.emplace_back(ReasoningLevels(*model));
        const auto model_id = Text(*model, "id");
        models.push_back({sizeof(KrAgentModel), ToKr(model_id),
                          ToKr(Text(*model, "name")), IsSet(*model, "default"),
                          choices.data(), choices.size(), sizeof(KrAgentChoice),
                          favorites && favorites->contains(model_id)});
      }
    }
  }
  const auto reason = Text(provider, "tier_reason");
  const auto capabilities = Text(provider, "local_capabilities");
  const auto detail = capabilities.empty()
                          ? std::string(reason)
                          : base::StrCat({reason, " ", capabilities});
  // A provider that is signed out and can't sign in would count as one that
  // needs no account in the search bar. CONNECT says what is missing.
  const bool signed_in = IsSet(provider, "signed_in");
  const bool missing_account =
      !signed_in && KR_HAS_SLOT(&ui, KrShellUI, set_agent_suggestions) &&
      ui.set_agent_suggestions;
  const KrAgentProvider record{
      .struct_size = sizeof(KrAgentProvider),
      .id = id,
      .tier = static_cast<uint32_t>(IsBrowserOnly(provider)
                                        ? KR_AGENT_TIER_BROWSER_ONLY
                                        : KR_AGENT_TIER_RESTRICTED),
      .flags =
          Flag(IsSet(provider, "installed"), KR_AGENT_PROVIDER_INSTALLED) |
          Flag(signed_in, KR_AGENT_PROVIDER_SIGNED_IN) |
          Flag(missing_account || IsSet(provider, "can_sign_in"),
               KR_AGENT_PROVIDER_CAN_SIGN_IN) |
          Flag(!RunsInJob(provider) && Text(provider, "sandbox") == "sandboxed",
               KR_AGENT_PROVIDER_SANDBOXED) |
          Flag(HasWebAccess(provider), KR_AGENT_PROVIDER_WEB_ACCESS) |
          Flag(IsSet(provider, kConsented), KR_AGENT_PROVIDER_CONSENTED) |
          Flag(IsSet(provider, "default"), KR_AGENT_PROVIDER_DEFAULT),
      .order = static_cast<uint32_t>(provider.FindInt(kOrder).value_or(0)),
      .name = ToKr(Text(provider, "name")),
      .detail = ToKr(detail),
      .status = ToKr(Text(provider, "status")),
      .models = models.data(),
      .model_count = models.size(),
      .model_size = sizeof(KrAgentModel),
      .icon = ToKr(Text(provider, "icon")),
      .download_bytes =
          static_cast<uint64_t>(provider.FindDouble(kDownload).value_or(0)),
      .setup = static_cast<uint32_t>(
          provider.FindInt(kSetup).value_or(KR_AGENT_SETUP_NONE)),
      .setup_progress = provider.FindInt(kSetupProgress).value_or(-1),
      .setup_error = static_cast<uint32_t>(
          provider.FindInt(kSetupError).value_or(KR_AGENT_SETUP_ERROR_OTHER))};
  ui.upsert_agent_provider(ui.self, &record);
}

}  // namespace krypton_ui::provider
