#ifndef CHROME_BROWSER_KRYPTON_AGENT_PROGRAMS_PROGRAM_START_H_
#define CHROME_BROWSER_KRYPTON_AGENT_PROGRAMS_PROGRAM_START_H_

#include <string>
#include <string_view>

#include "base/files/file_path.h"
#include "base/process/process.h"
#include "chrome/browser/krypton_agent/launch_authorization.h"

namespace krypton_agent {

// How the browser starts one of the user's own programs: in a window of its
// own, with the user's rights and the program's own settings. Nothing here may
// skip one of its questions.
struct ProgramStart {
  ProviderProgram program;
  base::FilePath folder;
  // What the program runs to get the browser's tools.
  base::FilePath connector;
  std::string door;
};

// Whether the browser knows how to give the program its tools at the start.
bool CanStartProgram(std::string_view driver);

// The folder for tasks where the user hasn't chosen another one.
base::FilePath DefaultWorkFolder();

// Starts the program and gives its task a number, or returns zero. The task
// itself isn't on the command line, where other programs could read it: the
// program fetches it. Needs a sequence that may block.
int StartProgramForTask(const ProgramStart& start);

// The number of the task that `process` was started for, directly or by another
// program of that task. Zero for none.
int FindStartedTask(const base::Process& process);

// Whether anything that was started for the task still runs.
bool IsTaskRunning(int task);

// Nothing more connects for this task without a question.
void ForgetStartedTask(int task);

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_PROGRAMS_PROGRAM_START_H_
