#include <algorithm>
#include <utility>

#include "base/base64url.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/bind_post_task.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/krypton_agent/agent_session_internal.h"
#include "chrome/browser/krypton_agent/site_allowlist.h"
#include "content/public/browser/web_contents.h"
#include "net/base/url_util.h"

namespace krypton_agent {
namespace {

// The results of an engine can come from a script, soon after its page.
constexpr int kSearchReads = 10;
constexpr base::TimeDelta kSearchReadDelay = base::Milliseconds(400);
constexpr size_t kMaxResults = 10;
constexpr int kLinesPerResult = 3;
// A page that asks to sign in, or checks for a person, says little else.
constexpr size_t kWallBytes = 1500;

GURL SearchResultDestination(const GURL& engine, const GURL& link) {
  if (link.DomainIs("googleadservices.com") ||
      link.DomainIs("doubleclick.net") || link.path() == "/aclk") {
    return GURL();
  }
  std::string destination;
  if (engine.DomainIs("duckduckgo.com") && link.DomainIs("duckduckgo.com") &&
      link.path() == "/l/" &&
      net::GetValueForKeyInQuery(link, "uddg", &destination)) {
    return GURL(destination);
  }
  if (engine.DomainIs("bing.com") && link.DomainIs("bing.com") &&
      link.path() == "/ck/a") {
    std::string encoded;
    if (net::GetValueForKeyInQuery(link, "u", &encoded) &&
        encoded.starts_with("a1") &&
        base::Base64UrlDecode(std::string_view(encoded).substr(2),
                              base::Base64UrlDecodePolicy::IGNORE_PADDING,
                              &destination)) {
      return GURL(destination);
    }
    return GURL();
  }
  if (url::Origin::Create(engine) != url::Origin::Create(link)) {
    return link;
  }
  if (link.path() == "/url" &&
      (net::GetValueForKeyInQuery(link, "q", &destination) ||
       net::GetValueForKeyInQuery(link, "url", &destination))) {
    return GURL(destination);
  }
  return GURL();
}

// Text of a page can't write the tags or the table lines of a result.
std::string PlainLine(std::string_view text) {
  std::string line;
  line.reserve(text.size());
  for (const char character : text) {
    if (character == '\r' || character == '\n') {
      line.push_back(' ');
      continue;
    }
    if (character == '<' || character == '|') {
      line.push_back('\\');
    }
    line.push_back(character);
  }
  return line;
}

size_t TextBytes(const PageOutline& page) {
  size_t bytes = 0;
  for (const auto& row : page.rows) {
    bytes += row.text.size();
  }
  return bytes;
}

std::string FirstText(const PageOutline& page) {
  std::string text;
  for (const auto& row : page.rows) {
    if (!row.text.empty() && text.size() < 300) {
      base::StrAppend(&text, {text.empty() ? "" : " / ", PlainLine(row.text)});
    }
  }
  return std::string(base::TruncateUTF8ToByteSize(text, 400));
}

// Collects the cells of a table into lines with a rule below the first one.
class TableLines {
 public:
  explicit TableLines(std::vector<std::string>& rows) : rows_(rows) {}

  void Start() {
    FinishRow();
    open_ = true;
    has_rule_ = false;
  }
  void End() {
    FinishRow();
    open_ = false;
  }
  void AddCell() { cells_.emplace_back(); }
  // Returns false outside of a cell.
  bool AddText(std::string_view text) {
    if (!open_ || cells_.empty()) {
      return false;
    }
    base::StrAppend(&cells_.back(), {cells_.back().empty() ? "" : " ", text});
    return true;
  }
  void FinishRow() {
    if (cells_.empty()) {
      return;
    }
    rows_->push_back(
        base::StrCat({"| ", base::JoinString(cells_, " | "), " |"}));
    if (!std::exchange(has_rule_, true)) {
      std::string rule = "|";
      for (size_t column = 0; column < cells_.size(); ++column) {
        rule += "---|";
      }
      rows_->push_back(std::move(rule));
    }
    cells_.clear();
  }
  bool open() const { return open_; }

