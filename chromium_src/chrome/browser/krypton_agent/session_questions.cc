#include "chrome/browser/krypton_agent/agent_session_internal.h"

#include <utility>

#include "base/strings/escape.h"
#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "base/task/bind_post_task.h"
#include "chrome/browser/krypton_agent/site_allowlist.h"
#include "chrome/browser/krypton_agent/step_rules.h"
#include "chrome/browser/profiles/profile.h"
#include "content/public/browser/web_contents.h"
#include "net/base/url_util.h"

namespace krypton_agent {
namespace {

constexpr std::string_view kDenied =
    "The user said no to this step. Don't try to reach it another way. Ask "
    "what they want instead.";
constexpr std::string_view kCantAsk =
    "This step needs the user's yes, and this session can't ask for it.";
constexpr std::string_view kReadOnly =
    "Not allowed: the user chose Read only. You can read pages and search, but "
    "not click, type, or change tabs. Tell the user in one sentence and don't "
    "try another way.";

std::string Quoted(std::string_view text, size_t limit) {
  const std::string line = base::CollapseWhitespaceASCII(text, false);
  const auto part = base::TruncateUTF8ToByteSize(line, limit);
  return base::StrCat({"“", part, part.size() < line.size() ? "…" : "", "”"});
}

// How a person would call the element.
std::string NameOf(const PageTarget* target) {
  const std::string_view name = !target ? std::string_view()
                                : target->text.empty()
                                    ? std::string_view(target->label)
                                    : std::string_view(target->text);
  return name.empty() ? std::string("a part of the page without a name")
                      : Quoted(name, 80);
}

// What the action is, for the title of its question.
std::string ActionTitle(const PendingCall& call, const PageTarget* target) {
  const auto& name = call.name;
  if (name == "click" || name == "drag_and_release") {
    return base::StrCat({"Click ", NameOf(target), "?"});
  }
  if (name == "type") {
    return base::StrCat({"Type into ", NameOf(target), "?"});
  }
  if (name == "press_key") {
    const auto* key = call.arguments.FindString("key");
    const auto pressed = Quoted(key ? *key : "", 12);
    return target
               ? base::StrCat({"Press ", pressed, " on ", NameOf(target), "?"})
               : base::StrCat({"Press ", pressed, " on this page?"});
  }
  if (name == "select_option" || name == "set_checked") {
    return base::StrCat({"Change ", NameOf(target), "?"});
  }
  if (name == "file_upload") {
    return "Choose a file for this page?";
  }
  if (name == "answer_dialog") {
    return call.arguments.FindBool("accept").value_or(false)
               ? "Accept what the page asks?"
               : "Dismiss what the page asks?";
  }
  if (name == "go_back" || name == "go_forward") {
    return "Go to another page that this tab had open?";
  }
  return "Use this page?";
}

// What goes into the page.
std::string InputDetail(const PendingCall& call) {
  const auto* text =
      call.name == "type" ? call.arguments.FindString("text") : nullptr;
  if (!text) {
    return {};
  }
  return base::StrCat({"Text: ", Quoted(*text, 400),
                       call.arguments.FindBool("enter").value_or(false)
                           ? ", and then it presses Enter."
                           : ""});
}

// Takes the more serious answer, and adds why.
void Raise(Verdict& verdict, Permission permission, Step step) {
  if (permission > verdict.permission) {
    verdict.permission = permission;
    verdict.question.step = step;
  }
}

void AddDetail(Question& question, std::string_view text) {
  base::StrAppend(&question.detail,
                  {question.detail.empty() ? "" : "\n", text});
}

}  // namespace

PermissionLevel AgentSession::Level() const {
  return options_ && options_->level
             ? *options_->level
             : GetPermissionLevel(*profile_->GetPrefs());
}

std::string AgentSession::Actor(bool starts_sentence) const {
  return options_ && !options_->program.empty() ? options_->program
         : starts_sentence                      ? "The chat"
                                                : "the chat";
}

std::string AgentSession::Reader() const {
  return options_ && !options_->program.empty() ? options_->program
                                                : "The AI provider";
}

// Why the user is asked.
std::string AgentSession::StepDetail(std::string_view tool, Step step) const {
  if (tool == "file_upload") {
    return "You pick the file yourself. The page gets it.";
  }
  switch (step) {
    case Step::kReadTab:
      return base::StrCat(
          {Reader(),
           " gets a picture of the page with everything that it "
           "shows."});
    case Step::kActOnPage:
      return base::StrCat({"If you allow it, ", Actor(),
                           " can click and type on this site in this tab. It "
                           "still asks before it sends, buys or deletes "
                           "something."});
    case Step::kSecret:
      return "This can send, buy, change or delete something, and the page "
             "also has a field for a password or payment details.";
    default:
      return "This can send, buy, change or delete something.";
  }
}

Permission AgentSession::Check(Step step) const {
  if (!profile_) {
    return Permission::kRefuse;
  }
  const auto permission = CheckStep(Level(), step, careful());
  return permission == Permission::kAsk && (!options_ || !options_->review)
             ? Permission::kRefuse
             : permission;
}

Permission AgentSession::CheckAddress(Step step, const GURL& url) const {
  auto permission = Check(step);
  if (permission == Permission::kAllow && net::IsLocalhost(url) &&
      Level() != PermissionLevel::kFullAccess) {
    // What runs on the user's own computer often trusts everyone there.
    permission = options_ && options_->review ? Permission::kAsk
                                              : Permission::kRefuse;
  }
  return permission == Permission::kAsk && !careful() && SiteApproved(url)
             ? Permission::kAllow
             : permission;
}

bool AgentSession::SiteApproved(const GURL& url) const {
  const auto site = AgentSite(url);
  return !site.empty() &&
         (approved_sites_.contains(site) || IsAllowlisted(profile(), url));
}

bool AgentSession::MayRead(const WorkTab& tab) const {
  return tab.readable() || Check(Step::kReadTab) == Permission::kAllow ||
         (tab.opened && tab.contents() &&
          SiteApproved(tab.contents()->GetLastCommittedURL()));
}

bool AgentSession::MayUse(const WorkTab& tab) const {
  return tab.usable() || (tab.opened && tab.contents() &&
                          SiteApproved(tab.contents()->GetLastCommittedURL()));
}

void AgentSession::JudgeText(std::string_view text,
                             const url::Origin& destination,
                             Verdict& verdict) const {
  const auto permission = Check(Step::kSendDataElsewhere);
  if (permission == Permission::kAllow) {
    return;
  }
  // Ordinary words of a page turn up in every question. After a page tried to
  // give orders, any trace counts.
  const auto source =
      filter_.FindTaint(text, destination, /*allow_same_origin=*/true,
                        careful() ? PrivacyFilter::Copied::kAnything
                                  : PrivacyFilter::Copied::kPassage);
  if (!source && !filter_.taint_saturated()) {
    return;
  }
  auto& question = verdict.question;
  Raise(verdict, permission, Step::kSendDataElsewhere);
  question.step = Step::kSendDataElsewhere;
  question.site.clear();
  question.can_always_allow = false;
  AddDetail(question,
            source && !source->opaque()
                ? base::StrCat({"This takes text from ", source->host(), " to ",
                                destination.host(), "."})
                : base::StrCat({"This may contain text that ", Actor(),
                                " read elsewhere, such as in your history."}));
}

void AgentSession::JudgeAddress(const GURL& address,
                                bool from_link,
                                Verdict& verdict) const {
  if (from_link) {
    // A page wrote this address, so the agent can't have put anything into it.
    return;
  }
  const std::string text = base::UnescapeURLComponent(
      address.spec(),
      base::UnescapeRule::SPACES | base::UnescapeRule::PATH_SEPARATORS |
          base::UnescapeRule::URL_SPECIAL_CHARS_EXCEPT_PATH_SEPARATORS |
          base::UnescapeRule::REPLACE_PLUS_WITH_SPACE);
  JudgeText(text, url::Origin::Create(address), verdict);
  const auto permission = Check(Step::kSendDataElsewhere);
  if (permission != Permission::kAllow && PrivacyFilter::ContainsSecret(text)) {
    Raise(verdict, permission, Step::kSendDataElsewhere);
    verdict.question.can_always_allow = false;
    AddDetail(verdict.question,
              "The address contains a long code, which can be private.");
  }
}

Verdict AgentSession::JudgeOpening(const PendingCall& call,
                                   const WorkTab* tab) {
  const auto site = AgentSite(call.destination);
  Verdict verdict{.permission =
                      CheckAddress(Step::kOpenSite, call.destination),
                  .question = {.step = Step::kOpenSite,
                               .title = base::StrCat({"Open ", site, "?"}),
                               .address = call.destination,
                               .can_always_allow = true,
                               .site = site}};
  auto& question = verdict.question;
  if (tab && !tab->opened && !MayUse(*tab)) {
    // The tab is the user's own.
    Raise(verdict, Check(Step::kActOnPage), Step::kActOnPage);
    question.detail = base::StrCat(
        {"It replaces the page ", Quoted(TabTitle(*tab), 80), " in its tab."});
  } else {
    question.detail = base::StrCat({"It opens in the background, and ", Actor(),
                                    " can read and use this site."});
  }
  JudgeAddress(call.destination, call.from_link, verdict);
  return verdict;
}

Verdict AgentSession::JudgeAction(const PendingCall& call,
                                  const WorkTab& tab,
                                  const PageOutline& page,
                                  const PageTarget* target) {
  const Step step = ClassifyStep(call.name, call.arguments, page, target);
  Verdict verdict{.permission = Check(step),
                  .question = {.step = step,
                               .title = ActionTitle(call, target),
                               .detail = InputDetail(call),
                               .target = tab.Site()}};
  auto& question = verdict.question;
  if (call.name == "capture_page") {
    question.title =
        base::StrCat({"Share a picture of ", Quoted(TabTitle(tab), 80), "?"});
  }
  if (step == Step::kActOnPage && verdict.permission == Permission::kAsk &&
      !careful() && MayUse(tab)) {
    verdict.permission = Permission::kAllow;
  }
  if (verdict.permission != Permission::kAllow) {
    AddDetail(question, StepDetail(call.name, step));
  }
  const GURL destination = call.history                     ? call.history->url
                           : call.name == "click" && target ? target->link
                                                            : GURL();
  if (const auto site = AgentSite(destination);
      !site.empty() && site != tab.Site()) {
    const auto permission = CheckAddress(Step::kOpenSite, destination);
    if (permission != Permission::kAllow) {
      Raise(verdict, permission, Step::kOpenSite);
      question.address = destination;
      question.site = site;
      AddDetail(question, base::StrCat({"It leads to ", site, "."}));
    }
  }
  if (call.name == "type") {
    if (const auto* text = call.arguments.FindString("text")) {
      JudgeText(*text,
                url::Origin::Create(tab.contents()->GetLastCommittedURL()),
                verdict);
    }
  }
  return verdict;
}

bool AgentSession::MayProceed(PendingCall& call,
                              const Verdict& verdict,
                              Next next) {
  const auto& question = verdict.question;
  if (verdict.permission == Permission::kAllow ||
      (verdict.permission == Permission::kAsk &&
       call.approved == question.Text())) {
    return true;
  }
  if (verdict.permission == Permission::kRefuse) {
    if (const auto running = running_.find(call.call_id);
        running != running_.end()) {
      running->second.denied = true;
    }
    Finish(call.call_id, RefusalFor(question.step), true);
    return false;
  }
  Ask(question,
      base::BindOnce(&AgentSession::OnCallAnswered, weak_factory_.GetWeakPtr(),
                     std::move(call), question, next));
  return false;
}

void AgentSession::Ask(Question question,
                       base::OnceCallback<void(bool)> answer) {
  if (!options_ || !options_->review) {
    std::move(answer).Run(false);
    return;
  }
  auto text = question.Text();
  auto& waiting = questions_[text];
  waiting.push_back(std::move(answer));
  if (waiting.size() > 1) {
    return;  // The same question is on screen.
  }
  options_->review.Run(question.ToValue(),
                       base::BindPostTaskToCurrentDefault(base::BindOnce(
                           &AgentSession::OnAnswer, weak_factory_.GetWeakPtr(),
                           std::move(text))));
}

void AgentSession::OnAnswer(std::string text, bool approved) {
  auto waiting = questions_.extract(text);
  if (waiting.empty()) {
    return;
  }
  const auto self = weak_factory_.GetWeakPtr();
  for (auto& answer : waiting.mapped()) {
    if (self) {
      std::move(answer).Run(approved);
    }
  }
}

void AgentSession::OnCallAnswered(PendingCall call,
                                  Question question,
                                  Next next,
                                  bool approved) {
  if (!HasCall(call.call_id)) {
    return;
  }
  if (question.step == Step::kSeeTabs) {
    tab_list_consent_ = approved;
  } else if (question.step == Step::kPrivateHistory) {
    history_consent_ = approved;
  }
  if (!approved) {
    Deny(call);
    return;
  }
  if (Check(question.step) == Permission::kRefuse) {
    // The level changed in the meantime.
    Finish(call.call_id, RefusalFor(question.step), true);
    return;
  }
  Grant(call, question);
  call.approved = question.Text();
  (this->*next)(std::move(call));
}

void AgentSession::Grant(const PendingCall& call, const Question& question) {
  if (!question.site.empty()) {
    approved_sites_.insert(question.site);
  }
  auto* tab = FindTab(call.tab);
  if (!tab || question.target != tab->Site()) {
    return;  // The tab went to another site while the question was open.
  }
  if (question.step == Step::kActOnPage) {
    tab->AllowReading(tab->Site());
    tab->AllowUse(tab->Site());
  } else if (question.step == Step::kReadTab) {
    tab->AllowReading(tab->Site());
  }
}

std::string AgentSession::RefusalFor(Step step) const {
  const bool can_ask = options_ && options_->review;
  const bool refused =
      profile_ && CheckStep(Level(), step, careful()) == Permission::kRefuse;
  return std::string(refused || can_ask ? kReadOnly : kCantAsk);
}

void AgentSession::Deny(const PendingCall& call) {
  if (const auto running = running_.find(call.call_id);
      running != running_.end()) {
    running->second.denied = true;
  }
  ConfirmationGate::LogDenial(call.name);
  Finish(call.call_id, std::string(kDenied), true);
}

}  // namespace krypton_agent
