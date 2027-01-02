#include "chrome/browser/krypton_agent/ready_forms.h"

#include <algorithm>
#include <array>
#include <utility>

#include "base/containers/flat_set.h"
#include "base/containers/span.h"
#include "base/json/json_writer.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "chrome/browser/krypton_agent/privacy_filter.h"
#include "url/origin.h"

namespace krypton_agent {
namespace {

constexpr size_t kInputBytes = 64 * 1024;
constexpr size_t kTitle = 160;
constexpr size_t kBody = 1200;
constexpr size_t kLabel = 80;
constexpr size_t kShortText = 240;

enum class FieldKind {
  kText,
  kWord,  // One of `words`.
  kNumber,
  kIndex,  // A whole number from 0 on.
  kSource,
  kPicture,
  kTexts,    // A list of texts.
  kNumbers,  // A list of numbers.
  kRecords,  // A list of objects with `fields`.
};

struct FieldRule {
  std::string_view key;
  FieldKind kind;
  bool required = true;
  size_t max_bytes = 0;
  size_t min_count = 0;
  size_t max_count = 0;
  base::span<const FieldRule> fields;
  base::span<const std::string_view> words;
};

constexpr FieldRule Text(std::string_view key,
                         size_t max_bytes,
                         bool required = true) {
  return {key, FieldKind::kText, required, max_bytes};
}

constexpr FieldRule One(std::string_view key,
                        FieldKind kind,
                        bool required = true) {
  return {key, kind, required};
}

constexpr FieldRule Word(std::string_view key,
                         base::span<const std::string_view> words,
                         bool required = true) {
  return {.key = key,
          .kind = FieldKind::kWord,
          .required = required,
          .words = words};
}

constexpr FieldRule List(std::string_view key,
                         FieldKind kind,
                         size_t min_count,
                         size_t max_count,
                         size_t max_bytes = 0) {
  return {key, kind, true, max_bytes, min_count, max_count};
}

constexpr FieldRule Records(std::string_view key,
                            size_t min_count,
                            size_t max_count,
                            base::span<const FieldRule> fields) {
  return {key, FieldKind::kRecords, true, 0, min_count, max_count, fields};
}

constexpr bool kOptional = false;
constexpr FieldRule kTitleField = Text("title", kTitle);
constexpr FieldRule kSourceField = One("source", FieldKind::kSource, kOptional);
constexpr FieldRule kPictureField =
    One("picture", FieldKind::kPicture, kOptional);
constexpr FieldRule kNoteField = Text("note", kBody, kOptional);

constexpr auto kCard = std::to_array<FieldRule>(
    {Text("front", kBody), Text("back", kBody), kSourceField});
constexpr auto kQuestion = std::to_array<FieldRule>(
    {Text("question", kBody),
     List("options", FieldKind::kTexts, 2, 6, kShortText),
     One("answer", FieldKind::kIndex), Text("explanation", kBody, kOptional),
     kSourceField});
constexpr auto kGalleryItem = std::to_array<FieldRule>(
    {One("picture", FieldKind::kPicture), Text("alt", kShortText),
     Text("caption", kBody, kOptional)});
constexpr auto kPreview = std::to_array<FieldRule>(
    {One("source", FieldKind::kSource), Text("description", kBody, kOptional),
     kPictureField});
constexpr auto kSeries = std::to_array<FieldRule>(
    {Text("name", kLabel), List("values", FieldKind::kNumbers, 2, 60)});
constexpr auto kNode = std::to_array<FieldRule>(
    {Text("id", kLabel), Text("label", kTitle),
     Text("detail", kShortText, kOptional), Text("group", kLabel, kOptional)});
constexpr auto kEdge =
    std::to_array<FieldRule>({Text("from", kLabel), Text("to", kLabel),
                              Text("label", kLabel, kOptional)});
constexpr std::string_view kChartKinds[] = {"line", "bar", "area"};
constexpr std::string_view kDirections[] = {"down", "right"};
constexpr auto kStudyCards =
    std::to_array<FieldRule>({kTitleField, Records("cards", 1, 24, kCard)});
constexpr auto kQuiz = std::to_array<FieldRule>(
    {kTitleField, Records("questions", 1, 16, kQuestion)});
constexpr auto kGallery = std::to_array<FieldRule>(
    {kTitleField, Records("items", 1, 8, kGalleryItem)});
constexpr auto kPagePreviews =
    std::to_array<FieldRule>({kTitleField, Records("pages", 1, 8, kPreview)});
constexpr auto kChart = std::to_array<FieldRule>(
    {kTitleField, Word("kind", kChartKinds), Text("unit", kLabel, kOptional),
     List("labels", FieldKind::kTexts, 2, 60, kLabel),
     Records("series", 1, 4, kSeries), kNoteField});
constexpr auto kDiagram =
    std::to_array<FieldRule>({kTitleField, Records("nodes", 2, 24, kNode),
                              Records("edges", 0, 40, kEdge),
                              Word("direction", kDirections, kOptional)});
struct FormRule {
  std::string_view kind;
  base::span<const FieldRule> fields;
};
constexpr FormRule kFormRules[] = {
    {"chart", kChart},
    {"diagram", kDiagram},
    {"study_cards", kStudyCards},
    {"quiz", kQuiz},
    {"gallery", kGallery},
    {"page_previews", kPagePreviews},
};

std::string Number(size_t value) {
  return base::NumberToString(value);
}

// A field and its place, such as data.days[2].high, for an error.
std::string Join(std::string_view path, std::string_view key) {
  return base::StrCat({path, ".", key});
}

std::string Join(std::string_view path, size_t index) {
  return base::StrCat({path, "[", Number(index), "]"});
}

// The fields that an object takes, with a "?" after optional ones.
std::string Names(base::span<const FieldRule> fields) {
  std::vector<std::string> names;
  for (const auto& field : fields) {
    names.push_back(base::StrCat({field.key, field.required ? "" : "?"}));
  }
  return base::JoinString(names, ", ");
}

// What a field accepts, after "must be".
std::string Accepts(const FieldRule& rule) {
  const auto count = [&rule] {
    return rule.min_count == rule.max_count
               ? Number(rule.max_count)
               : base::StrCat(
                     {Number(rule.min_count), " to ", Number(rule.max_count)});
  };
  switch (rule.kind) {
    case FieldKind::kText:
      return base::StrCat({"text of 1 to ", Number(rule.max_bytes), " bytes"});
    case FieldKind::kWord:
      return base::StrCat({"one of ", base::JoinString(rule.words, ", ")});
    case FieldKind::kNumber:
      return "a number without a unit";
    case FieldKind::kIndex:
      return "the place of the right option, counted from 0";
    case FieldKind::kSource:
      return "a source ID from this chat, such as \"S3\"";
    case FieldKind::kPicture:
      return "the number of a picture from this chat";
    case FieldKind::kTexts:
      return base::StrCat({"a list of ", count(), " texts of at most ",
                           Number(rule.max_bytes), " bytes"});
    case FieldKind::kNumbers:
      return base::StrCat({"a list of ", count(), " numbers"});
    case FieldKind::kRecords:
      return base::StrCat(
          {"a list of ", count(), " objects with ", Names(rule.fields)});
  }
}

// Checks the data of one form and cleans its texts on the way.
class Checker {
 public:
  // The first error, or nothing.
  std::string Check(base::DictValue& data, base::span<const FieldRule> fields) {
    CheckRecord(data, "data", fields);
    return std::move(error_);
  }

