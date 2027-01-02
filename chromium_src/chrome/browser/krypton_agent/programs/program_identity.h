#ifndef CHROME_BROWSER_KRYPTON_AGENT_PROGRAMS_PROGRAM_IDENTITY_H_
#define CHROME_BROWSER_KRYPTON_AGENT_PROGRAMS_PROGRAM_IDENTITY_H_

#include <optional>
#include <string>
#include <string_view>

#include "base/files/file_path.h"
#include "base/process/process.h"

namespace krypton_agent {

// An agent program that Krypton knows by its file.
struct KnownProgram {
  std::string_view driver;  // As in ProviderProgram.
  base::FilePath::StringViewType file;
  std::string_view name;
  std::string_view icon;
};
const KnownProgram* FindKnownProgram(const base::FilePath& path);
const KnownProgram* FindKnownDriver(std::string_view driver);

// Who asks to use the browser, as the user gets to read it.
struct ProgramIdentity {
  std::string name;
  std::string icon;    // Empty for a program that Krypton doesn't know.
  std::string signer;  // Empty where the signature is missing or broken.
  base::FilePath path;
  // What "always allow" remembers. Empty for a program that runs what it is
  // given, such as a shell: everything else would get in under its name.
  std::string key;
};

// Reads the file, and so needs a sequence that may block.
ProgramIdentity IdentifyProgramFile(const base::FilePath& path);

// The program that started `connector`, which only passes messages on. Shells
// in between don't count. None when that program is gone.
std::optional<ProgramIdentity> IdentifyCaller(const base::Process& connector);

// The full path of the program that runs as `process`.
base::FilePath ImageOf(const base::Process& process);

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_PROGRAMS_PROGRAM_IDENTITY_H_
