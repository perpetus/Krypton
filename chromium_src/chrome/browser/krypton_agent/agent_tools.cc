#include "chrome/browser/krypton_agent/agent_tools.h"

#include <algorithm>
#include <utility>

#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/strings/strcat.h"
#include "chrome/browser/krypton_agent/organization.h"
#include "chrome/browser/krypton_agent/ready_forms.h"

namespace krypton_agent {
namespace {

// The whole list goes along with every message of a chat, so a description says
// when to use the tool and nothing that the result says anyway.
struct Tool {
  std::string_view name;
  std::string_view description;
  // The properties of the arguments as JSON, and the names of the required
  // ones with a space between them.
  std::string_view properties;
  std::string_view required;
  bool listed = true;
  // A provider may run it at the same time as others.
  bool only_reads = false;
};

constexpr Tool kTools[]{
    {"read_page",
     "Read a page: its text, with numbers such as [12] for what can be "
     "clicked or filled in. Without tab it reads the page the user is on.",
     R"({"tab":{"type":"string"},)"
     R"("full":{"type":"boolean","description":"With menus and footers"},)"
     R"("continuation":{"type":"integer","minimum":1}})",
     "", true, true},
    {"find_on_page", "Find words on a page. Best for one fact on a long page.",
     R"({"text":{"type":"string","minLength":1,"maxLength":200},)"
     R"("tab":{"type":"string"}})",
     "text", true, true},
    {"click", "Click an element by its number from the last reading.",
     R"({"node":{"type":"integer","minimum":1},)"
     R"("count":{"type":"integer","minimum":1,"maximum":2},)"
     R"("tab":{"type":"string"}})",
     "node"},
    {"type", "Put text into a field. It replaces what is there.",
     R"({"node":{"type":"integer","minimum":1},"text":{"type":"string"},)"
     R"("enter":{"type":"boolean","description":"Press Enter after it"},)"
     R"("mode":{"type":"string","enum":["replace","append","prepend"]},)"
     R"("tab":{"type":"string"}})",
     "node text"},
    {"press_key",
     "Press a key on the page, for the element that has the focus: close a "
     "window of the page, move in a menu, a list or a game, use a shortcut of "
     "the page. Click an element first to give it the focus.",
     R"({"key":{"type":"string","maxLength":12,"description":)"
     R"("Enter, Escape, Tab, Space, Backspace, Delete, Up, Down, Left, Right, )"
     R"(Home, End, PageUp, PageDown, or one character"},)"
     R"("times":{"type":"integer","minimum":1,"maximum":30},)"
     R"("tab":{"type":"string"}})",
     "key"},
    {"select_option", "Choose from a selection list, by the text it shows.",
     R"({"node":{"type":"integer","minimum":1},"option":{"type":"string"},)"
     R"("tab":{"type":"string"}})",
     "node option"},
    {"set_checked", "Turn a checkbox on or off.",
     R"({"node":{"type":"integer","minimum":1},"checked":{"type":"boolean"},)"
     R"("tab":{"type":"string"}})",
     "node checked"},
    {"scroll_page",
     "Scroll a page, or the part of it with this number. Only for the user's "
     "view or to load more: readings have the whole page already.",
     R"({"direction":{"type":"string","enum":["down","up","left","right"]},)"
     R"("to_end":{"type":"boolean"},"node":{"type":"integer","minimum":1},)"
     R"("tab":{"type":"string"}})",
     "direction"},
    {"scroll_to", "Show the user an element.",
     R"({"node":{"type":"integer","minimum":1},"tab":{"type":"string"}})",
     "node"},
    {"act_batch",
     "Several steps on one page in one call, such as filling in a form. Stops "
     "at the first problem.",
     R"({"steps":{"type":"array","minItems":1,"maxItems":8,"items":{)"
     R"("type":"object","properties":{"do":{"type":"string","enum":)"
     R"(["click","type","press_key","select_option","set_checked",)"
     R"("scroll_page","scroll_to","wait"]}},"required":["do"],)"
     R"("description":"do and the arguments of that tool"}},)"
     R"("tab":{"type":"string"}})",
     "steps"},
    {"capture_page",
     "Look at a page as a picture, when its layout, charts or images matter.",
     R"({"full":{"type":"boolean","description":)"
     R"("Also what is below the part on screen"},)"
     R"("tab":{"type":"string"}})",
     ""},
    {"wait", "Wait for a text to appear or to go away, or for a time.",
     R"({"text":{"type":"string","minLength":1,"maxLength":200},)"
     R"("gone":{"type":"string","minLength":1,"maxLength":200},)"
     R"("ms":{"type":"integer","minimum":1,"maximum":10000},)"
     R"("tab":{"type":"string"}})",
     ""},
    {"open_url",
     "Open an address, in the chat's own tab unless you name one. The result "
     "has the page.",
     R"({"url":{"type":"string","maxLength":4096,"description":)"
     R"("Address, link ID such as L17, or the number of a link"},)"
     R"("new_tab":{"type":"boolean"},"tab":{"type":"string"}})",
     "url"},
    {"go_back", "Go back in a tab.", R"({"tab":{"type":"string"}})", ""},
    {"go_forward", "Go forward in a tab.", R"({"tab":{"type":"string"}})", ""},
    {"reload_page", "Reload a tab.", R"({"tab":{"type":"string"}})", ""},
    {"current_tab", "ID, title and address of the tab on screen.", "{}", ""},
    {"web_search",
     "Search the web in the background. Gives titles, addresses and link IDs.",
     R"({"queries":{"type":"array","minItems":1,"maxItems":5,"items":)"
     R"({"type":"string","minLength":1,"maxLength":400}},)"
     R"("continuation":{"type":"integer","minimum":1}})",
     "", true, true},
    {"read_url", "Read pages and PDFs in the background, without a tab.",
     R"({"targets":{"type":"array","minItems":1,"maxItems":8,"items":)"
     R"({"type":"string","minLength":1,"maxLength":4096,"description":)"
     R"("Address or link ID"}},)"
     R"("use_sign_in":{"type":"boolean","description":)"
     R"("Only after a page asked to sign in"},)"
     R"("continuation":{"type":"integer","minimum":1}})",
     "", true, true},
    {"html_render",
     "Draw in the chat with your own HTML, and get a picture of it back. "
     "Libraries and typefaces from cdn.jsdelivr.net/npm, cdnjs and unpkg work "
     "with a version number; nothing else has a network. To change a drawing, "
     "give replaces with edits, or a whole new html.",
     R"({"html":{"type":"string","minLength":1,"maxLength":512000},)"
     R"("title":{"type":"string","minLength":1,"maxLength":200},)"
     R"("replaces":{"type":"string","maxLength":8,"description":)"
     R"("An earlier drawing to change, such as D1"},)"
     R"("edits":{"type":"array","minItems":1,"maxItems":40,"items":{)"
     R"("type":"object","properties":{"old":{"type":"string","minLength":1,)"
     R"("description":"Text that is in the drawing exactly once"},)"
     R"("new":{"type":"string"}},"required":["old","new"]}}})",
     "title"},
    {"html_preview",
     "See what HTML would look like at another width or after some steps, "
     "without showing it to the user.",
     R"({"html":{"type":"string","minLength":1,"maxLength":512000},)"
     R"("width":{"type":"integer","minimum":240,"maximum":1600},)"
     R"("appearance":{"type":"string","enum":["dark","light"]},)"
     R"("steps":{"type":"array","maxItems":12,"items":{"type":"object",)"
     R"("properties":{"action":{"type":"string","enum":)"
     R"(["click","type","press","wait"]},)"
     R"("selector":{"type":"string","maxLength":256},)"
     R"("text":{"type":"string","maxLength":4096},)"
     R"("key":{"type":"string","maxLength":32},)"
     R"("milliseconds":{"type":"integer","minimum":0,"maximum":1000}},)"
     R"("required":["action"]}}})",
     "html", false},
    {"html_guide",
     "How to draw with html_render. design: read it before the first drawing "
     "of a chat. slides: read it for a presentation, deck or ppt. widgets: "
     "things to operate. libraries: maps, formulas, music, 3D and others from "
     "public hosts.",
     R"({"topic":{"type":"string","enum":["design","widgets","charts",)"
     R"("report","slides","motion","libraries"]}})",
     "topic"},
    {"request_handoff",
     "Let the user do a step themselves, such as signing in or paying.",
     R"({"reason":{"type":"string","enum":)"
     R"(["sign_in","verify","enter_information","take_over"]},)"
     R"("tab":{"type":"string"}})",
     "reason"},

    // From here on only `more_tools` names them.
    {"move_mouse", "Move the pointer over an element, such as a menu.",
     R"({"node":{"type":"integer","minimum":1},"tab":{"type":"string"}})",
     "node", false},
    {"drag_and_release", "Drag one element onto another.",
     R"({"from":{"type":"integer","minimum":1},)"
     R"("to":{"type":"integer","minimum":1},"tab":{"type":"string"}})",
     "from to", false},
    {"file_upload",
     "Let the user pick a file for a file field. You don't see the file.",
     R"({"node":{"type":"integer","minimum":1},"tab":{"type":"string"}})",
     "node", false},
    {"save_pdf",
     "Open the print window for the tab on screen, where the user can save it "
     "as a PDF.",
     R"({"tab":{"type":"string"}})", "", false},
    {"translate_page", "Translate a page on this computer.",
     R"({"target_language":{"type":"string","maxLength":32,"description":)"
     R"("Language code, such as de. Without it the user's own."},)"
     R"("tab":{"type":"string"}})",
     "", false},
    {"play_media", "Play the video or sound of a page.",
     R"({"tab":{"type":"string"}})", "", false},
    {"pause_media", "Pause the video or sound of a page.",
     R"({"tab":{"type":"string"}})", "", false},
    {"seek_media", "Go to a place in a video or sound.",
     R"({"seconds":{"type":"number","minimum":0},"tab":{"type":"string"}})",
     "seconds", false},
    {"read_dialog", "Read the message window that a page shows.", "{}", "",
     false},
    {"answer_dialog", "Answer the message window that a page shows.",
     R"({"accept":{"type":"boolean","description":"OK or Cancel"},)"
     R"("text":{"type":"string","maxLength":1024}})",
     "accept", false},
    {"krypton_search_history", "Search the user's browsing history.",
     R"({"query":{"type":"string","minLength":1,"maxLength":160}})", "query",
     false},
    {"krypton_search_chats", "Search the titles of the user's saved chats.",
     R"({"query":{"type":"string","minLength":1,"maxLength":160}})", "query",
     false},
    {"krypton_plugin_guide",
     "How to write a plugin for Krypton's own interface, and the plugins you "
     "wrote. Read it before krypton_write_plugin.",
     R"({"id":{"type":"string","maxLength":128,"description":)"
     R"("Gives this plugin's plugin.json instead"}})",
     "", false},
    {"krypton_write_plugin",
     "Change Krypton's own interface with a plugin, only when the user asks "
     "for that: buttons, panels, rules, shortcuts or a look. Krypton shows it "
     "to the user, who tries it and decides.",
     R"({"manifest":{"type":"string","minLength":2,"maxLength":65536,)"
     R"("description":"The whole plugin.json as text, without pictures. The )"
     R"(ID of a plugin you wrote replaces it."}})",
     "manifest", false},
    {"krypton_help", "How a feature of Krypton works.",
     R"({"topic":{"type":"string","enum":["spaces","essentials","folders",)"
     R"("splits","glance","notes","easels","agent_permissions","plugins",)"
     R"("settings"]}})",
     "topic", false},
};

