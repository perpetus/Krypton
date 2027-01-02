#include "chrome/browser/krypton_agent/agent_session_internal.h"

#include <algorithm>
#include <utility>

#include "base/functional/bind.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/bind_post_task.h"
#include "base/time/time.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/krypton_agent/agent_tools.h"
#include "chrome/browser/krypton_agent/chat/chat_card.h"
#include "chrome/browser/krypton_agent/chat_records.h"
#include "chrome/browser/krypton_agent/tool_labels.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "components/os_crypt/async/browser/os_crypt_async.h"
#include "components/os_crypt/async/common/encryptor.h"
#include "content/public/browser/web_contents.h"

namespace krypton_agent {
namespace {

// The component sends UTC times with milliseconds, or null.
base::Time ReadTime(const base::DictValue& data, std::string_view key) {
  base::Time time;
  const auto* text = data.FindString(key);
  return text && base::Time::FromUTCString(text->c_str(), &time) ? time
                                                                 : base::Time();
}

}  // namespace

using session::Field;

void AgentSession::OnChatsDeleted(const base::ListValue& ids) {
  if (ids.contains(session_id_)) {
    // Nothing of a deleted chat may be saved again.
    chat_writer_.Reset();
    Stop();
  }
}

void AgentSession::RecordHistoryActivity(
    std::optional<ProviderSessionRef> provider_session) {
  if (session_id_.empty() || profile_path_.empty()) {
    return;
  }
  HistoryTaskRunner()->PostTask(
      FROM_HERE,
      base::BindOnce(base::IgnoreResult(&UpdateHistorySession), profile_path_,
                     session_id_, gate_.requires_confirmation(),
                     std::move(provider_session)));
}

void AgentSession::NameChat(std::string title) {
  auto* os_crypt = g_browser_process->os_crypt_async();
  if (title.empty() || session_id_.empty() || !os_crypt) {
    return;
  }
  os_crypt->GetInstance(base::BindOnce(&AgentSession::OnTitleEncryptor,
                                       weak_factory_.GetWeakPtr(),
                                       std::move(title)));
}

void AgentSession::OnTitleEncryptor(
    std::string title,
    scoped_refptr<os_crypt_async::Encryptor> encryptor) {
  HistoryTaskRunner()->PostTask(
      FROM_HERE,
      base::BindOnce(base::IgnoreResult(&NameHistorySession), profile_path_,
                     std::move(encryptor), session_id_, title));
  // Lists that are read again after this find the new name.
  Notify("session.title", title);
}

void AgentSession::SaveChat(std::string_view kind, base::DictValue data) {
  if (chat_writer_) {
    chat_writer_.AsyncCall(&ChatWriter::Append)
        .WithArgs(std::string(kind), std::move(data));
  }
}

void AgentSession::ReviewChatLink(const GURL& url) {
  if (chat_link_pending_ || !options_ || !options_->review || !IsRunning() ||
      !IsProductionAgentEnabled()) {
    return;
  }
  chat_link_pending_ = true;
  options_->review.Run(
      LinkReview(url),
      base::BindPostTaskToCurrentDefault(base::BindOnce(
          &AgentSession::OnChatLinkReviewed, weak_factory_.GetWeakPtr(), url)));
}

void AgentSession::OnChatLinkReviewed(const GURL& url, bool allowed) {
  chat_link_pending_ = false;
  if (!allowed || !IsRunning() || !IsProductionAgentEnabled()) {
    return;
  }
  NavigateParams params(window(), url, ui::PAGE_TRANSITION_LINK);
  params.disposition = WindowOpenDisposition::kNewForegroundTab;
  Navigate(&params);
}

void AgentSession::AddChatPrompt(std::string_view text) {
  FinishChatReply();
  SaveChat(kUserRecord, SaveText(text));
  if (std::exchange(prompt_shown_, false) || !chat_card_) {
    return;
  }
  const auto id =
      base::StrCat({"user-", base::NumberToString(++chat_sequence_)});
  chat_card_->Append(id, text);
  chat_card_->Finish(id);
}

void AgentSession::BeginChatReply() {
  if (chat_card_ && chat_reply_id_.empty()) {
    chat_reply_id_ =
        base::StrCat({"assistant-", base::NumberToString(++chat_sequence_)});
    chat_card_->Append(chat_reply_id_, chat_reply_);
  }
}

void AgentSession::ExtendChatReply(std::string_view text) {
  if (!chat_card_) {
    return;
  }
  BeginChatReply();
  chat_reply_.append(text);
  chat_card_->Update(chat_reply_id_, chat_reply_);
}

// Thinking, provider tools, approvals and notices from the component.
void AgentSession::AddChatItem(const base::DictValue& data) {
  static constexpr std::string_view kKinds[] = {
      "reasoning",  "command", "file_change", "file_search",
      "web_search", "tool",    "subagent",    "todo",
      "plan",       "notice",  "error",       "approval"};
  static constexpr std::string_view kStatuses[] = {
      "pending", "running",     "waiting",  "completed",
      "failed",  "interrupted", "declined", "approved"};
  const auto* id = data.FindString("item_id");
  const auto kind = Field(data, "kind");
  const auto status = Field(data, "status");
  const auto offset = data.FindInt("offset").value_or(0);
  if (!id || id->size() != 64 ||
      !std::ranges::all_of(*id, base::IsHexDigit<char>) ||
      std::ranges::find(kKinds, kind) == std::end(kKinds) ||
      std::ranges::find(kStatuses, status) == std::end(kStatuses) ||
      offset < 0) {
    return;
  }
  SetChatEntry({.id = *id,
                .kind = std::string(kind),
                .status = std::string(status),
                .title = std::string(Field(data, "title")),
                .detail = std::string(Field(data, "input_summary")),
                .text = std::string(Field(data, "text")),
                .output = std::string(Field(data, "result_summary")),
                .offset = static_cast<uint32_t>(offset),
                .started = ReadTime(data, "started_at"),
                .ended = ReadTime(data, "ended_at")});
}

void AgentSession::ToolActivity(RunningCall& call, std::string_view state) {
  const auto labels = GetToolLabels(call.tool);
  const auto title = state == "done" ? labels.done : labels.running;
  const bool running = state == "running";
  const bool starts = call.entry.empty();
  if (starts) {
    call.entry = base::StrCat({"tool-", base::NumberToString(++tool_count_)});
  }
  if (state == "done" && call.pages.empty() &&
      (call.tool == "read_page" || call.tool == "open_url")) {
    const auto* tab = FindTab(call.tab);
    const auto* source =
        tab && tab->page ? sources_.Find(tab->page->source_id) : nullptr;
    if (source) {
      call.pages.push_back(*source);
    }
  }
  SetChatEntry(
      {.id = call.entry,
       .kind = "tool",
       .status = state == "done"     ? "completed"
                 : state == "denied" ? "declined"
                                     : std::string(state),
       .title = std::string(title),
       .detail = call.detail,
       .offset = static_cast<uint32_t>(base::UTF8ToUTF16(chat_reply_).size()),
       .started = starts ? base::Time::Now() : base::Time(),
       .ended = running ? base::Time() : base::Time::Now(),
       .tool = call.tool,
       .pages = call.pages});
  Emit(base::DictValue()
           .Set("event", "browser.tool_activity")
           .Set("data", base::DictValue()
                            .Set("id", call.entry)
                            .Set("tool", call.tool)
                            .Set("title", title)
                            .Set("detail", call.detail)
                            .Set("state", state)));
}

// Entries belong to the current reply, which starts empty when they come first.
void AgentSession::SetChatEntry(TranscriptEntry entry) {
  if (!chat_card_) {
    return;
  }
  BeginChatReply();
  auto known = std::ranges::find(chat_entries_, entry.id, &TranscriptEntry::id);
  if (known == chat_entries_.end()) {
    chat_entries_.push_back(std::move(entry));
    known = std::prev(chat_entries_.end());
  } else {
    entry.offset = known->offset;
    if (entry.started.is_null()) {
      entry.started = known->started;
    }
    *known = std::move(entry);
  }
  chat_card_->SetItem(chat_reply_id_, *known);
}

void AgentSession::AddChatNotice(std::string_view text) {
  if (!chat_card_ || text.empty()) {
    return;
  }
  FinishChatReply();
  SaveChat(kErrorRecord, SaveText(text));
  const auto id =
      base::StrCat({"error-", base::NumberToString(++chat_sequence_)});
  chat_card_->Append(id, text);
  chat_card_->Finish(id);
  chat_card_->SetWorking(false);
}

void AgentSession::FinishChatReply() {
  if (!chat_card_ || chat_reply_id_.empty()) {
    return;
  }
  for (const auto& entry : chat_entries_) {
    SaveChat(kEntryRecord, SaveEntry(entry));
  }
  SaveChat(kAnswerRecord, SaveText(chat_reply_));
  auto sources = sources_.ForAnswer(chat_reply_);
  if (!sources.empty()) {
    SaveChat(kSourcesRecord, SaveSources(sources));
  }
  chat_card_->SetSources(chat_reply_id_, std::move(sources));
  chat_card_->Finish(chat_reply_id_);
  chat_reply_id_.clear();
  chat_reply_.clear();
  chat_entries_.clear();
}

void AgentSession::ShowDrawing(const std::string& call_id,
                               std::string html,
                               const std::string& title,
                               int height,
                               std::vector<SourceCitation> links,
                               std::string_view replaces,
                               std::string source) {
  size_t number = drawings_.size();
  std::string render_id;
  if (replaces.empty()) {
    BeginChatReply();
    render_id =
        chat_card_->ShowHtml(chat_reply_id_, html, title, height, links);
  } else {
    if (const auto found = FindDrawing(replaces)) {
      number = *found;
    } else {
      Finish(call_id,
             base::StrCat({"There is no drawing ", replaces,
                           " to change. Draw it again without replaces."}),
             true);
      return;
    }
    render_id = chat_card_->ReplaceHtml(drawings_[number].id, html, title,
                                        height, links);
  }
  if (render_id.empty()) {
    Finish(call_id, "The chat couldn't show it. Answer in text.", true);
    return;
  }
  const auto name = base::StrCat({"D", base::NumberToString(number + 1)});
  auto picture = source.empty() ? std::string() : html;
  SaveChat(kDrawingRecord,
           SaveDrawing(std::move(html), title, height,
                       base::UTF8ToUTF16(chat_reply_).size(), name,
                       /*replaces=*/!replaces.empty(), links));
  Drawing drawing{std::move(render_id), std::move(source)};
  if (replaces.empty()) {
    drawings_.push_back(std::move(drawing));
  } else {
    drawings_[number] = std::move(drawing);
  }
  if (picture.empty()) {
    Finish(call_id,
           base::StrCat({"Shown as ", name,
                         ". The user sees it, so don't repeat all of it in "
                         "text."}));
    return;
  }
  chat_card_->PreviewHtml(
      std::move(picture), kDefaultHtmlWidth, chat_card_->dark(),
      base::ListValue(),
      base::BindOnce(&AgentSession::OnDrawingPicture,
                     weak_factory_.GetWeakPtr(), call_id, name));
}

std::optional<size_t> AgentSession::FindDrawing(std::string_view name) const {
  size_t number = 0;
  if (!base::StartsWith(name, "D", base::CompareCase::INSENSITIVE_ASCII) ||
      !base::StringToSizeT(name.substr(1), &number) || !number ||
      number > drawings_.size()) {
    return std::nullopt;
  }
  return number - 1;
}

}  // namespace krypton_agent
