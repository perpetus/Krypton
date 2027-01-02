#ifndef CHROME_BROWSER_KRYPTON_AGENT_PROGRAMS_PROGRAMS_H_
#define CHROME_BROWSER_KRYPTON_AGENT_PROGRAMS_PROGRAMS_H_

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/values.h"
#include "chrome/browser/krypton_agent/launch_authorization.h"
#include "chrome/browser/krypton_agent/permission_level.h"
#include "chrome/browser/krypton_agent/programs/program_answer.h"
#include "chrome/browser/krypton_agent/programs/program_door.h"
#include "chrome/browser/krypton_agent/session_options.h"
#include "components/sessions/core/session_id.h"

class BrowserWindowInterface;
class Profile;

namespace krypton_agent {

class ProgramSession;

// A program that may use the browser now.
struct ProgramConnection {
  int id = 0;
  std::string name;
  std::string icon;
  base::FilePath path;
  PermissionLevel level = PermissionLevel::kAuto;
  bool working = false;
  bool handed_over = false;
  std::string activity;
  // Where it works. Null until its first step.
  raw_ptr<BrowserWindowInterface> window = nullptr;
};

// A window that programs can work in. It asks the user, and shows who uses the
// browser.
class ProgramWindow {
 public:
  virtual BrowserWindowInterface& browser() = 0;
  // `connection` is the number that the program has from a yes on.
  virtual void AskAboutProgram(
      int connection,
      const ProgramIdentity& program,
      base::OnceCallback<void(ProgramAnswer)> answer) = 0;
  // Sets the callbacks through which the session asks the user.
  virtual void BindQuestions(int connection,
                             const std::string& program,
                             SessionOptions& options) = 0;
  // Nobody waits for the answers of this connection any more.
  virtual void DropQuestions(int connection) = 0;
  virtual void OnConnectionsChanged() = 0;

 protected:
  virtual ~ProgramWindow() = default;
};

// A task that the user hands from a chat to a program.
struct HandOverOrder {
  ProviderProgram program;
  std::string name;
  std::string icon;
  base::FilePath folder;
  PermissionLevel level = PermissionLevel::kAuto;
  ChatMessage task;
};

// The user's own agent programs that use the browser from outside. One for the
// whole browser, on its main sequence.
//
// The door is open while a profile lets programs ask, or a task runs that the
// user handed over. A program asks the user with its first step, not when it
// starts: it gets the browser's tools with every session, also for work that
// has nothing to do with the browser.
class Programs final : public ProgramDoor::Host {
 public:
  static Programs& Get();

  Programs(const Programs&) = delete;
  Programs& operator=(const Programs&) = delete;

  void AddWindow(ProgramWindow& window);
  void RemoveWindow(ProgramWindow& window);
  // The choice of a profile changed.
  void Update();
  // The user turned AI off.
  void StopAll();

  std::vector<ProgramConnection> Connections(const Profile& profile) const;
  void Disconnect(int id);
  void SetLevel(int id, PermissionLevel level);
  // The same for every connection of a program that is always allowed.
  void SetLevelOf(std::string_view key, PermissionLevel level);
  void DisconnectAll(std::string_view key);

  // Starts the program with the task. `started` says whether it runs.
  void HandOver(ProgramWindow& window,
                HandOverOrder order,
                base::OnceCallback<void(bool)> started);

  // Runs `use` with the installed connector, or with an empty path. Installs
  // it first.
  void WithConnector(base::OnceCallback<void(const base::FilePath&)> use);

 private:
  friend class base::NoDestructor<Programs>;

  enum class Access { kUnknown, kAsking, kAllowed, kRefused, kStopped };
  struct Task {
    HandOverOrder order;
    raw_ptr<ProgramWindow> window = nullptr;
  };
  struct Link {
    Link();
    Link(Link&&);
    Link& operator=(Link&&);
    ~Link();

    ProgramIdentity program;
    // What the browser started it for, and the task that it has for that.
    int started_for = 0;
    int task = 0;
    Access access = Access::kUnknown;
    PermissionLevel level = PermissionLevel::kAuto;
    raw_ptr<ProgramWindow> window = nullptr;
    std::unique_ptr<ProgramSession> session;
    // Calls that wait for the user's answer about the program.
    std::vector<base::DictValue> waiting;
    size_t calls = 0;
    bool working = false;
    std::string activity;
    std::unique_ptr<base::OneShotTimer> rest;
  };

  Programs();
  ~Programs() override;

  // ProgramDoor::Host:
  void OnProgramArrived(ProgramDoor::Arrival arrival) override;
  void OnProgramMessage(int id, base::DictValue message) override;
  void OnProgramLeft(int id) override;

  static std::string DenialKey(const ProgramIdentity& program);
  static bool Accepts(ProgramWindow& window);
  // Whether any profile lets programs in on their own.
  bool AnyAccepts() const;
  void Open(const base::FilePath& connector);
  // Tells programs that the browser didn't start where the door is.
  void ShareDoor(bool share);
  void CloseDoor();

  // The window where the link works, or would.
  ProgramWindow* WindowFor(const Link& link) const;
  void OnCall(int id, Link& link, base::DictValue message);
  void AskAbout(int id, Link& link, ProgramWindow& window);
  void OnAnswer(int id, ProgramAnswer answer);
  void RefuseWaiting(int id, Link& link, std::string_view reason);
  ProgramSession* SessionFor(int id, Link& link);
  void Forward(int id, Link& link, base::DictValue message);
  void OnSessionEvent(int id, base::DictValue event);
  void OnCallDone(int id, base::DictValue reply);
  void OnRest(int id);
  void Reply(int id, base::DictValue message);
  void ReplyError(int id, std::string_view request, std::string text);
  std::string TaskText(int id, Link& link);
  ProgramWindow* FindWindow(SessionID browser) const;
  // Lets a program in that the browser started for a task.
  void TakeTask(Link& link);
  void Start(SessionID browser,
             HandOverOrder order,
             base::OnceCallback<void(bool)> started,
             const base::FilePath& connector);
  void OnStarted(SessionID browser,
                 HandOverOrder order,
                 base::OnceCallback<void(bool)> started,
                 int task);
  void OnSettled(int task, base::OnceCallback<void(bool)> started);
  void Notify();

  std::vector<raw_ptr<ProgramWindow>> windows_;
  std::unique_ptr<ProgramDoor> door_;
  bool shared_ = false;
  base::FilePath connector_;
  bool opening_ = false;
  std::vector<base::OnceCallback<void(const base::FilePath&)>>
      wait_for_connector_;
  std::map<int, Link> links_;
  std::map<int, Task> tasks_;
  // Programs that the user turned down, and until when they don't ask again.
  std::map<std::string, base::TimeTicks> denied_;
  base::WeakPtrFactory<Programs> weak_factory_{this};
};

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_PROGRAMS_PROGRAMS_H_