// The operations on tabs that most requests need.
constexpr std::string_view kListedOperations[] = {
    "krypton_list_tabs", "krypton_open_tab", "krypton_activate_tab",
    "krypton_close_tabs", "krypton_apply_organization"};

constexpr std::string_view kBatchSteps[] = {
    "click",       "type",        "press_key", "select_option",
    "set_checked", "scroll_page", "scroll_to", "wait"};

constexpr std::string_view kShow =
    "Draw an answer from plain data: a card, a chart, a diagram and more.";

const Tool* FindTool(std::string_view name) {
  const auto* found = std::ranges::find(kTools, name, &Tool::name);
  return found == std::end(kTools) ? nullptr : found;
}

base::DictValue SchemaOf(const Tool& tool) {
  auto schema = base::DictValue().Set("type", "object");
  schema.Set("properties",
             base::JSONReader::ReadDict(tool.properties, base::JSON_PARSE_RFC)
                 .value_or(base::DictValue()));
  base::ListValue required;
  std::string_view names = tool.required;
  while (!names.empty()) {
    const size_t size = std::min(names.find(' '), names.size());
    required.Append(names.substr(0, size));
    names.remove_prefix(std::min(size + 1, names.size()));
  }
  if (!required.empty()) {
    schema.Set("required", std::move(required));
  }
  return schema;
}

