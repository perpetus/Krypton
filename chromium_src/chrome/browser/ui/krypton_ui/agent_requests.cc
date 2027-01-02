// Copyright 2027 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/agent_requests.h"

#include <algorithm>
#include <iterator>
#include <utility>
#include <vector>

#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "chrome/browser/krypton_agent/programs/program_answer.h"
#include "chrome/browser/krypton_agent/site_allowlist.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/krypton_ui/agent_records.h"
#include "components/prefs/pref_service.h"
#include "krypton_ui/abi/agent.h"
#include "krypton_ui/abi/ui.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace krypton_ui {

using krypton_agent::SignInDecision;
using records::Flag;
using records::IsSet;
using records::Text;
using records::ToKr;

namespace {

struct Handoff {
  std::string_view reason;
  std::string_view title;
  // What the one who asks does about it, after its name.
  std::string_view promise;
  std::string_view task;  // What to do, before the name of the page.
};

constexpr Handoff kHandoffs[] = {
    {"sign_in", "Sign in yourself", " never sees your password. ", "Sign in"},
    {"verify", "Show that you're a person", "", "Finish the check"},
    {"enter_information", "Fill this in yourself",
     " leaves codes and payment details to you. ", "Fill them in"},
    {"take_over", "Your turn in the browser", "", "Finish the step"},
};

constexpr std::string_view kConnectDetail =
    "It can read your tabs, open pages, and click and type, also on sites "
    "where you're signed in. Krypton still asks you before it sends, buys, "
    "deletes, uploads or signs in.\n\nA web page can try to mislead it, and "
    "Krypton can't stop what it then does on this computer. Only allow a "
    "program that you trust.";

// Requests of the chat and of programs come through the same list, in every
// window.
KrAgentRecordId NextRequest() {
  static KrAgentRecordId last = 0;
  return ++last;
}

}  // namespace

AgentRequests::AgentRequests(Profile& profile,
                             AgentUi& ui,
                             Delegate& delegate,
                             Of of)
    : profile_(profile), ui_(ui), delegate_(delegate), of_(of) {}

AgentRequests::~AgentRequests() {
  Clear();
}

bool AgentRequests::CanAsk() const {
  return ui_->visible() || ui_->has_bar_chat();
}

const KrShellUI* AgentRequests::Surface() const {
  return of_ == Of::kPrograms ? ui_->overview() : ui_->chat();
}

void AgentRequests::AskAction(const base::DictValue& action,
                              Decision decision,
                              const Asker& asker) {
  if (!CanAsk()) {
    std::move(decision).Run(false);
    return;
  }
  const GURL destination(Text(action, "url"));
  const bool navigation = IsSet(action, "navigation");
  const bool user_content =
      navigation && destination.is_valid() &&
      krypton_agent::IsKnownUserContentSite(*profile_, destination);
  std::string always_allow;
  if (navigation && IsSet(action, "can_always_allow") &&
      destination.SchemeIs("https") &&
      !profile_->GetPrefs()->IsManagedPreference(
          krypton_agent::kSiteAllowlist)) {
    always_allow = url::Origin::Create(destination).Serialize();
  }
  std::string detail(Text(action, "detail"));
  if (user_content) {
    base::StrAppend(&detail, {"\n\n", krypton_agent::kUserContentWarning});
  }
  const auto target = Text(action, "target");
  Add({.kind = static_cast<uint32_t>(navigation ? KR_AGENT_REQUEST_NAVIGATION
                                                : KR_AGENT_REQUEST_ACTION),
       .flags = Flag(user_content, KR_AGENT_REQUEST_USER_CONTENT) |
                Flag(!always_allow.empty(), KR_AGENT_REQUEST_CAN_ALWAYS_ALLOW),
       .title = std::string(Text(action, "title")),
       .detail = std::move(detail),
       .target = std::string(
           target.empty() ? destination.possibly_invalid_spec() : target),
       .always_allow = std::move(always_allow),
       .connection = asker.connection,
       .decision = std::move(decision)});
}

