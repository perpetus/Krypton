#ifndef CHROME_BROWSER_KRYPTON_AGENT_SESSION_CALLS_H_
#define CHROME_BROWSER_KRYPTON_AGENT_SESSION_CALLS_H_

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/time/time.h"
#include "base/values.h"
#include "chrome/browser/actor/tools/history_tool_request.h"
#include "chrome/browser/krypton_agent/page_reader.h"
#include "chrome/browser/krypton_agent/permission_level.h"
#include "chrome/browser/krypton_agent/research_load.h"
#include "chrome/browser/krypton_agent/source_records.h"
#include "chrome/browser/krypton_agent/tool_pipe.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace krypton_agent {

// What a call needs on its way through the steps that it waits for. It names
// its tab and its reply by IDs only, since both can go while it waits.
struct PendingCall {
  PendingCall();
  PendingCall(std::string call_id, std::string name, base::DictValue arguments);
  PendingCall(PendingCall&&);
  PendingCall& operator=(PendingCall&&);
  ~PendingCall();

  std::string call_id;
  std::string name;
  base::DictValue arguments;
  std::string tab;
  // The address that the call opens, and whether the chat found it on a page.
  GURL destination;
  bool from_link = false;
  // The text of the question that the user said yes to.
  std::string approved;
  // The action ran, and only its result is missing.
  bool performed = false;
  // How often the page changed while it was read.
  int retries = 0;
  base::TimeTicks wait_deadline;
  std::optional<actor::PinnedHistoryEntry> history;
};

// Calls that run side by side, and those that need the chat for themselves.
enum class CallLane { kRead, kSearch, kAlone };

struct RunningCall {
  CallLane lane = CallLane::kAlone;
  std::string request_id;  // Of the pipe's message.
  std::string tool;
  std::string detail;
  std::string entry;  // In the transcript, empty for a batch.
  std::string tab;
  // What a search found or a reading read.
  std::vector<SourceCitation> pages;
  bool denied = false;
  ToolPipe::Reply reply;
};

struct QueuedCall {
  std::string request_id;
  PendingCall call;
  ToolPipe::Reply reply;
};

// Several actions on one page in one call.
struct BatchCall {
  std::string call_id;
  std::string step_id;  // The call of the step that runs.
  std::string tab;
  base::ListValue steps;
  size_t completed = 0;
  // The page as the agent knows it.
  PageOutline before;
};

struct ResearchResult {
  url::Origin origin;
  std::string source;
  std::vector<std::string> rows;
  std::vector<SourceCitation> found;  // By a search.
};

struct ResearchItem {
  GURL url;
  std::string query;  // Of a search.
  bool from_link = false;
  bool signed_in = false;
  bool reading_pdf = false;
  int reads = 0;
  std::optional<ResearchResult> result;
  std::unique_ptr<ResearchLoad> load;
};

struct ResearchBatch {
  std::string call_id;
  bool search = false;
  bool use_sign_in = false;
  bool awaiting_review = false;
  size_t next = 0;
  size_t active = 0;
  // The items that wait for the user's answer about their sign-in.
  std::vector<size_t> sign_in;
  std::vector<ResearchItem> items;
};

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_SESSION_CALLS_H_