std::string_view DescriptionOf(std::string_view name) {
  if (const auto* tool = FindTool(name)) {
    return tool->description;
  }
  if (const auto* operation = Organization::Find(name)) {
    return operation->description;
  }
  return name == "show" ? kShow : std::string_view();
}

base::DictValue Entry(std::string_view name,
                      std::string_view description,
                      base::DictValue schema,
                      bool only_reads) {
  auto entry = base::DictValue()
                   .Set("name", name)
                   .Set("description", description)
                   .Set("inputSchema", std::move(schema));
  if (only_reads) {
    entry.Set("annotations", base::DictValue().Set("readOnlyHint", true));
  }
  return entry;
}

base::DictValue MoreToolsSchema() {
  return base::DictValue()
      .Set("type", "object")
      .Set("properties",
           base::DictValue()
               .Set("name", base::DictValue().Set("type", "string"))
               .Set("arguments", base::DictValue().Set("type", "object")))
      .Set("required", base::ListValue().Append("name"));
}

}  // namespace

base::ListValue ListTools(ToolFilter can_call) {
  base::ListValue tools;
  std::string more =
      "The browser's other tools. A name alone gives what that tool does and "
      "its arguments. Names: ";
  std::string_view separator;
  const auto add_name = [&](std::string_view name) {
    base::StrAppend(&more, {separator, name});
    separator = ", ";
  };
  for (const auto& tool : kTools) {
    if (!can_call(tool.name)) {
      continue;
    }
    if (tool.listed) {
      tools.Append(
          Entry(tool.name, tool.description, SchemaOf(tool), tool.only_reads));
    } else {
      add_name(tool.name);
    }
  }
  if (can_call("show")) {
    tools.Append(Entry("show", kShow, ReadyFormSchema(), false));
  }
  for (const auto& operation : Organization::All()) {
    if (!can_call(operation.name)) {
      continue;
    }
    if (std::ranges::contains(kListedOperations, operation.name)) {
      tools.Append(Entry(operation.name, operation.description,
                         Organization::Schema(operation), false));
    } else {
      add_name(operation.name);
    }
  }
  tools.Append(Entry("more_tools", more, MoreToolsSchema(), false));
  return tools;
}

