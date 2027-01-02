#include "chrome/browser/krypton_agent/agent_session_internal.h"

#include <algorithm>
#include <utility>

#include "base/i18n/case_conversion.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/actor/actor_keyed_service.h"
#include "chrome/browser/actor/actor_task_metadata.h"
#include "chrome/browser/actor/tools/tool_request.h"
#include "chrome/browser/krypton_agent/action_failures.h"
#include "chrome/browser/krypton_agent/browser_prompt_gate.h"
#include "chrome/browser/krypton_agent/page_keys.h"
#include "chrome/browser/krypton_agent/page_outline_text.h"
#include "chrome/browser/krypton_agent/site_allowlist.h"
#include "chrome/browser/krypton_agent/step_rules.h"
#include "chrome/browser/krypton_agent/tool_requests.h"
#include "chrome/common/actor/action_result.h"
#include "components/optimization_guide/proto/features/common_quality_data.pb.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"

namespace krypton_agent {
namespace {

namespace proto = optimization_guide::proto;

constexpr size_t kChangeBytes = 12 * 1024;
constexpr size_t kAllChoices = 40;  // The most that a reading has of a list.
constexpr base::TimeDelta kWaitStep = base::Milliseconds(300);

// Almost nothing else is on a page that checks for a person. A page that only
// mentions such a check has more.
bool IsVerificationPage(const PageOutline& page) {
  size_t bytes = 0;
  for (const auto& row : page.rows) {
    bytes += row.text.size() + row.label.size();
  }
  return page.handoff == HandoffReason::kVerify && bytes < 1200;
}

std::u16string Folded(std::string_view text) {
  return base::i18n::FoldCase(base::UTF8ToUTF16(
      base::CollapseWhitespaceASCII(text, /*trim_sequences=*/false)));
}

bool SameDocument(content::NavigationEntry& one,
                  content::NavigationEntry& other) {
  return one.GetMainFrameDocumentSequenceNumber() ==
         other.GetMainFrameDocumentSequenceNumber();
}

// Whether the step back or forward only changes the page that is open.
bool StaysInDocument(content::WebContents& contents, int offset) {
  auto& controller = contents.GetController();
  auto* current = controller.GetLastCommittedEntry();
  auto* target = controller.GetEntryAtOffset(offset);
  return !controller.GetPendingEntry() && current && target &&
         SameDocument(*current, *target);
}

std::string Element(int node) {
  return base::StrCat({"Element [", base::NumberToString(node), "]"});
}

// Whether the page did something of its own with the key. That's what its keys
// are for.
bool TookKey(const PendingCall& call, actor::mojom::ActionResultCode code) {
  return call.name == "press_key" &&
         code == actor::mojom::ActionResultCode::kTypeKeyDownSuppressed;
}

// What a page that stays where it is says about scrolling it. Empty for a
// failure.
std::string_view NothingToScroll(const PendingCall& call,
                                 actor::mojom::ActionResultCode code) {
  using Code = actor::mojom::ActionResultCode;
  if (call.name != "scroll_page") {
    return {};
  }
  if (code == Code::kScrollOffsetDidNotChange) {
    return "It's already scrolled as far as it goes.";
  }
  if (!call.arguments.contains("node") &&
      (code == Code::kScrollNoScrollingElement ||
       code == Code::kScrollTargetNotUserScrollable)) {
    return "There is nothing to scroll: the whole page is on screen.";
  }
  return {};
}

// The first part of a text that looks like one of the filter's placeholders.
std::string FindPlaceholder(std::string_view text) {
  for (size_t start = text.find('['); start != std::string_view::npos;
       start = text.find('[', start + 1)) {
    const auto name = text.substr(start, text.find(']', start) - start + 1);
    if (name.ends_with(']') && name.contains('_')) {
      return std::string(name);
    }
  }
  return "one";
}

}  // namespace

void AgentSession::OpenPage(PendingCall call) {
  const bool new_tab = call.arguments.FindBool("new_tab").value_or(false);
  WorkTab* tab = nullptr;
  if (!call.tab.empty()) {
    tab = TabOf(call);
    if (!tab) {
      return;
    }
  } else if (call.arguments.contains("tab")) {
    tab = ChooseTab(call);
    if (!tab) {
      return;
    }
  } else if (!new_tab) {
    tab = LastOpenedTab();
    if (tab) {
      UseTab(call, *tab);
    }
  }
  if (call.destination.is_empty()) {
    const auto address = ResolveAddress(*call.arguments.FindString("url"),
                                        tab ? tab : FindTab(current_tab_));
    if (!address) {
      Finish(call.call_id,
             "This isn't an address that the chat can open. Use one that "
             "starts with http or https, a link ID from this chat such as L17, "
             "or the number of a link on the page that you read.",
             true);
      return;
    }
    call.destination = address->url;
    call.from_link = address->from_link;
    SetCallDetail(call.call_id, std::string(call.destination.host()));
  }
  if (!MayProceed(call, JudgeOpening(call, tab), &AgentSession::OpenPage)) {
    return;
  }
  if (!tab) {
    tab = OpenTab();
    if (!tab) {
      Finish(call.call_id, "The browser couldn't open a tab.", true);
      return;
    }
    UseTab(call, *tab);
  }
  if (BindTab(call, *tab)) {
    PerformAction(std::move(call), *tab, PageOutline());
  }
}

std::optional<actor::PinnedHistoryEntry> AgentSession::HistoryEntry(
    const WorkTab& tab,
    int offset) const {
  auto& controller = tab.contents()->GetController();
  auto* current = controller.GetLastCommittedEntry();
  auto* target = controller.GetEntryAtOffset(offset);
  if (controller.GetPendingEntry() || !current || !target ||
      target->IsInitialEntry() || target->GetHasPostData() ||
      target->GetURL() != target->GetVirtualURL() ||
      !ConfirmationGate::IsWebNavigation(target->GetURL()) ||
      SameDocument(*current, *target)) {
    return std::nullopt;
  }
  return actor::PinnedHistoryEntry{current->GetUniqueID(),
                                   target->GetUniqueID(), target->GetURL()};
}

std::optional<std::string> AgentSession::PrepareAction(
    PendingCall& call,
    const WorkTab& tab,
    const PageOutline& fresh) {
  for (const std::string_view key : {"node", "from", "to"}) {
    const auto node = call.arguments.FindInt(key);
    if (!node) {
      continue;
    }
    const auto known =
        tab.page ? tab.page->targets.find(*node) : fresh.targets.end();
    if (!tab.page || known == tab.page->targets.end()) {
      return base::StrCat({Element(*node),
                           " isn't in your last reading of tab ", tab.id,
                           ". Read the page first."});
    }
    const auto now = fresh.targets.find(*node);
    bool same =
        now != fresh.targets.end() && now->second.SameElement(known->second);
    if (same && batch_ && batch_->step_id == call.call_id) {
      // The numbers of a batch come from the page before its first step.
      const auto first = batch_->before.targets.find(*node);
      same = first != batch_->before.targets.end() &&
             first->second.SameElement(now->second);
    }
    if (!same) {
      return base::StrCat(
          {Element(*node), " is gone or changed. Read the page again."});
    }
    if (now->second.disabled && !call.name.starts_with("scroll") &&
        call.name != "move_mouse") {
      return base::StrCat({Element(*node),
                           " is disabled. Something else on the page may have "
                           "to be filled in first."});
    }
  }
  if (call.name == "go_back" || call.name == "go_forward") {
    const int offset = call.name == "go_back" ? -1 : 1;
    call.history = HistoryEntry(tab, offset);
    if (call.history || StaysInDocument(*tab.contents(), offset)) {
      return std::nullopt;
    }
    return "The tab has no page to go to in that direction.";
  }
  const auto node = call.arguments.FindInt("node").value_or(0);
  const auto found = fresh.targets.find(node);
  const auto* target = found == fresh.targets.end() ? nullptr : &found->second;
  if (call.name == "set_checked" && !target->checked) {
    return base::StrCat({Element(node), " isn't a checkbox. Use click."});
  }
  if (call.name == "file_upload" &&
      target->control_type != proto::FORM_CONTROL_TYPE_INPUT_FILE) {
    return base::StrCat({Element(node), " isn't a file field."});
  }
  if (call.name == "drag_and_release" &&
      call.arguments.FindInt("from") == call.arguments.FindInt("to")) {
    return "from and to have to be different elements.";
  }
  if (call.name == "press_key" &&
      !KeysAsText(*call.arguments.FindString("key"), 1)) {
    return base::StrCat({"There is no such key. It can be ", kKeyNames, "."});
  }
  const auto origin =
      url::Origin::Create(tab.contents()->GetLastCommittedURL());
  if (call.name == "type") {
    const std::string text = *call.arguments.FindString("text");
    auto resolved = filter_.Resolve(text, origin);
    if (!resolved) {
      return base::StrCat(
          {"The text has the placeholder ", FindPlaceholder(text),
           ", which stands for a private value of another site. Ask the user "
           "to fill it in."});
    }
    call.arguments.Set("text", std::move(*resolved));
  }
  if (call.name == "select_option") {
    const std::string option = *call.arguments.FindString("option");
    const auto wanted = Folded(option);
    std::string names;
    for (const auto& choice : target->choices) {
      const auto shown = filter_.Text(choice.text, origin);
      if (choice.value == option || Folded(choice.text) == wanted ||
          shown == option) {
        call.arguments.Set("option", choice.value);
        return std::nullopt;
      }
      base::StrAppend(&names, {names.empty() ? "" : ", ", shown});
    }
    if (target->choices.empty()) {
      return base::StrCat({Element(node),
                           " isn't a selection list. Click it, then click the "
                           "choice."});
    }
    if (target->choices.size() < kAllChoices) {
      return base::StrCat({"The list doesn't have this choice. It has:\n",
                           WrapPageText(tab, std::move(names))});
    }
  }
  return std::nullopt;
}

void AgentSession::ReviewAction(PendingCall call,
                                WorkTab& tab,
                                PageOutline fresh) {
  if (IsVerificationPage(fresh)) {
    BeginHandoff("verify", call.call_id);
    return;
  }
  if (call.name == "capture_page" && fresh.sensitive_page) {
    Finish(call.call_id,
           "No pictures of a page with a password or payment field on screen.",
           true);
    return;
  }
  if (auto problem = PrepareAction(call, tab, fresh)) {
    Finish(call.call_id, std::move(*problem), true);
    return;
  }
  const auto node = call.name == "press_key" ? std::optional(fresh.focused)
                                             : call.arguments.FindInt("node");
  const auto found = fresh.targets.find(
      node ? *node : call.arguments.FindInt("to").value_or(0));
  const auto* target = found == fresh.targets.end() ? nullptr : &found->second;
  if (target && target->sensitive_field && call.name != "scroll_to") {
    BeginHandoff("enter_information", call.call_id);
    return;
  }
  if (call.name == "set_checked" &&
      target->checked == call.arguments.FindBool("checked")) {
    Finish(call.call_id, "It's set that way already.");
    return;
  }
  if (MayProceed(call, JudgeAction(call, tab, fresh, target),
                 &AgentSession::LoadTab)) {
    PerformAction(std::move(call), tab, std::move(fresh));
  } else {
    // The tab is the user's while they think about the question.
    ReleaseTabLater();
  }
}

void AgentSession::PerformAction(PendingCall call,
                                 WorkTab& tab,
                                 PageOutline fresh) {
  if (handed_off_) {
    Finish(call.call_id, "The user has control of the tab right now.", true);
    return;
  }
  if (call.name == "capture_page") {
    CapturePage(call, tab, fresh.height);
    return;
  }
  if (call.name == "save_pdf") {
    SavePdf(call, tab);
    return;
  }
  if (!acting_call_.empty()) {
    // An action that was given up is still on its way. Starting over ends it.
    ReleaseTab();
    BindTab(call, tab);
    return;
  }
  auto request =
      BuildRequest(call, actor::ActorSurfaceHandle::From(tab.handle), fresh);
  if (!request) {
    Finish(call.call_id, "The browser couldn't start this action.", true);
    return;
  }
  if (call.name == "file_upload" &&
      !ArmAgentFilePicker(*tab.contents()->GetPrimaryMainFrame())) {
    Finish(call.call_id, "The browser couldn't open the file picker.", true);
    return;
  }
  const auto node = call.name == "press_key"
                        ? fresh.focused
                        : call.arguments.FindInt("node").value_or(0);
  const auto found = fresh.targets.find(node);
  const auto* target = found == fresh.targets.end() ? nullptr : &found->second;
  const Step step = ClassifyStep(call.name, call.arguments, fresh, target);
  opening_site_ = AgentSite(call.name == "open_url" ? call.destination
                            : call.history          ? call.history->url
                            : target                ? target->link
                                                    : GURL());
  // A form that the user said yes to may lead to another site, such as a
  // payment page. Reading that one needs access of its own.
  may_leave_site_ = !call.approved.empty() &&
                    (step == Step::kConsequential || step == Step::kSecret);
  opening_navigation_.reset();
  passed_origin_.reset();
  new_window_ = GURL();
  acting_call_ = call.call_id;
  std::vector<std::unique_ptr<actor::ToolRequest>> actions;
  actions.push_back(std::move(request));
  service_->PerformActions(
      task_id_, std::move(actions), actor::ActorTaskMetadata(),
      base::BindOnce(&AgentSession::OnActionComplete,
                     weak_factory_.GetWeakPtr(), std::move(call)));
}

void AgentSession::OnActionComplete(
    PendingCall call,
    std::vector<actor::ActionResultWithLatencyInfo> results,
    actor::TabObservationStrategy) {
  if (acting_call_ == call.call_id) {
    acting_call_.clear();
    ReleaseTabLater();
  }
  if (!HasCall(call.call_id)) {
    return;
  }
  if (const auto address = std::exchange(new_window_, GURL());
      !address.is_empty()) {
    // The page opened this window, so nobody had to guess the address.
    PendingCall open(call.call_id, "open_url",
                     base::DictValue().Set("new_tab", true));
    open.destination = address;
    open.from_link = true;
    OpenPage(std::move(open));
    return;
  }
  const auto failure = std::ranges::find_if(results, [&](const auto& action) {
    return !action.result || (!actor::IsOk(*action.result) &&
                              !TookKey(call, action.result->code));
  });
  if (failure != results.end() && failure->result) {
    if (const auto reason = NothingToScroll(call, failure->result->code);
        !reason.empty()) {
      Finish(call.call_id, std::string(reason));
      return;
    }
  }
  if (results.empty() || failure != results.end()) {
    Finish(call.call_id,
           failure != results.end() && failure->result
               ? DescribeActionFailure(failure->result->code)
               : std::string("The browser couldn't do it."),
           true);
    return;
  }
  if (call.name == "file_upload") {
    // With a picker the user would have control by now.
    Finish(call.call_id, "The page didn't open a file picker.", true);
    return;
  }
  if (auto* tab = TabOf(call)) {
    if (const auto site = AgentSite(call.destination);
        call.name == "open_url" && tab->Site() == site) {
      tab->AllowReading(site);
      tab->AllowUse(site);
    }
    call.performed = true;
    LoadTab(std::move(call));
  }
}

void AgentSession::ShowActionResult(PendingCall call,
                                    WorkTab& tab,
                                    PageOutline fresh) {
  auto before = std::exchange(tab.page, std::move(fresh));
  if (before && before->document == tab.page->document) {
    tab.page->source_id = before->source_id;
  }
  if (call.name == "set_checked") {
    const auto target = tab.page->targets.find(*call.arguments.FindInt("node"));
    if (target != tab.page->targets.end() &&
        target->second.checked != call.arguments.FindBool("checked")) {
      Finish(call.call_id,
             "The page didn't take the change. Try click instead.", true);
      return;
    }
  }
  if (batch_ && batch_->step_id == call.call_id) {
    const bool same_tab = batch_->tab == tab.id;
    Finish(call.call_id,
           same_tab
               ? std::string("Done.")
               : base::StrCat({"This opened tab ", tab.id, ". Go on there."}),
           /*error=*/!same_tab);
    return;
  }
  if (before && before->document == tab.page->document) {
    if (const auto changes =
            DescribeOutlineChanges(*before, *tab.page, kChangeBytes)) {
      RecordSource(tab);
      Finish(call.call_id, base::StrCat({DescribeTab(tab), "\n",
                                         WrapPageText(tab, *changes)}));
      return;
    }
  }
  ShowPage(call, tab, 0, call.name == "open_url" ? "Opened." : "Done.");
}

bool AgentSession::WaitsForText(const PendingCall& call) {
  return call.name == "wait" &&
         (call.arguments.contains("text") || call.arguments.contains("gone"));
}

void AgentSession::Wait(PendingCall call) {
  const bool has_text = WaitsForText(call);
  const auto limit = base::Milliseconds(
      call.arguments.FindInt("ms").value_or(has_text ? 5000 : 1000));
  call.wait_deadline = base::TimeTicks::Now() + limit;
  if (has_text) {
    LoadTab(std::move(call));
    return;
  }
  base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE,
      base::BindOnce(&AgentSession::OnWaited, weak_factory_.GetWeakPtr(),
                     std::move(call)),
      limit);
}

void AgentSession::OnWaited(PendingCall call) {
  if (!HasCall(call.call_id)) {
    return;
  }
  call.performed = !WaitsForText(call);
  if (call.performed) {
    LoadTab(std::move(call));
  } else {
    ReadTabPage(std::move(call));
  }
}

void AgentSession::CheckWait(PendingCall call,
                             WorkTab& tab,
                             PageOutline fresh) {
  const auto* text = call.arguments.Find("text");
  const auto* gone = call.arguments.Find("gone");
  if ((!text || fresh.Contains(*text)) && (!gone || !fresh.Contains(*gone))) {
    ShowActionResult(std::move(call), tab, std::move(fresh));
    return;
  }
  if (base::TimeTicks::Now() >= call.wait_deadline) {
    Finish(call.call_id,
           gone ? "The text is still there. Wait longer or read the page."
                : "The text didn't appear in time. Read the page to see what "
                  "it shows.",
           true);
    return;
  }
  call.retries = 0;
  base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE,
      base::BindOnce(&AgentSession::OnWaited, weak_factory_.GetWeakPtr(),
                     std::move(call)),
      kWaitStep);
}

}  // namespace krypton_agent
