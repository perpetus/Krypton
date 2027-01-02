#include "chrome/browser/krypton_agent/tool_arguments.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "chrome/browser/krypton_agent/agent_tools.h"

namespace krypton_agent {
namespace {

constexpr std::pair<std::string_view, std::string_view> kToolNames[] = {
    {"read_tab", "read_page"},
    {"read_context_tab", "read_page"},
    {"find_and_highlight", "find_on_page"},
    {"navigate", "open_url"},
    {"scroll", "scroll_page"},
    {"hover", "move_mouse"},
    {"perform_search", "web_search"},
    {"press", "press_key"},
    {"keypress", "press_key"},
    {"krypton_close_tab", "krypton_close_tabs"},
    {"krypton_close_work_tab", "krypton_close_tabs"},
    {"krypton_list_work_tabs", "krypton_list_tabs"},
};

// What models write, and the fields that it can stand for. The first one that
// the tool has counts.
constexpr std::pair<std::string_view, std::string_view> kFieldNames[] = {
    {"dom_node_id", "node"},
    {"node_id", "node"},
    {"element", "node"},
    {"id", "node"},
    {"id", "tab"},
    {"tab_id", "tab"},
    {"tabId", "tab"},
    {"tab", "tabs"},
    {"tabs", "tab"},
    {"from_dom_node_id", "from"},
    {"to_dom_node_id", "to"},
    {"follow_by_enter", "enter"},
    {"press_enter", "enter"},
    {"submit", "enter"},
    {"click_count", "count"},
    {"value", "option"},
    {"value", "text"},
    {"text", "option"},
    {"until", "text"},
    {"text", "key"},
    {"count", "times"},
    {"query", "queries"},
    {"query", "text"},
    {"q", "queries"},
    {"url", "targets"},
    {"urls", "targets"},
    {"address", "url"},
    {"link", "url"},
    {"wait_time_ms", "ms"},
    {"milliseconds", "ms"},
    {"prompt", "text"},
};

// Older fields that no longer say anything.
constexpr std::string_view kIgnoredFields[] = {"distance", "granularity"};

std::string Join(const base::ListValue& values) {
  std::string joined;
  for (const auto& value : values) {
    if (value.is_string()) {
      base::StrAppend(&joined, {joined.empty() ? "" : ", ", value.GetString()});
    }
  }
  return joined;
}

std::string TakesFields(std::string_view tool, const base::DictValue& schema) {
  const auto* properties = schema.FindDict("properties");
  const auto* required = schema.FindList("required");
  if (!properties || properties->empty()) {
    return base::StrCat({tool, " takes no arguments."});
  }
  std::string fields;
  for (const auto [name, property] : *properties) {
    base::StrAppend(
        &fields, {fields.empty() ? "" : ", ", name,
                  required && required->contains(name) ? "" : " (optional)"});
  }
  return base::StrCat({tool, " takes: ", fields, "."});
}

std::string Needs(std::string_view path, std::string_view what) {
  return base::StrCat({path, " has to be ", what, "."});
}

std::optional<std::string> Fit(base::Value& value,
                               const base::DictValue& schema,
                               const std::string& path);

std::optional<std::string> FitNumber(base::Value& value,
                                     const base::DictValue& schema,
                                     const std::string& path,
                                     bool whole) {
  double number = 0;
  if (value.is_string() &&
      base::StringToDouble(
          base::TrimString(value.GetString(), "[] ", base::TRIM_ALL),
          &number)) {
    value = base::Value(number);
  }
  const std::string_view kind = whole ? "a whole number" : "a number";
  if (!value.is_int() && !value.is_double()) {
    return Needs(path, kind);
  }
  number = value.GetDouble();
  if (!std::isfinite(number) ||
      (whole && (number != std::floor(number) || std::abs(number) > 2e9))) {
    return Needs(path, kind);
  }
  const auto minimum = schema.FindDouble("minimum");
  const auto maximum = schema.FindDouble("maximum");
  if ((minimum && number < *minimum) || (maximum && number > *maximum)) {
    return Needs(
        path, base::StrCat(
                  {kind, minimum ? " from " : "",
                   minimum ? base::NumberToString(*minimum) : std::string(),
                   maximum ? " to " : "",
                   maximum ? base::NumberToString(*maximum) : std::string()}));
  }
  if (whole) {
    value = base::Value(static_cast<int>(number));
  }
  return std::nullopt;
}

std::optional<std::string> FitText(base::Value& value,
                                   const base::DictValue& schema,
                                   const std::string& path) {
  if (value.is_int()) {
    value = base::Value(base::NumberToString(value.GetInt()));
  }
  if (!value.is_string()) {
    return Needs(path, "text");
  }
  const size_t size = value.GetString().size();
  const auto shortest = schema.FindInt("minLength").value_or(0);
  const auto longest = schema.FindInt("maxLength").value_or(20000);
  if (size < static_cast<size_t>(shortest)) {
    return Needs(path, "a text that isn't empty");
  }
  if (size > static_cast<size_t>(longest)) {
    return Needs(path, base::StrCat({"at most ", base::NumberToString(longest),
                                     " bytes long"}));
  }
  if (const auto* words = schema.FindList("enum");
      words && !words->contains(value.GetString())) {
    auto lower = base::ToLowerASCII(value.GetString());
    if (!words->contains(lower)) {
      return Needs(path, base::StrCat({"one of: ", Join(*words)}));
    }
    value = base::Value(std::move(lower));
  }
  return std::nullopt;
}

std::optional<std::string> FitList(base::Value& value,
                                   const base::DictValue& schema,
                                   const std::string& path) {
  if (!value.is_list()) {
    value = base::Value(base::ListValue().Append(std::move(value)));
  }
  auto& list = value.GetList();
  const size_t least = schema.FindInt("minItems").value_or(0);
  const size_t most = schema.FindInt("maxItems").value_or(100);
  if (list.size() < least || list.size() > most) {
    return Needs(
        path, base::StrCat({"a list with ", base::NumberToString(least), " to ",
                            base::NumberToString(most), " entries"}));
  }
  if (const auto* items = schema.FindDict("items")) {
    for (size_t index = 0; index < list.size(); ++index) {
      if (auto problem = Fit(
              list[index], *items,
              base::StrCat({path, "[", base::NumberToString(index), "]"}))) {
        return problem;
      }
    }
  }
  return std::nullopt;
}

std::optional<std::string> FitFields(base::DictValue& fields,
                                     const base::DictValue& schema,
                                     const std::string& path) {
  const auto* properties = schema.FindDict("properties");
  const std::string prefix = path.empty() ? "" : path + ".";
  for (const auto [name, property] : *properties) {
    auto* value = fields.Find(name);
    if (!value) {
      continue;
    }
    const auto* required = schema.FindList("required");
    if (value->is_none() && !(required && required->contains(name))) {
      fields.Remove(name);
    } else if (auto problem = Fit(*value, property.GetDict(), prefix + name)) {
      return problem;
    }
  }
  if (const auto* required = schema.FindList("required")) {
    for (const auto& name : *required) {
      if (!fields.contains(name.GetString())) {
        return base::StrCat({prefix, name.GetString(), " is missing."});
      }
    }
  }
  return std::nullopt;
}

std::optional<std::string> Fit(base::Value& value,
                               const base::DictValue& schema,
                               const std::string& path) {
  const auto* type = schema.FindString("type");
  const std::string_view kind = type ? std::string_view(*type) : "";
  if (kind == "integer" || kind == "number") {
    return FitNumber(value, schema, path, kind == "integer");
  }
  if (kind == "boolean") {
    if (value.is_string() &&
        (value.GetString() == "true" || value.GetString() == "false")) {
      value = base::Value(value.GetString() == "true");
    }
    return value.is_bool() ? std::nullopt
                           : std::make_optional(Needs(path, "true or false"));
  }
  if (kind == "array") {
    return FitList(value, schema, path);
  }
  if (kind == "object") {
    if (!value.is_dict()) {
      return Needs(path, "an object");
    }
    return schema.contains("properties")
               ? FitFields(value.GetDict(), schema, path)
               : std::nullopt;
  }
  return FitText(value, schema, path);
}

// Gives the fields the names of the schema. Returns the first one that it
// doesn't know.
std::optional<std::string> RenameFields(base::DictValue& arguments,
                                        const base::DictValue& properties) {
  std::vector<std::string> unknown;
  for (const auto [name, value] : arguments) {
    if (!properties.contains(name)) {
      unknown.push_back(name);
    }
  }
  for (const auto& name : unknown) {
    auto value = arguments.Extract(name);
    const auto known =
        std::ranges::find_if(kFieldNames, [&](const auto& entry) {
          return entry.first == name && properties.contains(entry.second) &&
                 !arguments.contains(entry.second);
        });
    if (known != std::end(kFieldNames)) {
      if (value->is_list() && value->GetList().size() == 1 &&
          known->second == "tab") {
        auto first = std::move(value->GetList().front());
        value = std::move(first);
      }
      arguments.Set(known->second, std::move(*value));
    } else if (!std::ranges::contains(kIgnoredFields, name) &&
               !value->is_none()) {
      return name;
    }
  }
  return std::nullopt;
}

std::optional<std::string> FitBatch(base::DictValue& arguments) {
  auto& steps = *arguments.FindList("steps");
  for (size_t index = 0; index < steps.size(); ++index) {
    auto& step = steps[index].GetDict();
    const std::string tool = *step.FindString("do");
    // Some models keep the arguments apart.
    auto fields = step.contains("arguments") && step.FindDict("arguments")
                      ? step.FindDict("arguments")->Clone()
                      : step.Clone();
    fields.Remove("do");
    fields.Remove("tab");
    if (auto problem = FitArguments(tool, fields)) {
      return base::StrCat(
          {"Step ", base::NumberToString(index + 1), ": ", *problem});
    }
    fields.Set("do", tool);
    steps[index] = base::Value(std::move(fields));
  }
  return std::nullopt;
}

// What the schema can't say.
std::optional<std::string> CheckRest(std::string_view tool,
                                     const base::DictValue& arguments) {
  if ((tool == "web_search" || tool == "read_url") &&
      !arguments.contains("continuation") &&
      !arguments.contains(tool == "web_search" ? "queries" : "targets")) {
    return base::StrCat(
        {tool == "web_search" ? "queries" : "targets", " is missing."});
  }
  if (tool == "wait" && arguments.empty()) {
    return "One of text, gone and ms is missing.";
  }
  if (tool == "html_preview") {
    int waits = 0;
    if (const auto* steps = arguments.FindList("steps")) {
      for (const auto& entry : *steps) {
        const auto& step = entry.GetDict();
        const auto& action = *step.FindString("action");
        const std::string_view needs = action == "wait"    ? "milliseconds"
                                       : action == "press" ? "key"
                                       : action == "type"  ? "text"
                                                           : "selector";
        if (!step.contains(needs) ||
            (action != "wait" && !step.contains("selector"))) {
          return base::StrCat(
              {"A ", action, " step needs ",
               action == "wait" || action == "click" ? "" : "selector and ",
               needs, "."});
        }
        waits += step.FindInt("milliseconds").value_or(0);
      }
    }
    if (waits > 3000) {
      return "The steps may wait 3000 milliseconds in total.";
    }
  }
  if (tool == "html_preview" || tool == "html_render") {
    const auto* html = arguments.FindString("html");
    if (!html &&
        !(arguments.contains("replaces") && arguments.contains("edits"))) {
      return "html is missing. A change needs replaces and edits.";
    }
    if (html && arguments.contains("edits")) {
      return "Give html or edits, not both.";
    }
    if (html && std::ranges::any_of(*html, [](unsigned char c) {
          return c < 0x20 && c != '\n' && c != '\r' && c != '\t';
        })) {
      return "html contains control characters.";
    }
  }
  return std::nullopt;
}

}  // namespace

std::string_view CanonicalTool(std::string_view name) {
  for (const auto& [alias, tool] : kToolNames) {
    if (alias == name) {
      return tool;
    }
  }
  return name;
}

std::optional<std::string> FitArguments(std::string_view tool,
                                        base::DictValue& arguments) {
  const auto schema = ToolSchema(tool);
  if (!schema) {
    return base::StrCat({"There is no tool ", tool, "."});
  }
  if (tool == "show") {
    return std::nullopt;  // The form says itself what is wrong, and where.
  }
  if (const auto* granularity = arguments.FindString("granularity");
      granularity && tool == "scroll_page") {
    arguments.Set("to_end", *granularity == "document");
  }
  auto problem = RenameFields(arguments, *schema->FindDict("properties"));
  if (problem) {
    problem = base::StrCat({"Unknown field ", *problem, "."});
  } else {
    problem = FitFields(arguments, *schema, {});
  }
  if (!problem) {
    problem =
        tool == "act_batch" ? FitBatch(arguments) : CheckRest(tool, arguments);
  }
  if (problem) {
    return base::StrCat({*problem, " ", TakesFields(tool, *schema)});
  }
  return std::nullopt;
}

}  // namespace krypton_agent
