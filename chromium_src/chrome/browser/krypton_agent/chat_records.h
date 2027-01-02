#ifndef CHROME_BROWSER_KRYPTON_AGENT_CHAT_RECORDS_H_
#define CHROME_BROWSER_KRYPTON_AGENT_CHAT_RECORDS_H_

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "base/containers/span.h"
#include "base/values.h"
#include "chrome/browser/krypton_agent/source_records.h"

namespace krypton_agent {

struct TranscriptEntry;

// What the records of a saved chat hold. An answer is saved when it ends, with
// its drawings and entries before it and its sources after it.
inline constexpr std::string_view kUserRecord = "message.user";
inline constexpr std::string_view kAnswerRecord = "message.assistant";
inline constexpr std::string_view kEntryRecord = "turn.item";
inline constexpr std::string_view kDrawingRecord = "message.html";
inline constexpr std::string_view kSourcesRecord = "message.sources";
inline constexpr std::string_view kErrorRecord = "message.error";

base::DictValue SaveText(std::string_view text);
base::DictValue SaveEntry(const TranscriptEntry& entry);
TranscriptEntry LoadEntry(const base::DictValue& data);
// `offset` is the drawing's place in the answer, in UTF-16 code units. One that
// replaces another takes the place of the last one with its name.
base::DictValue SaveDrawing(std::string html,
                            std::string title,
                            int height,
                            uint32_t offset,
                            std::string_view name,
                            bool replaces,
                            base::span<const SourceCitation> sources);
base::DictValue SaveSources(base::span<const SourceCitation> sources);
// Also reads the sources of a drawing.
std::vector<SourceCitation> LoadSources(const base::DictValue& data);

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_CHAT_RECORDS_H_
