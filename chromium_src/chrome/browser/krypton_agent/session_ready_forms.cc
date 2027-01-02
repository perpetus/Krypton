#include <algorithm>
#include <utility>

#include "base/functional/function_ref.h"
#include "base/strings/strcat.h"
#include "chrome/browser/krypton_agent/agent_session_internal.h"

namespace krypton_agent {
namespace {

using RecordVisitor =
    base::FunctionRef<bool(std::string_view place, base::DictValue& record)>;

// The form itself and the objects in its lists can name a source and a
// picture. Returns false as soon as `visit` does.
bool VisitRecords(base::DictValue& data, RecordVisitor visit) {
  if (!visit("data", data)) {
    return false;
  }
  for (auto [key, field] : data) {
    auto* list = field.GetIfList();
    if (!list) {
      continue;
    }
    for (auto& item : *list) {
      auto* record = item.GetIfDict();
      if (record && !visit(key, *record)) {
        return false;
      }
    }
  }
  return true;
}

}  // namespace

void AgentSession::ShowReadyForm(PendingCall call) {
  const auto replaces = call.arguments.Extract("replaces");
  auto form = ValidateReadyForm(call.arguments);
  if (!form.has_value()) {
    Finish(call.call_id, std::move(form.error()), true);
    return;
  }
  std::vector<SourceCitation> links;
  std::vector<int> numbers;
  std::string problem;
  const bool previews = form->kind == "page_previews";
  const auto site_of = [this](const SourceCitation& source) {
    return filter_.Text(source.site, url::Origin::Create(source.destination));
  };
  const auto add_source = [&links](const SourceCitation& source) {
    if (!std::ranges::contains(links, source.id, &SourceCitation::id)) {
      links.push_back(source);
    }
  };
  VisitRecords(form->data, [&](std::string_view place,
                               base::DictValue& record) {
    if (const auto* id = record.FindString("source")) {
      const auto* source = sources_.Find(*id);
      if (!source) {
        problem = base::StrCat(
            {"The source ", *id, " in ", place,
             " isn't from this chat. Leave it out or use an ID from a "
             "reading, such as S3."});
        return false;
      }
      record.Set("sourceLabel", site_of(*source));
      if (previews) {
        record.Set("title",
                   filter_.Text(source->title,
                                url::Origin::Create(source->destination)));
        record.Set("site", site_of(*source));
      }
      add_source(*source);
    }
    if (const auto number = record.FindInt("picture")) {
      const auto* picture = pictures_.Find(*number);
      const auto* source = picture ? sources_.Find(picture->source) : nullptr;
      const auto* page = record.FindString("source");
      if (!source || (previews && (!page || *page != source->id))) {
        problem = base::StrCat(
            {"The picture number in ", place,
             previews ? " has to be from the same page as its source."
                      : " isn't from a reading in this chat. Leave it out or "
                        "use a number that a reading gave."});
        return false;
      }
      numbers.push_back(*number);
      record.Set("imageSource", source->id);
      record.Set("imageSite", site_of(*source));
      add_source(*source);
    }
    return true;
  });
  if (!problem.empty()) {
    Finish(call.call_id, std::move(problem), true);
    return;
  }
  ResolvePictures(
      call.call_id, std::move(numbers),
      base::BindOnce(&AgentSession::PublishReadyForm,
                     weak_factory_.GetWeakPtr(), call.call_id, std::move(*form),
                     replaces && replaces->is_string() ? replaces->GetString()
                                                       : std::string(),
                     std::move(links)));
}

void AgentSession::PublishReadyForm(std::string call_id,
                                    ReadyForm form,
                                    std::string replaces,
                                    std::vector<SourceCitation> links,
                                    PictureData images) {
  if (!HasCall(call_id) || !chat_card_) {
    return;
  }
  VisitRecords(form.data, [&](std::string_view, base::DictValue& record) {
    const auto number = record.FindInt("picture");
    const auto image = number ? images.find(*number) : images.end();
    if (image != images.end()) {
      record.Set("image", image->second);
    }
    return true;
  });
  auto html = ReadyFormDocument(form);
  if (html.empty()) {
    Finish(call_id, "The chat couldn't show it. Answer in text.", true);
    return;
  }
  ShowDrawing(call_id, std::move(html), form.title(), /*height=*/480,
              std::move(links), replaces);
}

}  // namespace krypton_agent
