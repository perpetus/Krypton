#include <algorithm>
#include <utility>

#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/bind_post_task.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/krypton_agent/agent_session_internal.h"
#include "content/public/browser/web_contents.h"

namespace krypton_agent {

void AgentSession::ReadResearchPdf(std::string call_id,
                                   size_t index,
                                   content::WebContents& contents) {
  auto& item = research_batch_->items[index];
  if (research_batch_->search) {
    ResearchFailure(item, "The search engine returned a PDF.");
    FinishResearchItem(index);
    return;
  }
#if BUILDFLAG(ENABLE_PDF)
  auto* helper = pdf::PDFDocumentHelper::MaybeGetForFullPagePdf(contents);
  if (helper) {
    item.reading_pdf = true;
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(&AgentSession::OnResearchPdfTimeout,
                       weak_factory_.GetWeakPtr(), call_id, index),
        base::Seconds(30));
    helper->RegisterForDocumentLoadComplete(base::BindPostTaskToCurrentDefault(
        base::BindOnce(&AgentSession::OnResearchPdfReady,
                       weak_factory_.GetWeakPtr(), std::move(call_id), index)));
    return;
  }
#endif
  ResearchFailure(item,
                  "This PDF can't be read in the background. Use open_url to "
                  "show it to the user.");
  FinishResearchItem(index);
}

#if BUILDFLAG(ENABLE_PDF)
ResearchItem* AgentSession::FindResearchPdf(std::string_view call_id,
                                            size_t index) {
  if (!IsCurrentResearch(call_id)) {
    return nullptr;
  }
  auto& item = research_batch_->items[index];
  return item.reading_pdf ? &item : nullptr;
}

void AgentSession::OnResearchPdfTimeout(std::string call_id, size_t index) {
  if (auto* item = FindResearchPdf(call_id, index)) {
    item->reading_pdf = false;
    ResearchFailure(*item, "The PDF took too long to read.");
    FinishResearchItem(index);
  }
}

pdf::PDFDocumentHelper* AgentSession::ResearchPdfHelper(ResearchItem& item) {
  auto* contents = item.load->web_contents();
  return contents ? pdf::PDFDocumentHelper::MaybeGetForFullPagePdf(*contents)
                  : nullptr;
}

void AgentSession::OnResearchPdfReady(std::string call_id, size_t index) {
  if (auto* item = FindResearchPdf(call_id, index)) {
    if (auto* helper = ResearchPdfHelper(*item)) {
      helper->HasMeaningfulText(
          base::BindPostTaskToCurrentDefault(base::BindOnce(
              &AgentSession::OnResearchPdfHasText, weak_factory_.GetWeakPtr(),
              std::move(call_id), index)));
    }
  }
}

void AgentSession::OnResearchPdfHasText(std::string call_id,
                                        size_t index,
                                        bool has_text) {
  auto* item = FindResearchPdf(call_id, index);
  if (!item) {
    return;
  }
  if (!has_text) {
    item->reading_pdf = false;
    ResearchFailure(*item, "This PDF only has pictures of its pages, no text.");
    FinishResearchItem(index);
    return;
  }
  if (auto* helper = ResearchPdfHelper(*item)) {
    helper->GetPdfBytes(
        /*size_limit=*/0,
        base::BindPostTaskToCurrentDefault(base::BindOnce(
            &AgentSession::OnResearchPdfPageCount, weak_factory_.GetWeakPtr(),
            std::move(call_id), index)));
  }
}

void AgentSession::OnResearchPdfPageCount(
    std::string call_id,
    size_t index,
    pdf::mojom::PdfListener::GetPdfBytesStatus status,
    const std::vector<uint8_t>& /*bytes*/,
    uint32_t count) {
  auto* item = FindResearchPdf(call_id, index);
  if (!item) {
    return;
  }
  auto* contents = item->load->web_contents();
  if (!contents || !count || count > INT32_MAX ||
      status == pdf::mojom::PdfListener::GetPdfBytesStatus::kFailed) {
    item->reading_pdf = false;
    ResearchFailure(*item, "This PDF can't be read.");
    FinishResearchItem(index);
    return;
  }
  ResearchResult output;
  output.origin = url::Origin::Create(contents->GetLastCommittedURL());
  output.source = sources_.Record(*contents, item->load->favicon());
  ReadNextResearchPdfPage(std::move(call_id), index, 0,
                          static_cast<int32_t>(count), std::move(output));
}

void AgentSession::ReadNextResearchPdfPage(std::string call_id,
                                           size_t index,
                                           int32_t page,
                                           int32_t count,
                                           ResearchResult output) {
  auto* item = FindResearchPdf(call_id, index);
  if (!item) {
    return;
  }
  if (page == count && item->load->web_contents()) {
    item->reading_pdf = false;
    SaveResearchResult(index, item->load->web_contents()->GetLastCommittedURL(),
                       std::move(output));
    FinishResearchItem(index);
    return;
  }
  if (auto* helper = ResearchPdfHelper(*item)) {
    helper->GetPageText(
        page, base::BindPostTaskToCurrentDefault(base::BindOnce(
                  &AgentSession::OnResearchPdfText, weak_factory_.GetWeakPtr(),
                  std::move(call_id), index, page, count, std::move(output))));
  }
}

void AgentSession::OnResearchPdfText(std::string call_id,
                                     size_t index,
                                     int32_t page,
                                     int32_t count,
                                     ResearchResult output,
                                     const std::u16string& content) {
  if (!FindResearchPdf(call_id, index)) {
    return;
  }
  output.rows.push_back(
      base::StrCat({"## Page ", base::NumberToString(page + 1)}));
  std::u16string_view remaining(content);
  constexpr size_t kTextChunk = 2048;
  while (!remaining.empty()) {
    size_t length = std::min(remaining.size(), kTextChunk);
    if (length < remaining.size()) {
      const size_t newline = remaining.rfind(u'\n', length);
      if (newline != std::u16string_view::npos && newline >= length / 2) {
        length = newline + 1;
      } else if (remaining[length] >= 0xDC00 && remaining[length] <= 0xDFFF) {
        --length;
      }
    }
    const auto text = base::UTF16ToUTF8(remaining.substr(0, length));
    remaining.remove_prefix(length);
    if (PrivacyFilter::LooksLikeInstruction(text)) {
      gate_.FlagPageInstructions();
    }
    output.rows.push_back(filter_.Text(text, output.origin));
  }
  ReadNextResearchPdfPage(std::move(call_id), index, page + 1, count,
                          std::move(output));
}

#endif

}  // namespace krypton_agent
