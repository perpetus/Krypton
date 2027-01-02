#ifndef CHROME_BROWSER_KRYPTON_AGENT_PROGRAMS_PROGRAM_SESSION_H_
#define CHROME_BROWSER_KRYPTON_AGENT_PROGRAMS_PROGRAM_SESSION_H_

#include <memory>
#include <string>

#include "base/values.h"
#include "chrome/browser/krypton_agent/agent_session.h"
#include "chrome/browser/krypton_agent/session_options.h"
#include "chrome/browser/krypton_agent/tool_pipe.h"

class BrowserWindowInterface;

namespace tabs {
class TabInterface;
}

namespace krypton_agent {

class AgentSession;
enum class PermissionLevel;

inline constexpr char kGetTaskTool[] = "get_task";

// The tools that a program gets. `has_task` adds the one that hands over what
// the user wants.
base::ListValue ListProgramTools(bool has_task);

// What a program outside of the browser does in one window. It goes through the
// same checks as a chat of the browser, and ends with the window or after some
// time without a call.
class ProgramSession {
 public:
  // `options` needs the name of the program and the callbacks that ask the
  // user. Returns null for a window that can't have a session.
  static std::unique_ptr<ProgramSession> Start(BrowserWindowInterface& window,
                                               SessionOptions options,
                                               SessionEvent events);
  ~ProgramSession();

  ProgramSession(const ProgramSession&) = delete;
  ProgramSession& operator=(const ProgramSession&) = delete;

  bool running() const;
  void SetLevel(PermissionLevel level);

  // The task with the names of its tabs, which the program may read from now
  // on.
  std::string Introduce(const ChatMessage& task);

  // A call of a tool, or the end of one.
  void Receive(base::DictValue message, ToolPipe::Reply reply);

 private:
  explicit ProgramSession(std::unique_ptr<AgentSession> session);

  const std::unique_ptr<AgentSession> session_;
};

// Whether a program works on the tab right now.
bool IsProgramWorkingOnTab(const tabs::TabInterface& tab);

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_PROGRAMS_PROGRAM_SESSION_H_
