#ifndef CHROME_BROWSER_KRYPTON_AGENT_PROGRAMS_PROGRAM_SETUP_H_
#define CHROME_BROWSER_KRYPTON_AGENT_PROGRAMS_PROGRAM_SETUP_H_

#include <string>
#include <string_view>

#include "base/files/file_path.h"
#include "chrome/browser/krypton_agent/launch_authorization.h"

namespace krypton_agent {

// Everything here reads and writes files, and needs a sequence that may block.

// Puts krypton-connect where a program's settings can name it for good, also
// after an update of the browser. `tools` is what it tells a program while the
// browser is closed. Returns its path, or an empty one.
base::FilePath InstallConnector(const std::string& tools);

// Tells krypton-connect which pipe belongs to the browser that opened last, and
// takes that back.
bool PublishDoor(const base::FilePath& connector, std::string_view door);
void RetractDoor(const base::FilePath& connector, std::string_view door);

// Whether the program has a command of its own that adds tools to its settings.
bool CanChangeTools(std::string_view driver);

// Has the program add Krypton's tools to its settings, or remove them.
bool ChangeTools(const ProviderProgram& program,
                 const base::FilePath& connector,
                 bool add);

// What the user pastes into the settings of any other program.
std::string ToolsForSettings(const base::FilePath& connector);

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_PROGRAMS_PROGRAM_SETUP_H_
