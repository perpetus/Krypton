#include <utility>

#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/krypton_agent/agent_session_internal.h"
#include "chrome/browser/krypton_agent/browser_page_dialog.h"
#include "chrome/browser/krypton_agent/step_rules.h"
#include "content/public/browser/web_contents.h"

namespace krypton_agent {

// A page opens a message window while an action runs. The page waits for the
// answer, so the action can't end before.
bool AgentSession::HoldPageDialog() {
  const auto* call = AloneCall();
  if (!IsRunning() || handed_off_ || !call || !CanCall("answer_dialog")) {
    return false;
  }
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&AgentSession::OnPageDialog,
                                weak_factory_.GetWeakPtr(), *call));
  return true;
}

void AgentSession::OnPageDialog(std::string call_id) {
  if (HasCall(call_id)) {
    if (const auto text = DescribePageDialog(); !text.empty()) {
      Abort(call_id, text);
    }
  }
}

std::string AgentSession::DescribePageDialog() {
  const auto dialog =
      gated_contents_ ? ReadAgentPageDialog(*gated_contents_) : std::nullopt;
  if (!dialog) {
    return {};
  }
  shown_dialog_ = dialog->id;
  if (PrivacyFilter::LooksLikeInstruction(dialog->message)) {
    gate_.FlagPageInstructions();
  }
  const auto origin =
      url::Origin::Create(gated_contents_->GetLastCommittedURL());
  return base::StrCat(
      {"The page shows a message window (", dialog->kind,
       ") and waits. Answer it with more_tools, name answer_dialog, "
       "arguments accept and, for a prompt, text.\n",
       WrapContent(filter_.Text(dialog->message, origin), origin)});
}

void AgentSession::RunPageDialog(PendingCall call) {
  const auto dialog =
      gated_contents_ ? ReadAgentPageDialog(*gated_contents_) : std::nullopt;
  auto* tab = FindTab(bound_tab_);
  if (!dialog || !tab) {
    Finish(call.call_id, "No page shows a message window.",
           call.name == "answer_dialog");
    return;
  }
  call.tab = tab->id;
  if (call.name == "read_dialog") {
    Finish(call.call_id, DescribePageDialog());
    return;
  }
  const bool accept = call.arguments.FindBool("accept").value_or(false);
  const auto* text = call.arguments.FindString("text");
  if (dialog->id != shown_dialog_) {
    Finish(call.call_id,
           base::StrCat({"Nothing was answered, because this is another "
                         "window.\n",
                         DescribePageDialog()}),
           true);
    return;
  }
  if (text && (dialog->kind != "prompt" || !accept)) {
    Finish(call.call_id, "Only an accepted prompt takes text.", true);
    return;
  }
  // An alert has nothing to decide.
  const PageOutline unread;
  const Step step =
      dialog->kind == "alert"
          ? Step::kLook
          : ClassifyStep(call.name, call.arguments,
                         tab->page ? *tab->page : unread, nullptr);
  Verdict verdict{
      .permission = Check(step),
      .question = {
          .step = step,
          .title = accept ? "Accept what the page asks?"
                          : "Dismiss what the page asks?",
          .detail = base::StrCat(
              {"The page says: “",
               base::TruncateUTF8ToByteSize(dialog->message, 600), "”"}),
          .target = tab->Site()}};
  if (step == Step::kActOnPage && verdict.permission == Permission::kAsk &&
      !careful() && MayUse(*tab)) {
    verdict.permission = Permission::kAllow;
  }
  if (text) {
    base::StrAppend(&verdict.question.detail, {"\nAnswer: “", *text, "”"});
    JudgeText(*text,
              url::Origin::Create(tab->contents()->GetLastCommittedURL()),
              verdict);
  }
  if (!MayProceed(call, verdict, &AgentSession::RunPageDialog)) {
    return;
  }
  if (!AnswerAgentPageDialog(
          *gated_contents_, shown_dialog_, accept,
          text ? base::UTF8ToUTF16(*text) : std::u16string())) {
    Finish(call.call_id, "The message window closed in the meantime.", true);
    return;
  }
  call.performed = true;
  LoadTab(std::move(call));
}

}  // namespace krypton_agent