 private:
  const raw_ref<std::vector<std::string>> rows_;
  std::vector<std::string> cells_;
  bool open_ = false;
  bool has_rule_ = false;
};

}  // namespace

void AgentSession::OnResearchLoaded(std::string call_id,
                                    size_t index,
                                    ResearchLoad::Result result) {
  if (!IsCurrentResearch(call_id)) {
    return;
  }
  auto& item = research_batch_->items[index];
  auto* contents = item.load->web_contents();
  using Result = ResearchLoad::Result;
  const bool has_page = contents && ConfirmationGate::IsWebNavigation(
                                        contents->GetLastCommittedURL());
  // A page that keeps loading shows its text long before it's through.
  if (has_page && (result == Result::kLoaded || result == Result::kTimeout)) {
    if (contents->GetContentsMimeType() == "application/pdf") {
      ReadResearchPdf(std::move(call_id), index, *contents);
    } else {
      ReadResearchPage(std::move(call_id), index);
    }
    return;
  }
  // The engine can want the cookies of a browser that it knows.
  const bool refused = result == Result::kSignIn || result == Result::kBlocked;
  if (research_batch_->search && refused && RetrySearch(index)) {
    return;
  }
  switch (result) {
    case Result::kSignIn:
      research_sign_in_walls_.insert(item.url);
      ResearchFailure(item,
                      "The site asks to sign in. If the user wants this page, "
                      "call read_url again with use_sign_in.");
      break;
    case Result::kBlocked:
      ResearchFailure(item,
                      "The site sent the page somewhere that the chat may not "
                      "follow. Use open_url to show it to the user.");
      break;
    case Result::kTimeout:
      ResearchFailure(item, "The page didn't load within 30 seconds.");
      break;
    case Result::kLoaded:
    case Result::kFailed:
      ResearchFailure(item,
                      research_batch_->search
                          ? "The search engine's page didn't load. Use read_url "
                            "or open_url with the address of a site that has "
                            "the answer."
                          : "The page didn't load here. Try open_url once if "
                            "it has to be this page, or use another site.");
      break;
  }
  FinishResearchItem(index);
}

void AgentSession::ReadResearchPage(std::string call_id, size_t index) {
  if (!IsCurrentResearch(call_id)) {
    return;
  }
  const auto& item = research_batch_->items[index];
  auto* contents = item.load ? item.load->web_contents() : nullptr;
  if (contents) {
    ReadPage(*contents, base::BindOnce(&AgentSession::OnResearchPageRead,
                                       weak_factory_.GetWeakPtr(),
                                       std::move(call_id), index));
  } else {
    OnResearchPageRead(std::move(call_id), index,
                       base::unexpected(optimization_guide::AIPageContentError{
                           optimization_guide::AIPageContentExtractionStatus::
                               kMainFrameNotLive,
                           "The page is gone."}));
  }
}

void AgentSession::OnResearchPageRead(std::string call_id,
                                      size_t index,
                                      PageContent result) {
  if (!IsCurrentResearch(call_id)) {
    return;
  }
  auto& batch = *research_batch_;
  auto& item = batch.items[index];
  auto* contents = item.load ? item.load->web_contents() : nullptr;
  if (!result.has_value() || !contents) {
    if (!batch.search || !RetrySearch(index)) {
      ResearchFailure(item, "The page has no readable text.");
      FinishResearchItem(index);
    }
    return;
  }
  const auto address = contents->GetLastCommittedURL();
  const auto origin = url::Origin::Create(address);
  const auto page =
      ExtractOutline(result->proto, filter_, origin,
                     SiteHasUserContent(address), PageReadMode::kResearch);
  NoticeOutline(page, address);
  ResearchResult output;
  output.origin = origin;
  if (batch.search) {
    FormatResearchPage(/*search=*/true, address, page, output);
    if (output.rows.empty()) {
      if (RetrySearch(index)) {
        return;
      }
      output.rows = {
          base::StrCat({"The search engine showed no results. Use read_url or "
                        "open_url with the address of a site that has the "
                        "answer. The engine's page says: ",
                        PlainLine(filter_.Text(
                            base::UTF16ToUTF8(contents->GetTitle()), origin)),
                        " / ", FirstText(page)})};
      item.result = std::move(output);
    } else {
      SaveResearchResult(index, address, std::move(output));
    }
    FinishResearchItem(index);
    return;
  }
  const bool wall = TextBytes(page) < kWallBytes;
  if (wall && page.handoff == HandoffReason::kSignIn && !item.signed_in) {
    research_sign_in_walls_.insert(item.url);
    ResearchFailure(item,
                    "The site asks to sign in. If the user wants this page, "
                    "call read_url again with use_sign_in.");
  } else if (wall && page.handoff == HandoffReason::kVerify) {
    ResearchFailure(item,
                    "The site checks for a person. Use another source, or "
                    "open_url and request_handoff if it has to be this one.");
  } else {
    output.source = sources_.Record(*contents, item.load->favicon());
    output.rows = pictures_.Record(output.source, page.pictures);
    FormatResearchPage(/*search=*/false, address, page, output);
    SaveResearchResult(index, address, std::move(output));
  }
  FinishResearchItem(index);
}

// An engine can first run a script that loads the page again, or need the
// cookies of a browser that it knows.
bool AgentSession::RetrySearch(size_t index) {
  auto& batch = *research_batch_;
  auto& item = batch.items[index];
  auto* contents = item.load ? item.load->web_contents() : nullptr;
  if (contents &&
      ConfirmationGate::IsWebNavigation(contents->GetLastCommittedURL()) &&
      ++item.reads < kSearchReads) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(&AgentSession::ReadResearchPage,
                       weak_factory_.GetWeakPtr(), batch.call_id, index),
        kSearchReadDelay);
    return true;
  }
  const auto site = AgentSite(item.url);
  if (item.signed_in || !item.url.SchemeIs("https") ||
      research_sign_in_denials_.contains(site) || !options_ ||
      !options_->review_sign_in) {
    return false;
  }
  item.load.reset();
  --batch.active;
  AskForSignIn(index);
  return true;
}