std::string ExplainTool(std::string_view name) {
  const auto schema = ToolSchema(name);
  const auto* properties = schema ? schema->FindDict("properties") : nullptr;
  if (!properties) {
    return {};
  }
  const auto* required = schema->FindList("required");
  return base::StrCat({name, ": ", DescriptionOf(name), "\nArguments: ",
                       properties->empty()
                           ? "none"
                           : base::WriteJson(*properties).value_or("none"),
                       required ? "\nRequired: " : "",
                       required ? base::WriteJson(*required).value_or("") : "",
                       "\nCall more_tools with this name and the arguments."});
}

std::optional<base::DictValue> ToolSchema(std::string_view name) {
  if (const auto* tool = FindTool(name)) {
    return SchemaOf(*tool);
  }
  if (const auto* operation = Organization::Find(name)) {
    return Organization::Schema(*operation);
  }
  if (name == "show") {
    return ReadyFormSchema();
  }
  if (name == "more_tools") {
    return MoreToolsSchema();
  }
  return std::nullopt;
}

bool IsProgramTool(std::string_view name) {
  return name != "show" && name != "krypton_search_chats" &&
         name != "krypton_plugin_guide" && name != "krypton_write_plugin" &&
         !name.starts_with("html_");
}

bool IsBatchStep(std::string_view name) {
  return std::ranges::contains(kBatchSteps, name);
}

}  // namespace krypton_agent
