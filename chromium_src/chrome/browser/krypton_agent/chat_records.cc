#include "chrome/browser/krypton_agent/chat_records.h"

#include <algorithm>
#include <utility>

#include "base/base64.h"
#include "base/json/values_util.h"
#include "chrome/browser/krypton_agent/chat/chat_card.h"
#include "chrome/browser/krypton_agent/confirmation_gate.h"

namespace krypton_agent {
namespace {

std::string Text(const base::DictValue& data, std::string_view key) {
  const auto* text = data.FindString(key);
  return text ? *text : std::string();
}

base::ListValue SourceList(base::span<const SourceCitation> sources) {
  base::ListValue list;
  for (const auto& source : sources) {
    auto record = base::DictValue()
                      .Set("id", source.id)
                      .Set("url", source.destination.spec())
                      .Set("title", source.title)
                      .Set("site", source.site)
                      .Set("display_url", source.display_url)
                      .Set("cited", source.cited);
    if (!source.favicon_png.empty()) {
      record.Set("favicon_png", base::Base64Encode(source.favicon_png));
    }
    list.Append(std::move(record));
  }
  return list;
}

}  // namespace

base::DictValue SaveText(std::string_view text) {
  return base::DictValue().Set("text", text);
}

base::DictValue SaveEntry(const TranscriptEntry& entry) {
  return base::DictValue()
      .Set("item_id", entry.id)
      .Set("kind", entry.kind)
      .Set("status", entry.status)
      .Set("title", entry.title)
      .Set("detail", entry.detail)
      .Set("text", entry.text)
      .Set("output", entry.output)
      .Set("offset", static_cast<int>(entry.offset))
      .Set("started", base::TimeToValue(entry.started))
      .Set("ended", base::TimeToValue(entry.ended))
      .Set("tool", entry.tool)
      .Set("sources", SourceList(entry.pages));
}

TranscriptEntry LoadEntry(const base::DictValue& data) {
  return {.id = Text(data, "item_id"),
          .kind = Text(data, "kind"),
          .status = Text(data, "status"),
          .title = Text(data, "title"),
          .detail = Text(data, "detail"),
          .text = Text(data, "text"),
          .output = Text(data, "output"),
          .offset = static_cast<uint32_t>(
              std::max(0, data.FindInt("offset").value_or(0))),
          .started = base::ValueToTime(data.Find("started")).value_or({}),
          .ended = base::ValueToTime(data.Find("ended")).value_or({}),
          .tool = Text(data, "tool"),
          .pages = LoadSources(data)};
}

base::DictValue SaveDrawing(std::string html,
                            std::string title,
                            int height,
                            uint32_t offset,
                            std::string_view name,
                            bool replaces,
                            base::span<const SourceCitation> sources) {
  return base::DictValue()
      .Set("html", std::move(html))
      .Set("title", std::move(title))
      .Set("height", height)
      .Set("offset", static_cast<int>(offset))
      .Set("name", name)
      .Set("replaces", replaces)
      .Set("sources", SourceList(sources));
}

base::DictValue SaveSources(base::span<const SourceCitation> sources) {
  return base::DictValue().Set("sources", SourceList(sources));
}

std::vector<SourceCitation> LoadSources(const base::DictValue& data) {
  std::vector<SourceCitation> sources;
  const auto* list = data.FindList("sources");
  if (!list) {
    return sources;
  }
  for (const auto& value : *list) {
    const auto* record = value.GetIfDict();
    const GURL url(record ? Text(*record, "url") : std::string());
    if (!ConfirmationGate::IsWebNavigation(url)) {
      continue;
    }
    sources.push_back(
        {.id = Text(*record, "id"),
         .destination = url,
         .title = Text(*record, "title"),
         .site = Text(*record, "site"),
         .display_url = Text(*record, "display_url"),
         .favicon_png = base::Base64Decode(Text(*record, "favicon_png"))
                            .value_or(std::vector<uint8_t>()),
         .cited = record->FindBool("cited").value_or(false)});
  }
  return sources;
}

}  // namespace krypton_agent
