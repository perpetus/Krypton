#include <algorithm>
#include <utility>

#include "base/strings/escape.h"
#include "base/strings/strcat.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/bind_post_task.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "base/unguessable_token.h"
#include "chrome/browser/krypton_agent/agent_session_internal.h"
#include "chrome/browser/krypton_agent/site_allowlist.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/search_engines/template_url_service_factory.h"
#include "components/search_engines/template_url.h"
#include "components/search_engines/template_url_service.h"
#include "content/public/browser/web_contents.h"

namespace krypton_agent {
namespace {

// Each one is a renderer in the background.
constexpr size_t kParallelLoads = 3;
// Text is there with the document, or soon after it from scripts. Pictures,
// maps and advertisements can take much longer. Results are asked for again
// until they're there.
constexpr base::TimeDelta kSearchPatience = base::Milliseconds(500);
constexpr base::TimeDelta kPagePatience = base::Milliseconds(2500);

}  // namespace

void AgentSession::RunResearch(PendingCall call) {
  if (const auto cursor = call.arguments.FindInt("continuation")) {
    if (research_continuation_ == call.name &&
        static_cast<size_t>(*cursor) == research_offset_ &&
        research_offset_ < research_output_.size()) {
      SendResearchRows(call.call_id);
    } else {
      Finish(call.call_id, "This continuation is gone. Ask again in full.",
             true);
    }
    return;
  }
  research_output_.clear();
  research_offset_ = 0;
  research_continuation_ = call.name;
  auto batch = std::make_unique<ResearchBatch>();
  batch->call_id = call.call_id;
  batch->search = call.name == "web_search";
  batch->use_sign_in = call.arguments.FindBool("use_sign_in").value_or(false);
  auto* engine = batch->search
                     ? TemplateURLServiceFactory::GetForProfile(&profile())
                     : nullptr;
  const auto* provider = engine ? engine->GetDefaultSearchProvider() : nullptr;
  for (const auto& input :
       *call.arguments.FindList(batch->search ? "queries" : "targets")) {
    ResearchItem item;
    const auto& text = input.GetString();
    if (!batch->search) {
      if (auto address = ResolveAddress(text, FindTab(current_tab_))) {
        item.url = std::move(address->url);
        item.from_link = address->from_link;
      }
    } else if (provider && provider->url_ref().SupportsReplacement(
                               engine->search_terms_data())) {
      item.query = text;
      item.url = provider->GenerateSearchURL(engine->search_terms_data(),
                                             base::UTF8ToUTF16(text));
    }
    batch->items.push_back(std::move(item));
  }
  if (research_partition_.empty()) {
    research_partition_ =
        base::StrCat({"krypton-agent-research-",
                      base::UnguessableToken::Create().ToString()});
  }
  research_batch_ = std::move(batch);
  DispatchResearch();
}

bool AgentSession::IsCurrentResearch(std::string_view call_id) const {
  return research_batch_ && research_batch_->call_id == call_id &&
         HasCall(call_id) && IsRunning();
}

void AgentSession::ResearchFailure(ResearchItem& item,
                                   std::string_view reason) {
  item.result.emplace();
  item.result->rows.emplace_back(reason);
}

Verdict AgentSession::JudgeResearch(const ResearchItem& item) const {
  const bool search = !item.query.empty();
  const Step step =
      search || item.from_link ? Step::kReadLinked : Step::kReadAddress;
  const auto site = AgentSite(item.url);
  Verdict verdict{
      .permission = search ? Check(step) : CheckAddress(step, item.url),
      .question = {
          .step = step,
          .title = search
                       ? std::string("Search the web for this?")
                       : base::StrCat({"Read ", site, " in the background?"}),
          .detail = search ? base::StrCat({"Search: “", item.query, "”"})
                           : base::StrCat({"The page loads without your "
                                           "sign-in. ",
                                           Reader(), " gets its text."}),
          .address = item.url,
          .can_always_allow = !search,
          .site = search ? std::string() : site}};
  if (search && verdict.permission == Permission::kAsk && !careful() &&
      SiteApproved(item.url)) {
    verdict.permission = Permission::kAllow;
  }
  if (search) {
    // The engine's own part of the address is the user's choice.
    JudgeText(item.query, url::Origin::Create(item.url), verdict);
  } else {
    JudgeAddress(item.url, item.from_link, verdict);
  }
  return verdict;
}

void AgentSession::DispatchResearch() {
  auto& batch = *research_batch_;
  while (!batch.awaiting_review && batch.active < kParallelLoads &&
         batch.next < batch.items.size()) {
    const size_t index = batch.next++;
    auto& item = batch.items[index];
    if (!ConfirmationGate::IsWebNavigation(item.url)) {
      ResearchFailure(
          item, batch.search
                    ? "The user's search engine can't be used here."
                    : "This isn't an address. Use one that starts with http or "
                      "https, or a link ID from this chat such as L17.");
      continue;
    }
    auto verdict = JudgeResearch(item);
    if (verdict.permission == Permission::kRefuse) {
      ResearchFailure(item, RefusalFor(verdict.question.step));
      continue;
    }
    if (verdict.permission == Permission::kAsk) {
      batch.awaiting_review = true;
      const auto site = verdict.question.site;
      Ask(std::move(verdict.question),
          base::BindOnce(&AgentSession::OnResearchNavigationReview,
                         weak_factory_.GetWeakPtr(), batch.call_id, index,
                         site));
      return;
    }
    PrepareResearchLoad(index);
  }
  // One can still wait for the user while the others are through.
  if (!batch.active &&
      std::ranges::all_of(batch.items, [](const ResearchItem& item) {
        return item.result.has_value();
      })) {
    CompleteResearch();
  }
}

void AgentSession::OnResearchNavigationReview(std::string call_id,
                                              size_t index,
                                              std::string site,
                                              bool approved) {
  if (!IsCurrentResearch(call_id)) {
    return;
  }
  research_batch_->awaiting_review = false;
  if (approved) {
    if (!site.empty()) {
      approved_sites_.insert(std::move(site));
    }
    PrepareResearchLoad(index);
  } else {
    ResearchFailure(research_batch_->items[index],
                    "The user said no to this one. Don't try it another way.");
  }
  DispatchResearch();
}

void AgentSession::PrepareResearchLoad(size_t index) {
  auto& batch = *research_batch_;
  auto& item = batch.items[index];
  if (batch.use_sign_in) {
    if (!item.url.SchemeIs("https") ||
        !research_sign_in_walls_.contains(item.url)) {
      ResearchFailure(item,
                      "Read this address without use_sign_in first. It's only "
                      "for a page that asked to sign in.");
      return;
    }
    AskForSignIn(index);
    return;
  }
  const auto alias = research_cache_aliases_.find({batch.search, item.url});
  if (alias != research_cache_aliases_.end()) {
    if (const auto entry = research_cache_.find({batch.search, alias->second});
        entry != research_cache_.end()) {
      item.result = entry->second;
      sources_.Reuse(item.result->source);
      return;
    }
  }
  StartResearchLoad(index);
}

// Loads the page with the user's own cookies, which needs their yes once for
// each site. From Auto on a chat may read every tab, so it may read this too.
void AgentSession::AskForSignIn(size_t index) {
  auto& batch = *research_batch_;
  const auto site = AgentSite(batch.items[index].url);
  if (research_sign_in_grants_.contains(site) ||
      Check(Step::kReadTab) == Permission::kAllow) {
    batch.items[index].signed_in = true;
    StartResearchLoad(index);
    return;
  }
  if (!options_ || !options_->review_sign_in ||
      research_sign_in_denials_.contains(site)) {
    ResearchFailure(batch.items[index],
                    "The user doesn't want the chat to use their sign-in here. "
                    "Use open_url to show them the page instead.");
    return;
  }
  batch.awaiting_review = true;
  batch.sign_in.push_back(index);
  if (batch.sign_in.size() == 1) {
    options_->review_sign_in.Run(
        site, base::BindPostTaskToCurrentDefault(
                  base::BindOnce(&AgentSession::OnResearchSignInReview,
                                 weak_factory_.GetWeakPtr(), batch.call_id)));
  }
}

void AgentSession::OnResearchSignInReview(std::string call_id,
                                          SignInDecision decision) {
  if (!IsCurrentResearch(call_id)) {
    return;
  }
  auto& batch = *research_batch_;
  batch.awaiting_review = false;
  for (const size_t index : std::exchange(batch.sign_in, {})) {
    auto& item = batch.items[index];
    const auto site = AgentSite(item.url);
    if (decision == SignInDecision::kDeny) {
      research_sign_in_denials_.insert(site);
      ResearchFailure(item,
                      "The user said no to using their sign-in on this site.");
      continue;
    }
    if (decision == SignInDecision::kAllowInChat) {
      research_sign_in_grants_.insert(site);
    }
    item.signed_in = true;
    StartResearchLoad(index);
  }
  DispatchResearch();
}

// A site sends the background page to another one. It can't get more from the
// agent that way than the address that was checked already, except by passing
// on what stands in it.
bool AgentSession::CheckResearchRedirect(const GURL& destination) {
  Verdict verdict;
  if (IsRunning() && research_batch_) {
    JudgeText(
        base::UnescapeURLComponent(
            destination.spec(),
            base::UnescapeRule::SPACES | base::UnescapeRule::PATH_SEPARATORS |
                base::UnescapeRule::URL_SPECIAL_CHARS_EXCEPT_PATH_SEPARATORS |
                base::UnescapeRule::REPLACE_PLUS_WITH_SPACE),
        url::Origin::Create(destination), verdict);
    return verdict.permission == Permission::kAllow;
  }
  return false;
}

void AgentSession::StartResearchLoad(size_t index) {
  auto& batch = *research_batch_;
  auto& item = batch.items[index];
  ++batch.active;
  item.reads = 0;
  item.load = std::make_unique<ResearchLoad>(
      profile(), *service_, item.url, research_partition_, item.signed_in,
      batch.search ? kSearchPatience : kPagePatience,
      base::BindRepeating(
          [](base::WeakPtr<AgentSession> session, const GURL& destination) {
            return session && session->CheckResearchRedirect(destination);
          },
          weak_factory_.GetWeakPtr()),
      base::BindOnce(&AgentSession::OnResearchLoaded,
                     weak_factory_.GetWeakPtr(), batch.call_id, index));
  item.load->Start();
}

void AgentSession::FinishResearchItem(size_t index) {
  auto& batch = *research_batch_;
  batch.items[index].load.reset();
  --batch.active;
  DispatchResearch();
}

}  // namespace krypton_agent
