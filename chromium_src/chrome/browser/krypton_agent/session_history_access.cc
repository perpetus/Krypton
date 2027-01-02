#include "chrome/browser/krypton_agent/agent_session_internal.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/i18n/string_search.h"
#include "base/json/string_escape.h"
#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/history/history_service_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "components/history/core/browser/history_service.h"
#include "components/history/core/browser/history_types.h"

namespace krypton_agent {
namespace {

constexpr size_t kHistoryResults = 12;

void AddLine(std::string& lines,
             std::string_view title,
             std::string_view rest) {
  base::EscapeJSONString(title, /*put_in_quotes=*/true, &lines);
  base::StrAppend(&lines, {rest, "\n"});
}

}  // namespace

void AgentSession::RunHistorySearch(PendingCall call) {
  Verdict verdict{
      .permission = Check(Step::kPrivateHistory),
      .question = {.step = Step::kPrivateHistory,
                   .title = "Share your history with this chat?",
                   .detail =
                       "The AI provider gets the titles and addresses of pages "
                       "you visited, and the titles of your saved chats, where "
                       "they match what the chat looks for."}};
  if (verdict.permission == Permission::kAsk && history_consent_) {
    if (!*history_consent_) {
      Deny(call);
      return;
    }
    verdict.permission = Permission::kAllow;
  }
  if (!MayProceed(call, verdict, &AgentSession::RunHistorySearch)) {
    return;
  }
  const std::string call_id = call.call_id;
  if (call.name == "krypton_search_chats") {
    if (!ListAgentSavedSessions(
            profile(),
            base::BindOnce(&AgentSession::OnChatHistory,
                           weak_factory_.GetWeakPtr(), std::move(call)))) {
      Finish(call_id, "The saved chats can't be read right now.", true);
    }
    return;
  }
  auto* history =
      HistoryServiceFactory::GetForProfileWithoutCreating(&profile());
  if (!history) {
    Finish(call_id, "The browsing history can't be read right now.", true);
    return;
  }
  history::QueryOptions query_options;
  query_options.max_count = kHistoryResults;
  const auto query = base::UTF8ToUTF16(base::TrimWhitespaceASCII(
      *call.arguments.FindString("query"), base::TRIM_ALL));
  history->QueryHistory(
      query, query_options,
      base::BindOnce(&AgentSession::OnBrowserHistory,
                     weak_factory_.GetWeakPtr(), std::move(call)),
      &history_query_);
}

void AgentSession::OnBrowserHistory(PendingCall call,
                                    history::QueryResults results) {
  if (!HasCall(call.call_id)) {
    return;
  }
  std::string found;
  for (const auto& visit : results) {
    const auto& url = visit.url();
    if (!ConfirmationGate::IsWebNavigation(url)) {
      continue;
    }
    const auto origin = url::Origin::Create(url);
    const auto title = base::UTF16ToUTF8(visit.title().substr(0, 160));
    if (PrivacyFilter::LooksLikeInstruction(title)) {
      gate_.FlagPageInstructions();
    }
    // The link ID opens the whole address, which can have a private part.
    AddLine(found, filter_.Text(title, origin),
            base::StrCat({" ", LinkId(url), " ", filter_.Url(url, origin)}));
  }
  Finish(call.call_id, found.empty() ? "Nothing in the history matches."
                                     : WrapContent(std::move(found), {}));
}

void AgentSession::OnChatHistory(PendingCall call,
                                 std::optional<base::ListValue> results) {
  if (!HasCall(call.call_id)) {
    return;
  }
  if (!results) {
    Finish(call.call_id, "The saved chats can't be read right now.", true);
    return;
  }
  const auto needle = base::UTF8ToUTF16(base::TrimWhitespaceASCII(
      *call.arguments.FindString("query"), base::TRIM_ALL));
  std::string found;
  size_t count = 0;
  for (const auto& entry : *results) {
    const auto& saved = entry.GetDict();
    const auto* id = saved.FindString("session_id");
    const auto* title = saved.FindString("title");
    if (!id || *id == session_id_ || !title ||
        !base::i18n::StringSearchIgnoringCaseAndAccents(
            needle, base::UTF8ToUTF16(*title), nullptr, nullptr)) {
      continue;
    }
    if (PrivacyFilter::LooksLikeInstruction(*title)) {
      gate_.FlagPageInstructions();
    }
    AddLine(found, filter_.Text(base::TruncateUTF8ToByteSize(*title, 512), {}),
            {});
    if (++count == kHistoryResults) {
      break;
    }
  }
  Finish(call.call_id, found.empty() ? "No saved chat matches."
                                     : WrapContent(std::move(found), {}));
}

}  // namespace krypton_agent
