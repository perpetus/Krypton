#include <algorithm>
#include <utility>

#include "base/json/string_escape.h"
#include "base/logging.h"
#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "chrome/browser/krypton_agent/agent_session_internal.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "content/public/browser/web_contents.h"

namespace krypton_agent {

void AgentSession::RunOrganization(PendingCall call) {
  const auto& operation = *Organization::Find(call.name);
  if (operation.step != Step::kSeeTabs) {
    Verdict verdict;
    if (const auto* url = call.arguments.FindString("url")) {
      if (call.destination.is_empty()) {
        const auto address = ResolveAddress(*url, FindTab(current_tab_));
        if (!address) {
          Finish(call.call_id,
                 "This isn't an address that the chat can open. Use one that "
                 "starts with http or https, or a link ID from this chat such "
                 "as L17.",
                 true);
          return;
        }
        call.destination = address->url;
        call.from_link = address->from_link;
        call.arguments.Set("url", address->url.spec());
      }
      verdict = JudgeOpening(call, nullptr);
    } else {
      auto summary =
          organization_.Describe(operation, call.arguments, *window());
      verdict.permission = Check(summary.step);
      verdict.question = {.step = summary.step,
                          .title = std::move(summary.title),
                          .detail = std::move(summary.detail)};
      const auto* tabs = call.arguments.FindList("tabs");
      if (call.name == "krypton_close_tabs" &&
          verdict.permission == Permission::kAsk &&
          std::ranges::all_of(*tabs, [this](const base::Value& id) {
            const auto* tab = AdoptTab(id.GetString());
            return tab && tab->opened;
          })) {
        // The chat cleans up after itself.
        verdict.permission = Permission::kAllow;
      }
    }
    if (!MayProceed(call, verdict, &AgentSession::RunOrganization)) {
      return;
    }
  }
  const auto self = weak_factory_.GetWeakPtr();
  auto result =
      organization_.Run(operation, call.arguments, *window(), filter_);
  if (!self || !HasCall(call.call_id)) {
    return;  // Closing the last tab closes the window and ends the chat.
  }
  LOG(INFO) << "Krypton Agent organization call " << operation.name
            << (result.error ? " refused" : " completed");
  if (auto* opened = result.opened.Get()) {
    if (auto* tab = AdoptTab(*opened, /*opened=*/true)) {
      call.tab = tab->id;
      running_.at(call.call_id).tab = tab->id;
      tab->WhenLoaded(base::BindOnce(&AgentSession::ShowOpenedTab,
                                     weak_factory_.GetWeakPtr(),
                                     std::move(call)));
      return;
    }
  }
  if (result.page_derived) {
    if (PrivacyFilter::LooksLikeInstruction(result.text)) {
      gate_.FlagPageInstructions();
    }
    result.text = WrapContent(std::move(result.text), url::Origin());
  }
  Finish(call.call_id, std::move(result.text), result.error);
}

void AgentSession::ShowOpenedTab(PendingCall call) {
  if (!HasCall(call.call_id)) {
    return;
  }
  auto* tab = TabOf(call);
  if (!tab) {
    return;
  }
  const auto& url = tab->contents()->GetLastCommittedURL();
  const auto origin = url::Origin::Create(url);
  Finish(call.call_id,
         base::StrCat(
             {"Opened. ", DescribeTab(*tab), "\n",
              WrapContent(
                  base::StrCat({"Title: ", filter_.Text(TabTitle(*tab), origin),
                                "\nAddress: ", filter_.Url(url, origin)}),
                  origin)}));
}

}  // namespace krypton_agent