void AgentRequests::AskHandoff(std::string_view reason,
                               std::string_view page,
                               Decision decision,
                               const Asker& asker) {
  const auto* found = std::ranges::find(kHandoffs, reason, &Handoff::reason);
  const auto& handoff =
      found == std::end(kHandoffs) ? *std::prev(found) : *found;
  const std::string place =
      page.empty()
          ? std::string(" in the tab")
          : base::StrCat(
                {" on “", base::TruncateUTF8ToByteSize(page, 120), "”"});
  Add({.kind = KR_AGENT_REQUEST_HANDOFF,
       .title = std::string(handoff.title),
       .detail = base::StrCat(
           {handoff.promise.empty() ? std::string_view() : asker.name,
            handoff.promise, handoff.task, place, ", then choose Continue."}),
       .connection = asker.connection,
       .decision = std::move(decision)});
}

void AgentRequests::AskConnect(const krypton_agent::ProgramIdentity& program,
                               ConnectAnswer answer,
                               const Asker& asker) {
  if (!CanAsk()) {
    std::move(answer).Run(krypton_agent::ProgramAnswer::kDeny);
    return;
  }
  Add({.kind = KR_AGENT_REQUEST_CONNECT,
       .flags = Flag(!program.key.empty(), KR_AGENT_REQUEST_CAN_ALWAYS_ALLOW),
       .title = base::StrCat({asker.name, " wants to use Krypton"}),
       .detail = base::StrCat(
           {kConnectDetail, "\n\n",
            program.signer.empty()
                ? std::string("Nobody signed this program, so Krypton can't "
                              "tell who made it.")
                : base::StrCat({"Signed by ", program.signer, "."})}),
       .target = program.path.AsUTF8Unsafe(),
       .connection = asker.connection,
       .connect_answer = std::move(answer)});
}

void AgentRequests::AskSignIn(std::string site,
                              SignInAnswer answer,
                              const Asker& asker) {
  if (!CanAsk()) {
    std::move(answer).Run(SignInDecision::kDeny);
    return;
  }
  Add({.kind = KR_AGENT_REQUEST_SIGN_IN,
       .flags = KR_AGENT_REQUEST_CAN_ALLOW_IN_CHAT,
       .title = base::StrCat({"Read ", site, " with your sign-in?"}),
       .detail = base::StrCat(
           {"The page loads in the background as you see it. ",
            asker.connection ? std::string_view(asker.name)
                             : std::string_view("The AI provider"),
            " gets its text, without passwords and payment details."}),
       .target = std::move(site),
       .connection = asker.connection,
       .sign_in_answer = std::move(answer)});
}

void AgentRequests::Add(Request request) {
  const auto id = NextRequest();
  const auto added = requests_.emplace(id, std::move(request)).first;
  Upsert(id, added->second);
  if (of_ == Of::kChat && !ui_->visible() && ui_->has_bar_chat()) {
    // The question arrives with the chat. The user may be typing elsewhere, so
    // it doesn't take the keyboard.
    ui_->Show(/*focus=*/false);
  }
  delegate_->OnRequestsChanged();
}

void AgentRequests::Upsert(KrAgentRecordId id, const Request& request) {
  const auto* ui = Surface();
  if (KR_HAS_SLOT(ui, KrShellUI, upsert_agent_request) &&
      ui->upsert_agent_request) {
    const KrAgentRequest record{.struct_size = sizeof(KrAgentRequest),
                                .id = id,
                                .kind = request.kind,
                                .flags = request.flags,
                                .title = ToKr(request.title),
                                .detail = ToKr(request.detail),
                                .target = ToKr(request.target),
                                .connection = request.connection};
    ui->upsert_agent_request(ui->self, &record);
    published_.insert(id);
  }
}