void AgentSession::FormatResearchPage(bool search,
                                      const GURL& address,
                                      const PageOutline& page,
                                      ResearchResult& output) {
  // Most engines mark up their results as headings. Where none does, every
  // link to another site with a real title counts.
  const bool has_headings =
      std::ranges::any_of(page.links, [&address](const ResearchLink& link) {
        return link.heading && ConfirmationGate::IsWebNavigation(
                                   SearchResultDestination(address, link.url));
      });
  std::set<GURL> seen;
  int lines_left = 0;  // Of the text below a result.
  TableLines table(output.rows);
  for (const auto& row : page.rows) {
    if (!search && row.role == "table") {
      table.Start();
      continue;
    }
    if (!search && row.role == "table_end") {
      table.End();
      continue;
    }
    if (table.open() && row.role == "table_row") {
      table.FinishRow();
      continue;
    }
    if (table.open() && row.role == "table_cell") {
      table.AddCell();
    }
    std::string line;
    if (row.link >= 0) {
      const auto& link = page.links.at(row.link);
      if (search) {
        lines_left = 0;
        const auto destination = SearchResultDestination(address, link.url);
        if (seen.size() == kMaxResults ||
            !ConfirmationGate::IsWebNavigation(destination) ||
            (has_headings ? !link.heading : link.title.size() < 12) ||
            !seen.insert(destination).second) {
          continue;
        }
        line =
            base::StrCat({"[", LinkId(destination), "] ", PlainLine(link.title),
                          " — ", filter_.Url(destination, output.origin)});
        lines_left = kLinesPerResult;
        output.found.push_back(
            {.id = LinkId(destination),
             .destination = destination,
             .title = PlainLine(base::TruncateUTF8ToByteSize(link.title, 256)),
             .site = SourceSite(destination),
             .display_url = SourceDisplayUrl(destination)});
      } else if (!link.title.empty()) {
        line = ConfirmationGate::IsWebNavigation(link.url)
                   ? base::StrCat(
                         {"[", LinkId(link.url), "] ", PlainLine(link.title)})
                   : PlainLine(link.title);
        if (link.heading) {
          line.insert(0, "## ");
        }
      }
    } else {
      const auto& text = row.text.empty() ? row.label : row.text;
      if (text.empty() || (search && (lines_left-- <= 0))) {
        continue;
      }
      if (row.role == "heading") {
        if (search) {
          lines_left = 0;
          continue;
        }
        line = "## ";
      } else if (row.role == "list_item") {
        line = "- ";
      } else if (!search && row.code) {
        line = "    ";
      }
      line += search ? PlainLine(base::TruncateUTF8ToByteSize(text, 400))
                     : PlainLine(text);
    }
    if (line.empty()) {
      continue;
    }
    if (row.user_content) {
      line = base::StrCat({"<user_content>", line, "</user_content>"});
    }
    if (!table.AddText(line)) {
      output.rows.push_back(std::move(line));
    }
  }
  table.End();
  if (search) {
    return;
  }
  if (output.rows.empty()) {
    output.rows.emplace_back("The page has no readable text.");
  }
  if (page.truncated) {
    output.rows.emplace_back("(The page is longer than the browser can read.)");
  }
}

