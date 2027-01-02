#ifndef CHROME_BROWSER_KRYPTON_AGENT_PROGRAMS_PROGRAM_DOOR_H_
#define CHROME_BROWSER_KRYPTON_AGENT_PROGRAMS_PROGRAM_DOOR_H_

#include <map>
#include <memory>
#include <optional>
#include <string>

#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/memory/ref_counted.h"
#include "base/memory/weak_ptr.h"
#include "base/values.h"
#include "chrome/browser/krypton_agent/programs/program_identity.h"

namespace krypton_agent {

// Where programs on this computer reach the browser: a pipe that only the
// user's own account can open. Each of them comes with krypton-connect, which
// passes its messages on. The browser lets in no other program, and asks the
// user about the one that started it.
class ProgramDoor {
 public:
  struct Arrival {
    int link = 0;
    ProgramIdentity program;
    // The task that the browser started the program for, or zero.
    int task = 0;
  };

  // Called on the sequence that opened the door. Every link that arrives also
  // leaves, unless the door closes first.
  class Host {
   public:
    virtual void OnProgramArrived(Arrival arrival) = 0;
    virtual void OnProgramMessage(int link, base::DictValue message) = 0;
    virtual void OnProgramLeft(int link) = 0;

   protected:
    virtual ~Host() = default;
  };

  // `connector` is the installed krypton-connect.
  ProgramDoor(Host& host, base::FilePath connector);
  ~ProgramDoor();

  ProgramDoor(const ProgramDoor&) = delete;
  ProgramDoor& operator=(const ProgramDoor&) = delete;

  // What krypton-connect opens.
  const std::string& name() const { return name_; }

  void Send(int link, base::DictValue message);
  void Close(int link);

 private:
  class State;
  class Link;

  std::string name_;
  scoped_refptr<State> state_;
};

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_PROGRAMS_PROGRAM_DOOR_H_