void AgentRequests::Remove(KrAgentRecordId id) {
  const auto* ui = Surface();
  if (published_.contains(id) &&
      KR_HAS_SLOT(ui, KrShellUI, remove_agent_request) &&
      ui->remove_agent_request) {
    ui->remove_agent_request(ui->self, id);
    published_.erase(id);
  }
}

void AgentRequests::Publish() {
  for (const auto id : std::vector(published_.begin(), published_.end())) {
    if (!requests_.contains(id)) {
      Remove(id);
    }
  }
  for (const auto& [id, request] : requests_) {
    Upsert(id, request);
  }
}

void AgentRequests::Decline(Request request) {
  if (request.sign_in_answer) {
    std::move(request.sign_in_answer).Run(SignInDecision::kDeny);
  } else if (request.connect_answer) {
    std::move(request.connect_answer).Run(krypton_agent::ProgramAnswer::kDeny);
  } else {
    std::move(request.decision).Run(false);
  }
}

void AgentRequests::Clear() {
  for (auto& [id, request] : std::exchange(requests_, {})) {
    Remove(id);
    Decline(std::move(request));
  }
}

void AgentRequests::Clear(KrAgentRecordId connection) {
  std::vector<KrAgentRecordId> ending;
  for (const auto& [id, request] : requests_) {
    if (request.connection == connection) {
      ending.push_back(id);
    }
  }
  for (const auto id : ending) {
    if (auto request = requests_.extract(id)) {
      Remove(id);
      Decline(std::move(request.mapped()));
    }
  }
}

KrResult AgentRequests::Respond(KrAgentRecordId id, uint32_t decision) {
  const auto found = requests_.find(id);
  if ((of_ == Of::kChat && !ui_->visible()) || found == requests_.end() ||
      decision > KR_AGENT_ALLOW_SITE_IN_CHAT) {
    return KR_ERR_INVALID_ARGUMENT;
  }
  const bool sign_in = found->second.kind == KR_AGENT_REQUEST_SIGN_IN;
  const bool connect = found->second.kind == KR_AGENT_REQUEST_CONNECT;
  if (connect && decision == KR_AGENT_ALWAYS_ALLOW_SITE &&
      !(found->second.flags & KR_AGENT_REQUEST_CAN_ALWAYS_ALLOW)) {
    return KR_ERR_INVALID_ARGUMENT;
  }
  const auto& always_allow = found->second.always_allow;
  if (decision == KR_AGENT_ALLOW_SITE_IN_CHAT && !sign_in) {
    return KR_ERR_INVALID_ARGUMENT;
  }
  if (decision == KR_AGENT_ALWAYS_ALLOW_SITE && !sign_in && !connect &&
      (always_allow.empty() ||
       !krypton_agent::SetAgentSiteAllowlistEntry(*profile_, always_allow,
                                                  /*allowed=*/true,
                                                  /*user_content=*/true))) {
    return KR_ERR_INVALID_ARGUMENT;
  }
  auto request = std::move(requests_.extract(found).mapped());
  Remove(id);
  if (request.kind == KR_AGENT_REQUEST_HANDOFF && decision == KR_AGENT_DENY) {
    delegate_->OnHandoffDeclined();
  }
  if (connect) {
    using krypton_agent::ProgramAnswer;
    std::move(request.connect_answer)
        .Run(decision == KR_AGENT_DENY ? ProgramAnswer::kDeny
             : decision == KR_AGENT_ALWAYS_ALLOW_SITE
                 ? ProgramAnswer::kAlwaysAllow
                 : ProgramAnswer::kAllow);
  } else if (sign_in) {
    std::move(request.sign_in_answer)
        .Run(decision == KR_AGENT_DENY ? SignInDecision::kDeny
             : decision == KR_AGENT_ALLOW_SITE_IN_CHAT
                 ? SignInDecision::kAllowInChat
                 : SignInDecision::kAllowOnce);
  } else {
    std::move(request.decision).Run(decision != KR_AGENT_DENY);
  }
  delegate_->OnRequestsChanged();
  return KR_OK;
}

}  // namespace krypton_ui