 private:
  bool Fail(std::string_view path, std::string_view why) {
    error_ = base::StrCat({path, " ", why, "."});
    return false;
  }

  bool CheckRecord(base::DictValue& record,
                   const std::string& path,
                   base::span<const FieldRule> fields) {
    for (const auto [key, value] : record) {
      if (!std::ranges::contains(fields, key, &FieldRule::key)) {
        return Fail(
            Join(path, base::IsStringASCII(key) && key.size() <= 40
                           ? key
                           : "(field)"),
            base::StrCat({"isn't known. ", path, " takes ", Names(fields)}));
      }
    }
    for (const auto& field : fields) {
      auto* value = record.Find(field.key);
      if (value && value->is_none() && !field.required) {
        record.Remove(field.key);
        continue;
      }
      if (!value && !field.required) {
        continue;
      }
      if (!value) {
        return Fail(Join(path, field.key),
                    base::StrCat({"is missing. It must be ", Accepts(field)}));
      }
      if (!CheckValue(*value, Join(path, field.key), field)) {
        return false;
      }
    }
    return true;
  }

  bool CheckValue(base::Value& value,
                  const std::string& path,
                  const FieldRule& rule) {
    const auto fail = [&] {
      return Fail(path, base::StrCat({"must be ", Accepts(rule)}));
    };
    switch (rule.kind) {
      case FieldKind::kText:
        return CleanText(value, rule.max_bytes) || fail();
      case FieldKind::kWord:
        return (value.is_string() &&
                std::ranges::contains(rule.words, value.GetString())) ||
               fail();
      case FieldKind::kNumber:
        return ReadNumber(value) || fail();
      case FieldKind::kIndex:
        return (value.is_int() && value.GetInt() >= 0) || fail();
      case FieldKind::kSource: {
        const auto* id = value.GetIfString();
        return (id && id->size() >= 2 && id->size() <= 5 &&
                id->starts_with('S') &&
                std::ranges::all_of(std::string_view(*id).substr(1),
                                    &base::IsAsciiDigit<char>)) ||
               fail();
      }
      case FieldKind::kPicture:
        return (value.is_int() && value.GetInt() > 0) || fail();
      case FieldKind::kTexts:
      case FieldKind::kNumbers:
      case FieldKind::kRecords:
        break;
    }
    auto* items = value.GetIfList();
    if (!items || items->size() < rule.min_count ||
        items->size() > rule.max_count) {
      return fail();
    }
    for (size_t index = 0; index < items->size(); ++index) {
      auto& item = (*items)[index];
      if (rule.kind == FieldKind::kRecords) {
        if (!item.is_dict()) {
          return Fail(
              Join(path, index),
              base::StrCat({"must be an object with ", Names(rule.fields)}));
        }
        if (!CheckRecord(item.GetDict(), Join(path, index), rule.fields)) {
          return false;
        }
      } else if (rule.kind == FieldKind::kTexts
                     ? !CleanText(item, rule.max_bytes)
                     : !ReadNumber(item)) {
        return Fail(Join(path, index),
                    rule.kind == FieldKind::kTexts
                        ? base::StrCat({"must be text of 1 to ",
                                        Number(rule.max_bytes), " bytes"})
                        : "must be a number without a unit");
      }
    }
    return true;
  }

