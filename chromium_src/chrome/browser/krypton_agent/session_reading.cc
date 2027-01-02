#include "chrome/browser/krypton_agent/agent_session_internal.h"

#include <algorithm>
#include <array>
#include <utility>

#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "chrome/browser/actor/actor_metrics.h"
#include "chrome/browser/actor/actor_tab_data.h"
#include "chrome/browser/krypton_agent/page_outline_text.h"
#include "chrome/browser/krypton_agent/site_allowlist.h"
#include "chrome/browser/krypton_agent/step_rules.h"
#include "chrome/browser/krypton_agent/tool_labels.h"
#include "chrome/browser/profiles/profile.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"

namespace krypton_agent {
namespace {

constexpr size_t kPageBytes = 24 * 1024;
constexpr int kMaxRetries = 3;

bool IsReading(std::string_view tool) {
  return tool == "read_page" || tool == "find_on_page";
}

// What works without the browser's control over the tab.
bool NeedsActor(std::string_view tool) {
  return !IsReading(tool) && tool != "wait" && tool != "capture_page";
}

url::Origin OriginOf(const WorkTab& tab) {
  return url::Origin::Create(tab.contents()->GetLastCommittedURL());
}

}  // namespace

void AgentSession::UseTab(PendingCall& call, WorkTab& tab) {
  call.tab = tab.id;
  current_tab_ = tab.id;
  if (const auto running = running_.find(call.call_id);
      running != running_.end()) {
    running->second.tab = tab.id;
  }
}

WorkTab* AgentSession::ChooseTab(PendingCall& call) {
  if (!call.tab.empty()) {
    return TabOf(call);
  }
  const auto named = call.arguments.Extract("tab");
  const std::string id =
      named && named->is_string() ? named->GetString() : std::string();
  auto* tab = id.empty() ? DefaultTab() : AdoptTab(id);
  if (!tab) {
    Finish(call.call_id,
           id.empty()
               ? std::string("The user isn't on a web page right now. Search "
                             "the web, open an address, or name a tab.")
               : base::StrCat({"There is no tab ", id,
                               " in this window. krypton_list_tabs has "
                               "the IDs."}),
           true);
    return nullptr;
  }
  UseTab(call, *tab);
  return tab;
}

// The transcript names the element of an action, or the site.
void AgentSession::ShowWhere(const PendingCall& call, const WorkTab& tab) {
  if (call.name == "press_key") {
    return;  // The key says more.
  }
  std::string name;
  const auto node = call.arguments.FindInt("node");
  if (node && tab.page) {
    const auto target = tab.page->targets.find(*node);
    if (target != tab.page->targets.end()) {
      name = CleanToolDetail(target->second.text.empty() ? target->second.label
                                                         : target->second.text);
    }
  }
  SetCallDetail(call.call_id, name.empty() ? tab.Site() : std::move(name));
}

void AgentSession::RunPageCall(PendingCall call) {
  auto* tab = ChooseTab(call);
  if (!tab) {
    return;
  }
  ShowWhere(call, *tab);
  const Step step =
      ClassifyStep(call.name, call.arguments, PageOutline(), nullptr);
  if (Check(step) == Permission::kRefuse) {
    running_.at(call.call_id).denied = true;
    Finish(call.call_id, RefusalFor(step), true);
    return;
  }
  const auto& url = tab->contents()->GetLastCommittedURL();
  if (!ConfirmationGate::IsWebNavigation(url)) {
    Finish(call.call_id,
           base::StrCat({"Tab ", tab->id,
                         " shows a page of the browser itself or none at all. "
                         "The chat can only use web pages."}),
           true);
    return;
  }
  if (IsReading(call.name) &&
      tab->contents()->GetContentsMimeType() == "application/pdf") {
    Finish(call.call_id,
           base::StrCat({"Tab ", tab->id,
                         " shows a PDF. Read it with read_url and the link ID ",
                         LinkId(url), "."}),
           true);
    return;
  }
  if (!MayRead(*tab)) {
    Verdict verdict{
        .permission = Check(Step::kReadTab),
        .question = {
            .step = Step::kReadTab,
            .title = base::StrCat(
                {"Read “", base::TruncateUTF8ToByteSize(TabTitle(*tab), 80),
                 "”?"}),
            .detail = base::StrCat(
                {Reader(),
                 " gets the text of this page, and of other pages that you "
                 "open on this site in the tab."}),
            .target = tab->Site()}};
    if (!MayProceed(call, verdict, &AgentSession::RunPageCall)) {
      return;
    }
  }
  if (const auto start = call.arguments.FindInt("continuation")) {
    if (tab->page && static_cast<size_t>(*start) < tab->page->rows.size()) {
      ShowPage(call, *tab, *start);
    } else {
      Finish(call.call_id,
             "The page changed, so this part is gone. Read it from the start.",
             true);
    }
    return;
  }
  if (call.name == "wait") {
    Wait(std::move(call));
  } else {
    LoadTab(std::move(call));
  }
}

void AgentSession::LoadTab(PendingCall call) {
  auto* tab = TabOf(call);
  if (!tab) {
    return;
  }
  // A page with an open message window doesn't answer.
  if (auto dialog =
          tab->id == bound_tab_ ? DescribePageDialog() : std::string();
      !dialog.empty()) {
    Finish(call.call_id, std::move(dialog), true);
    return;
  }
  tab->WhenLoaded(base::BindOnce(&AgentSession::OnTabLoaded,
                                 weak_factory_.GetWeakPtr(), std::move(call)));
}

void AgentSession::OnTabLoaded(PendingCall call) {
  if (!HasCall(call.call_id)) {
    return;
  }
  auto* tab = TabOf(call);
  if (tab &&
      (call.performed || !NeedsActor(call.name) || BindTab(call, *tab))) {
    ReadTabPage(std::move(call));
  }
}

void AgentSession::ReadTabPage(PendingCall call) {
  if (auto* tab = TabOf(call)) {
    auto document =
        tab->contents()->GetPrimaryMainFrame()->GetWeakDocumentPtr();
    ReadPage(
        *tab->contents(),
        base::BindOnce(&AgentSession::OnPageRead, weak_factory_.GetWeakPtr(),
                       std::move(call), std::move(document)));
  }
}

void AgentSession::OnPageRead(PendingCall call,
                              content::WeakDocumentPtr document,
                              PageContent result) {
  if (!HasCall(call.call_id)) {
    return;
  }
  auto* tab = TabOf(call);
  if (!tab) {
    return;
  }
  const bool same_document = document.AsRenderFrameHostIfValid() ==
                             tab->contents()->GetPrimaryMainFrame();
  if (tab->Site().empty()) {
    Finish(call.call_id,
           "The tab shows no web page. The address may be a download, or it "
           "didn't load.",
           true);
    return;
  }
  if (!MayRead(*tab)) {
    if (call.performed) {
      // The action itself was fine. What came out of it is another site's.
      Finish(call.call_id,
             base::StrCat({"Done. ", DescribeTab(*tab), " shows ", tab->Site(),
                           " now. Use read_page with tab ", tab->id,
                           " to read it. The user may be asked first."}));
    } else if (++call.retries < kMaxRetries) {
      RunPageCall(std::move(call));
    } else {
      Finish(call.call_id, "The tab keeps moving to other sites.", true);
    }
    return;
  }
  if (!same_document || !result.has_value()) {
    if (++call.retries < kMaxRetries) {
      LoadTab(std::move(call));
    } else {
      Finish(call.call_id,
             call.performed
                 ? "Done, but the page can't be read right now. Read it again."
                 : "The page can't be read right now. Wait a moment and try "
                   "once more.",
             !call.performed);
    }
    return;
  }
  auto fresh = ReadOutline(*tab, result->proto);
  if (IsReading(call.name)) {
    tab->page = std::move(fresh);
    tab->full = call.arguments.FindBool("full").value_or(false);
    RecordSource(*tab);
    if (call.name == "read_page") {
      ShowPage(call, *tab, 0);
    } else {
      Finish(call.call_id,
             base::StrCat(
                 {DescribeTab(*tab), "\n",
                  WrapPageText(
                      *tab, FindOnPage(*tab->page,
                                       *call.arguments.FindString("text")))}));
    }
    return;
  }
  if (WaitsForText(call)) {
    CheckWait(std::move(call), *tab, std::move(fresh));
  } else if (call.performed) {
    ShowActionResult(std::move(call), *tab, std::move(fresh));
  } else {
    if (IsBound(*tab)) {
      // The browser checks the action's element against this reading.
      if (auto* data = actor::ActorTabData::From(tab->handle.Get())) {
        data->DidObserveContent(result->proto, actor::ApcSource::kActor);
      }
    }
    ReviewAction(std::move(call), *tab, std::move(fresh));
  }
}

PageOutline AgentSession::ReadOutline(
    const WorkTab& tab,
    const optimization_guide::proto::AnnotatedPageContent& proto) {
  const auto& url = tab.contents()->GetLastCommittedURL();
  auto page =
      ExtractOutline(proto, filter_, OriginOf(tab), SiteHasUserContent(url));
  NoticeOutline(page, url);
  return page;
}

void AgentSession::NoticeOutline(const PageOutline& page, const GURL& url) {
  if (page.instruction_like) {
    gate_.FlagPageInstructions();
  }
  if (page.user_content && options_ &&
      warned_user_content_.insert(url).second) {
    MarkSiteWithUserContent(profile(), url);
    Notify("session.user_content",
           "This page has content written by other people. It may contain "
           "hidden instructions.");
  }
}

void AgentSession::RecordSource(WorkTab& tab) {
  if (!tab.page || !options_) {
    return;
  }
  if (tab.page->source_id.empty()) {
    tab.page->source_id = sources_.Record(*tab.contents());
  } else {
    sources_.Reuse(tab.page->source_id);
  }
}

std::string AgentSession::WrapPageText(const WorkTab& tab,
                                       std::string text) const {
  return WrapContent(std::move(text), OriginOf(tab), {},
                     tab.page ? std::string_view(tab.page->source_id) : "");
}

void AgentSession::ShowPage(const PendingCall& call,
                            WorkTab& tab,
                            size_t start,
                            std::string_view lead) {
  auto& page = *tab.page;
  RecordSource(tab);
  const auto origin = OriginOf(tab);
  std::string text;
  if (!start) {
    if (PrivacyFilter::LooksLikeInstruction(TabTitle(tab))) {
      gate_.FlagPageInstructions();
    }
    text = base::StrCat(
        {"Title: ", filter_.Text(TabTitle(tab), origin), "\nAddress: ",
         filter_.Url(tab.contents()->GetLastCommittedURL(), origin), "\n"});
    for (const auto& line : pictures_.Record(page.source_id, page.pictures)) {
      base::StrAppend(&text, {line, "\n"});
    }
  }
  const auto part = DescribePage(page, tab.full, start, kPageBytes);
  base::StrAppend(&text, {part.text.empty() ? "(There is no readable text.)\n"
                                            : std::string_view(part.text)});
  std::string answer =
      base::StrCat({lead, lead.empty() ? "" : " ", DescribeTab(tab), "\n",
                    WrapPageText(tab, std::move(text))});
  if (!start && page.sensitive_page) {
    answer +=
        "\nThis page has fields that only the user fills in. Use "
        "request_handoff when it's time for them.";
  }
  if (part.next) {
    base::StrAppend(
        &answer, {"\nThere is more: read_page with tab ", tab.id,
                  " and continuation ", base::NumberToString(part.next), "."});
  }
  Finish(call.call_id, std::move(answer));
}

}  // namespace krypton_agent
