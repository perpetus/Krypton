#ifndef CHROME_BROWSER_KRYPTON_AGENT_PROGRAMS_CONNECT_TOOL_SERVER_H_
#define CHROME_BROWSER_KRYPTON_AGENT_PROGRAMS_CONNECT_TOOL_SERVER_H_

#include <map>
#include <string>

#include "base/functional/callback.h"
#include "base/memory/raw_ref.h"
#include "base/values.h"

namespace krypton_connect {

class BrowserLink;

// Answers a program in the Model Context Protocol, with the browser's tools.
class ToolServer {
 public:
  // `send` takes one message for the program, on any thread.
  using Send = base::RepeatingCallback<void(const base::DictValue&)>;

  ToolServer(BrowserLink& link, Send send);
  ~ToolServer();

  ToolServer(const ToolServer&) = delete;
  ToolServer& operator=(const ToolServer&) = delete;

  void Receive(base::DictValue message);

 private:
  void Initialize(const base::Value& id, const base::DictValue& params);
  void ListTools(const base::Value& id, bool modern);
  void CallTool(const base::Value& id, base::DictValue params, bool modern);
  void CancelCall(const base::DictValue& params);

  void Result(const base::Value& id, base::DictValue result) const;
  void Error(const base::Value& id, int code, const std::string& text) const;

  const raw_ref<BrowserLink> link_;
  const Send send_;
  // The browser's names for calls, by the program's own IDs as JSON.
  std::map<std::string, std::string> calls_;
  int last_call_ = 0;
};

}  // namespace krypton_connect

#endif  // CHROME_BROWSER_KRYPTON_AGENT_PROGRAMS_CONNECT_TOOL_SERVER_H_