  // A plain number in place of a text is a year or a count: it becomes one.
  bool CleanText(base::Value& value, size_t max_bytes) {
    if (value.is_int()) {
      value = base::Value(base::NumberToString(value.GetInt()));
    } else if (value.is_double()) {
      value = base::Value(base::NumberToString(value.GetDouble()));
    }
    if (!value.is_string() || value.GetString().size() > max_bytes ||
        !base::IsStringUTF8(value.GetString())) {
      return false;
    }
    auto safe = filter_.Text(value.GetString(), origin_);
    if (base::TrimWhitespaceASCII(safe, base::TRIM_ALL).empty()) {
      return false;
    }
    if (safe.size() > max_bytes) {
      safe = std::string(base::TruncateUTF8ToByteSize(safe, max_bytes));
    }
    value = base::Value(std::move(safe));
    return true;
  }

  static bool ReadNumber(base::Value& value) {
    double number;
    if (value.is_string() && base::StringToDouble(value.GetString(), &number)) {
      value = base::Value(number);
    }
    return value.is_int() || value.is_double();
  }

  PrivacyFilter filter_{PrivacyFilter::PlaceholderMode::kRedact};
  const url::Origin origin_;
  std::string error_;
};

// Checks what a rule for a single field can't know.
std::string CheckQuiz(const base::DictValue& data) {
  const auto& questions = *data.FindList("questions");
  for (size_t index = 0; index < questions.size(); ++index) {
    const auto& question = questions[index].GetDict();
    const auto& options = *question.FindList("options");
    base::flat_set<std::string_view> seen;
    for (const auto& option : options) {
      if (!seen.insert(option.GetString()).second) {
        return base::StrCat({Join(Join("data.questions", index), "options"),
                             " must differ from each other."});
      }
    }
    if (static_cast<size_t>(*question.FindInt("answer")) >= options.size()) {
      return base::StrCat({Join(Join("data.questions", index), "answer"),
                           " must be the place of an option, 0 to ",
                           Number(options.size() - 1), "."});
    }
  }
  return {};
}

// Each record of `records` has as many values as there are entries in `heads`.
std::string CheckCounts(const base::DictValue& data,
                        std::string_view records,
                        std::string_view heads) {
  const size_t count = data.FindList(heads)->size();
  const auto& list = *data.FindList(records);
  for (size_t index = 0; index < list.size(); ++index) {
    const size_t values = list[index].GetDict().FindList("values")->size();
    if (values != count) {
      return base::StrCat({Join(Join(Join("data", records), index), "values"),
                           " has ", Number(values), " entries but needs ",
                           Number(count), ", one for each of data.", heads,
                           "."});
    }
  }
  return {};
}

std::string CheckDiagram(const base::DictValue& data) {
  base::flat_set<std::string_view> ids;
  for (const auto& node : *data.FindList("nodes")) {
    const auto& id = *node.GetDict().FindString("id");
    if (!ids.insert(id).second) {
      return base::StrCat({"data.nodes has the id \"", id, "\" twice."});
    }
  }
  const auto& edges = *data.FindList("edges");
  for (size_t index = 0; index < edges.size(); ++index) {
    for (const char* end : {"from", "to"}) {
      const auto& id = *edges[index].GetDict().FindString(end);
      if (!ids.contains(id)) {
        return base::StrCat(
            {Join(Join("data.edges", index), end), " names \"", id,
             "\", which isn't the id of a node. The ids are ",
             base::JoinString(
                 std::vector<std::string_view>(ids.begin(), ids.end()), ", "),
             "."});
      }
    }
  }
  return {};
}

std::string CheckWhole(std::string_view kind, const base::DictValue& data) {
  if (kind == "quiz") {
    return CheckQuiz(data);
  }
  if (kind == "chart") {
    return CheckCounts(data, "series", "labels");
  }
  return kind == "diagram" ? CheckDiagram(data) : std::string();
}

bool IsColor(std::string_view text) {
  return text.size() == 7 && text.starts_with('#') &&
         std::ranges::all_of(text.substr(1), &base::IsHexDigit<char>);
}

std::string KindNames() {
  std::vector<std::string_view> kinds;
  for (const auto& rule : kFormRules) {
    kinds.push_back(rule.kind);
  }
  return base::JoinString(kinds, ", ");
}

}  // namespace

const std::string& ReadyForm::title() const {
  return *data.FindString("title");
}

base::DictValue ReadyFormSchema() {
  base::ListValue kinds;
  for (const auto& rule : kFormRules) {
    kinds.Append(rule.kind);
  }
  return base::DictValue()
      .Set("type", "object")
      .Set(
          "properties",
          base::DictValue()
              .Set("kind", base::DictValue()
                               .Set("type", "string")
                               .Set("enum", std::move(kinds)))
              .Set(
                  "data",
                  base::DictValue()
                      .Set("type", "object")
                      .Set(
                          "description",
                          "By kind (? optional, every kind has title): chart "
                          "{kind: line|bar|area, unit?, labels, series[{name, "
                          "values}], note?}; diagram {nodes[{id, label, "
                          "detail?, group?}], edges[{from, to, label?}], "
                          "direction?: down|right}; study_cards {cards[{front, "
                          "back, source?}]}; quiz {questions[{question, "
                          "options, answer: index from 0, explanation?, "
                          "source?}]}; gallery {items[{picture, alt, "
                          "caption?}]}; page_previews {pages[{source, "
                          "description?, picture?}]}. source is an ID such as "
                          "S3, picture a number, both from readings in this "
                          "chat."))
              .Set("color",
                   base::DictValue()
                       .Set("type", "string")
                       .Set("description",
                            "One color of the subject, such as #b4532a. The "
                            "look follows from it"))
              .Set("replaces",
                   base::DictValue()
                       .Set("type", "string")
                       .Set("description",
                            "An earlier drawing to change, such as D1")))
      .Set("required", base::ListValue().Append("kind").Append("data"))
      .Set("additionalProperties", false);
}

base::expected<ReadyForm, std::string> ValidateReadyForm(
    const base::DictValue& arguments) {
  const auto* kind = arguments.FindString("kind");
  const auto rule = kind ? std::ranges::find(kFormRules, *kind, &FormRule::kind)
                         : std::end(kFormRules);
  if (rule == std::end(kFormRules)) {
    return base::unexpected(
        base::StrCat({"kind must be one of ", KindNames(), "."}));
  }
  const auto* raw_data = arguments.FindDict("data");
  const auto* color = arguments.FindString("color");
  if (!raw_data || arguments.size() != (color ? 3u : 2u)) {
    return base::unexpected(base::StrCat(
        {"show takes kind, data and color. data must be an object with ",
         Names(rule->fields), "."}));
  }
  if (color && !IsColor(*color)) {
    return base::unexpected("color must be like #b4532a.");
  }
  const auto encoded = base::WriteJson(arguments);
  if (!encoded || encoded->size() > kInputBytes) {
    return base::unexpected("data is larger than 64 KiB. Show less at once.");
  }
  auto data = raw_data->Clone();
  auto error = Checker().Check(data, rule->fields);
  if (error.empty()) {
    error = CheckWhole(*kind, data);
  }
  if (!error.empty()) {
    return base::unexpected(std::move(error));
  }
  return ReadyForm{*kind, std::move(data), color ? *color : std::string()};
}

std::string ReadyFormDocument(const ReadyForm& form) {
  auto payload = base::WriteJson(
      base::DictValue().Set("kind", form.kind).Set("data", form.data.Clone()));
  if (!payload) {
    return {};
  }
  base::ReplaceSubstringsAfterOffset(&*payload, 0, "<", "\\u003c");
  return base::StrCat(
      {form.color.empty()
           ? std::string("<html>")
           : base::StrCat({"<html style=\"--seed:", form.color, "\">"}),
       "<meta charset=\"utf-8\">"
       "<link rel=\"stylesheet\" href=\"/kit/1/studio.css\">"
       "<link rel=\"stylesheet\" href=\"/kit/1/forms.css\">"
       "<script type=\"module\" src=\"/kit/1/forms.js\"></script>"
       "<script type=\"application/json\" id=\"krypton-form\">",
       *payload, "</script>"});
}

}  // namespace krypton_agent
