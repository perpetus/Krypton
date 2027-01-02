#include "chrome/browser/krypton_agent/programs/program_prefs.h"

#include <algorithm>
#include <utility>

#include "base/files/file_path.h"
#include "base/strings/string_util.h"
#include "base/values.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"

namespace krypton_agent {
namespace {

std::string Text(const base::DictValue& record, std::string_view name) {
  const auto* text = record.FindString(name);
  return text ? *text : std::string();
}

// Full access is for chats that the user watches, not for other programs.
std::optional<PermissionLevel> ReadLevel(const base::DictValue& record) {
  const int level = record.FindInt("level").value_or(-1);
  return level >= 0 && level <= static_cast<int>(PermissionLevel::kAuto)
             ? std::optional(static_cast<PermissionLevel>(level))
             : std::nullopt;
}

std::optional<AllowedProgram> Read(std::string_view key,
                                   const base::Value& value) {
  const auto* record = value.GetIfDict();
  const auto level = record ? ReadLevel(*record) : std::nullopt;
  if (!level) {
    return std::nullopt;
  }
  return AllowedProgram{.key = std::string(key),
                        .name = Text(*record, "name"),
                        .icon = Text(*record, "icon"),
                        .signer = Text(*record, "signer"),
                        .path = Text(*record, "path"),
                        .level = *level};
}

}  // namespace

void RegisterProgramPrefs(PrefRegistrySimple* registry) {
  registry->RegisterDictionaryPref(kAllowedPrograms);
  registry->RegisterDictionaryPref(kProgramTools);
  registry->RegisterFilePathPref(kWorkFolder, base::FilePath());
}

std::vector<AllowedProgram> GetAllowedPrograms(const PrefService& prefs) {
  std::vector<AllowedProgram> programs;
  for (const auto [key, value] : prefs.GetDict(kAllowedPrograms)) {
    if (auto program = Read(key, value)) {
      programs.push_back(std::move(*program));
    }
  }
  return programs;
}

std::optional<AllowedProgram> GetAllowedProgram(const PrefService& prefs,
                                                std::string_view key) {
  const auto* value =
      key.empty() ? nullptr : prefs.GetDict(kAllowedPrograms).Find(key);
  return value ? Read(key, *value) : std::nullopt;
}

void SetAllowedProgram(PrefService& prefs, const AllowedProgram& program) {
  if (program.key.empty()) {
    return;
  }
  ScopedDictPrefUpdate(&prefs, kAllowedPrograms)
      ->Set(program.key, base::DictValue()
                             .Set("name", program.name)
                             .Set("icon", program.icon)
                             .Set("signer", program.signer)
                             .Set("path", program.path)
                             .Set("level", static_cast<int>(program.level)));
}

void ForgetProgram(PrefService& prefs, std::string_view key) {
  ScopedDictPrefUpdate(&prefs, kAllowedPrograms)->Remove(key);
}

bool HasProgramTools(const PrefService& prefs, std::string_view path) {
  return prefs.GetDict(kProgramTools)
      .FindBool(base::ToLowerASCII(path))
      .value_or(false);
}

void SetProgramTools(PrefService& prefs, std::string_view path, bool has) {
  ScopedDictPrefUpdate tools(&prefs, kProgramTools);
  if (has) {
    tools->Set(base::ToLowerASCII(path), true);
  } else {
    tools->Remove(base::ToLowerASCII(path));
  }
}

}  // namespace krypton_agent
