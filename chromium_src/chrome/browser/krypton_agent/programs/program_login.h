// Copyright 2027 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_KRYPTON_AGENT_PROGRAMS_PROGRAM_LOGIN_H_
#define CHROME_BROWSER_KRYPTON_AGENT_PROGRAMS_PROGRAM_LOGIN_H_

#include <string_view>

#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "base/process/process.h"
#include "base/timer/timer.h"
#include "base/win/object_watcher.h"

namespace krypton_agent {

struct ProviderProgram;

// Signs the user in to a provider with the program's own command. It opens the
// provider's page in the user's browser, waits for the answer on this computer
// and keeps the account where it always does. Krypton sees none of it.
class ProgramLogin : public base::win::ObjectWatcher::Delegate {
 public:
  enum class Result { kDone, kEnded, kTimedOut };
  using Done = base::OnceCallback<void(Result)>;

  static bool Knows(std::string_view driver);

  // Ends the program without `done` when it's destroyed.
  ProgramLogin(const ProviderProgram& program, Done done);
  ~ProgramLogin() override;

  ProgramLogin(const ProgramLogin&) = delete;
  ProgramLogin& operator=(const ProgramLogin&) = delete;

  // base::win::ObjectWatcher::Delegate:
  void OnObjectSignaled(HANDLE object) override;

 private:
  void OnStarted(base::Process process);
  void Finish(Result result);

  Done done_;
  base::Process process_;
  base::win::ObjectWatcher watcher_;
  base::OneShotTimer limit_;
  base::WeakPtrFactory<ProgramLogin> weak_factory_{this};
};

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_PROGRAMS_PROGRAM_LOGIN_H_
