#include <algorithm>
#include <utility>

#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/task/bind_post_task.h"
#include "chrome/browser/krypton_agent/agent_session_internal.h"
#include "chrome/browser/krypton_agent/page_outline_text.h"
#include "chrome/browser/krypton_agent/tool_labels.h"

namespace krypton_agent {
namespace {

constexpr size_t kChangeBytes = 12 * 1024;

// The part of a reading that tells later what changed.
PageOutline CopyForComparison(const PageOutline& page) {
  PageOutline copy;
  copy.document = page.document;
  copy.targets = page.targets;
  copy.rows = page.rows;
  return copy;
}

}  // namespace

void AgentSession::StartBatch(PendingCall call) {
  auto* tab = ChooseTab(call);
  if (!tab) {
    return;
  }
  if (!tab->page) {
    Finish(call.call_id,
           base::StrCat({"Read tab ", tab->id, " before using act_batch."}),
           true);
    return;
  }
  batch_.emplace();
  batch_->call_id = call.call_id;
  batch_->tab = tab->id;
  batch_->steps = std::move(*call.arguments.FindList("steps"));
  batch_->before = CopyForComparison(*tab->page);
  RunBatchStep();
}

void AgentSession::RunBatchStep() {
  auto* tab = FindTab(batch_->tab);
  const auto parent = running_.find(batch_->call_id);
  if (!tab || handed_off_ || parent == running_.end()) {
    FinishBatch("The tab isn't available any more.");
    return;
  }
  auto arguments = batch_->steps[batch_->completed].GetDict().Clone();
  const auto name = std::move(arguments.Extract("do")->GetString());
  if (!CanCall(name)) {
    FinishBatch("This step isn't available in this chat.");
    return;
  }
  batch_->step_id = base::StrCat(
      {batch_->call_id, "/", base::NumberToString(batch_->completed + 1)});
  PendingCall step(batch_->step_id, name, std::move(arguments));

  RunningCall running;
  running.request_id = parent->second.request_id;
  running.tool = name;
  running.detail = GetToolDetail(name, step.arguments);
  running.reply = base::BindPostTaskToCurrentDefault(base::BindOnce(
      &AgentSession::OnBatchStep, weak_factory_.GetWeakPtr(), batch_->call_id));
  auto& entry =
      running_.insert_or_assign(step.call_id, std::move(running)).first->second;
  ToolActivity(entry, "running");
  UseTab(step, *tab);
  RunPageCall(std::move(step));
}

void AgentSession::OnBatchStep(std::string call_id, base::DictValue response) {
  if (!batch_ || batch_->call_id != call_id) {
    return;
  }
  const auto* result = response.FindDict("result");
  if (!result || result->FindBool("isError").value_or(true)) {
    const auto* content = result ? result->FindList("content") : nullptr;
    const auto* first =
        content && !content->empty() ? content->front().GetIfDict() : nullptr;
    const auto* reason = first ? first->FindString("text") : nullptr;
    FinishBatch(reason ? std::string_view(*reason)
                       : "The browser couldn't do this step.");
  } else if (++batch_->completed == batch_->steps.size()) {
    FinishBatch({});
  } else {
    RunBatchStep();
  }
}

void AgentSession::FinishBatch(std::string_view problem) {
  const auto batch = std::move(*batch_);
  batch_.reset();
  Abort(batch.step_id, "The steps before this one failed.");
  const auto total = base::NumberToString(batch.steps.size());
  std::string text =
      problem.empty()
          ? base::StrCat({"Did all ", total, " steps."})
          : base::StrCat({"Did ", base::NumberToString(batch.completed), " of ",
                          total, " steps. Step ",
                          base::NumberToString(batch.completed + 1), ": ",
                          problem});
  auto* tab = FindTab(batch.tab);
  if (!batch.completed || !tab || !tab->page || handed_off_) {
    Finish(batch.call_id, std::move(text), !problem.empty());
    return;
  }
  if (const auto changes =
          tab->page->document == batch.before.document
              ? DescribeOutlineChanges(batch.before, *tab->page, kChangeBytes)
              : std::nullopt) {
    RecordSource(*tab);
    Finish(batch.call_id,
           base::StrCat({text, "\n", WrapPageText(*tab, *changes)}),
           !problem.empty());
  } else if (problem.empty()) {
    ShowPage(PendingCall(batch.call_id, "act_batch", {}), *tab, 0, text);
  } else {
    Finish(batch.call_id,
           base::StrCat({text, " Most of the page is new, so read it again."}),
           true);
  }
}

}  // namespace krypton_agent
