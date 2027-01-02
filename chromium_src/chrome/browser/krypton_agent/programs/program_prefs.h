#ifndef CHROME_BROWSER_KRYPTON_AGENT_PROGRAMS_PROGRAM_PREFS_H_
#define CHROME_BROWSER_KRYPTON_AGENT_PROGRAMS_PROGRAM_PREFS_H_

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "chrome/browser/krypton_agent/permission_level.h"

class PrefRegistrySimple;
class PrefService;

namespace krypton_agent {

// The programs that the user always allows, by their key, and the folder where
// the last task worked.
inline constexpr char kAllowedPrograms[] = "krypton.agent.allowed_programs";
inline constexpr char kWorkFolder[] = "krypton.agent.work_folder";
// The programs that got Krypton's tools from here, by their path.
inline constexpr char kProgramTools[] = "krypton.agent.program_tools";

struct AllowedProgram {
  std::string key;
  std::string name;
  std::string icon;
  std::string signer;
  std::string path;
  PermissionLevel level = PermissionLevel::kAuto;
};

void RegisterProgramPrefs(PrefRegistrySimple* registry);

std::vector<AllowedProgram> GetAllowedPrograms(const PrefService& prefs);
std::optional<AllowedProgram> GetAllowedProgram(const PrefService& prefs,
                                                std::string_view key);
// Replaces what was there for the same key.
void SetAllowedProgram(PrefService& prefs, const AllowedProgram& program);
void ForgetProgram(PrefService& prefs, std::string_view key);

bool HasProgramTools(const PrefService& prefs, std::string_view path);
void SetProgramTools(PrefService& prefs, std::string_view path, bool has);

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_PROGRAMS_PROGRAM_PREFS_H_
