// Copyright 2027 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/krypton_agent/programs/program_login.h"

#include <utility>

#include "base/command_line.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/process/launch.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "chrome/browser/krypton_agent/launch_authorization.h"

namespace krypton_agent {
namespace {

// The user may have to look for a password first.
constexpr base::TimeDelta kLimit = base::Minutes(10);

void AddCommand(std::string_view driver, base::CommandLine& line) {
  if (driver == "claude") {
    line.AppendArg("auth");
  }
  line.AppendArg("login");
}

// Without a window: what the program says there is for a terminal. It isn't put
// into a job, which could end the browser that it opens.
base::Process Start(const ProviderProgram& program) {
  if (!program.executable.IsAbsolute() ||
      !program.executable.MatchesExtension(L".exe") ||
      !base::PathExists(program.executable)) {
    return base::Process();
  }
  base::CommandLine line(program.executable);
  AddCommand(program.driver, line);
  base::LaunchOptions options;
  options.start_hidden = true;
  options.grant_foreground_privilege = true;
  options.current_directory = program.executable.DirName();
  auto process = base::LaunchProcess(line, options);
  PLOG_IF(WARNING, !process.IsValid())
      << "Krypton Agent could not start a program's sign-in";
  return process;
}

}  // namespace

// static
bool ProgramLogin::Knows(std::string_view driver) {
  return driver == "claude" || driver == "codex";
}

ProgramLogin::ProgramLogin(const ProviderProgram& program, Done done)
    : done_(std::move(done)) {
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&Start, program),
      base::BindOnce(
          [](base::WeakPtr<ProgramLogin> self, base::Process process) {
            if (self) {
              self->OnStarted(std::move(process));
            } else if (process.IsValid()) {
              // The user changed their mind while it started.
              process.Terminate(/*exit_code=*/1, /*wait=*/false);
            }
          },
          weak_factory_.GetWeakPtr()));
}

ProgramLogin::~ProgramLogin() {
  watcher_.StopWatching();
  if (process_.IsValid()) {
    process_.Terminate(/*exit_code=*/1, /*wait=*/false);
  }
}

void ProgramLogin::OnStarted(base::Process process) {
  process_ = std::move(process);
  if (!process_.IsValid() ||
      !watcher_.StartWatchingOnce(process_.Handle(), this)) {
    Finish(Result::kEnded);
    return;
  }
  limit_.Start(FROM_HERE, kLimit,
               base::BindOnce(&ProgramLogin::Finish, base::Unretained(this),
                              Result::kTimedOut));
}

void ProgramLogin::OnObjectSignaled(HANDLE object) {
  int code = -1;
  process_.WaitForExitWithTimeout(base::TimeDelta(), &code);
  process_.Close();
  Finish(code == 0 ? Result::kDone : Result::kEnded);
}

void ProgramLogin::Finish(Result result) {
  limit_.Stop();
  std::move(done_).Run(result);  // May delete this.
}

}  // namespace krypton_agent
