#include <utility>

#include "base/json/string_escape.h"
#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "chrome/browser/krypton_agent/agent_session_internal.h"
#include "chrome/browser/krypton_agent/site_allowlist.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "content/public/browser/web_contents.h"

namespace krypton_agent {

std::string AgentSession::ProviderText(const ChatMessage& message) {
  std::string names;
  bool first = true;
  for (const auto& context : message.context_tabs) {
    auto* tab = context.tab.Get();
    auto* work = tab ? AdoptTab(*tab) : nullptr;
    if (!work) {
      continue;
    }
    work->AllowReading(AgentSite(context.url));
    base::StrAppend(&names, {names.empty() ? "" : ", ", work->id});
    if (std::exchange(first, false)) {
      current_tab_ = work->id;
    }
    if (IsActiveTab(*work)) {
      names += " on screen";
    }
    // A chat beside a page sends it along every time, so its name and address
    // go only once.
    const auto& url = work->contents()->GetLastCommittedURL();
    if (std::exchange(named_tabs_[work->id], url) == url) {
      continue;
    }
    const auto origin = url::Origin::Create(url);
    const auto title = TabTitle(*work);
    if (PrivacyFilter::LooksLikeInstruction(title)) {
      gate_.FlagPageInstructions();
    }
    names.push_back(' ');
    base::EscapeJSONString(
        filter_.Text(base::TruncateUTF8ToByteSize(title, 160), origin),
        /*put_in_quotes=*/true, &names);
    base::StrAppend(&names, {" ", filter_.Url(url, origin)});
  }
  return names.empty() ? message.text
                       : base::StrCat({message.text,
                                       "\n\n[Added by the browser. Tabs with "
                                       "this message: ",
                                       names, "]"});
}

void AgentSession::RunTabListCall(PendingCall call) {
  Verdict verdict{
      .permission = Check(Step::kSeeTabs),
      .question = {
          .step = Step::kSeeTabs,
          .title = options_ && !options_->program.empty()
                       ? base::StrCat({"Show your open tabs to ",
                                       options_->program, "?"})
                       : std::string("Show your open tabs to this chat?"),
          .detail = base::StrCat(
              {Reader(),
               " gets the titles and addresses of your tabs and the names of "
               "your folders and Spaces. ",
               Actor(/*starts_sentence=*/true),
               " still asks before it reads a page."})}};
  if (verdict.permission == Permission::kAsk && tab_list_consent_) {
    if (!*tab_list_consent_) {
      Deny(call);
      return;
    }
    verdict.permission = Permission::kAllow;
  }
  if (!MayProceed(call, verdict, &AgentSession::RunTabListCall)) {
    return;
  }
  if (call.name == "current_tab") {
    DescribeCurrentTab(call);
  } else {
    RunOrganization(std::move(call));
  }
}

void AgentSession::DescribeCurrentTab(const PendingCall& call) {
  auto* active = window()->GetActiveTabInterface();
  auto* tab = active && InWindow(*active) &&
                      ConfirmationGate::IsWebNavigation(
                          active->GetContents()->GetLastCommittedURL())
                  ? AdoptTab(*active)
                  : nullptr;
  if (!tab) {
    Finish(call.call_id, "The user isn't on a web page right now.");
    return;
  }
  const auto& url = tab->contents()->GetLastCommittedURL();
  const auto origin = url::Origin::Create(url);
  const auto title = TabTitle(*tab);
  if (PrivacyFilter::LooksLikeInstruction(title)) {
    gate_.FlagPageInstructions();
  }
  named_tabs_[tab->id] = url;
  Finish(
      call.call_id,
      base::StrCat(
          {"Tab ", tab->id, "\n",
           WrapContent(base::StrCat({"Title: ", filter_.Text(title, origin),
                                     "\nAddress: ", filter_.Url(url, origin)}),
                       origin)}));
}

}  // namespace krypton_agent