void AgentSession::SaveResearchResult(size_t index,
                                      const GURL& address,
                                      ResearchResult output) {
  auto& batch = *research_batch_;
  auto& item = batch.items[index];
  if (!item.signed_in) {
    research_cache_aliases_.insert_or_assign({batch.search, item.url}, address);
    research_cache_.insert_or_assign({batch.search, address}, output);
  }
  item.result = std::move(output);
}

void AgentSession::CompleteResearch() {
  const auto batch = std::move(research_batch_);
  constexpr size_t kPartBytes = session::kResponseBytes / 2;
  const auto call = running_.find(batch->call_id);
  if (call == running_.end()) {
    return;
  }
  auto& shown = call->second.pages;
  for (size_t index = 0; index < batch->items.size(); ++index) {
    const auto& item = batch->items[index];
    const auto& result = *item.result;
    shown.insert(shown.end(), result.found.begin(), result.found.end());
    if (const auto* source = sources_.Find(result.source)) {
      shown.push_back(*source);
    }
    if (batch->items.size() > 1) {
      research_output_.push_back(
          base::StrCat({"Result ", base::NumberToString(index + 1), " of ",
                        base::NumberToString(batch->items.size())}));
    }
    std::string part;
    const auto flush = [&] {
      if (!part.empty()) {
        research_output_.push_back(WrapContent(
            std::exchange(part, {}), result.origin, {}, result.source));
      }
    };
    for (std::string_view row : result.rows) {
      if (part.size() + row.size() >= kPartBytes) {
        flush();
      }
      while (row.size() >= kPartBytes) {
        part = std::string(base::TruncateUTF8ToByteSize(row, kPartBytes - 1));
        row.remove_prefix(part.size());
        flush();
      }
      base::StrAppend(&part, {row, "\n"});
    }
    flush();
  }
  SendResearchRows(batch->call_id);
}

void AgentSession::SendResearchRows(const std::string& call_id) {
  std::string output;
  while (research_offset_ < research_output_.size()) {
    const auto& part = research_output_[research_offset_];
    if (!output.empty() &&
        output.size() + part.size() > session::kResponseBytes) {
      break;
    }
    base::StrAppend(&output, {part, "\n"});
    ++research_offset_;
  }
  if (research_offset_ < research_output_.size()) {
    base::StrAppend(&output, {"There is more: ", research_continuation_,
                              " with only continuation ",
                              base::NumberToString(research_offset_), "."});
  } else {
    research_output_.clear();
    research_offset_ = 0;
  }
  Finish(call_id, std::move(output));
}

}  // namespace krypton_agent
