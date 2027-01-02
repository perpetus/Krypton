#include "chrome/browser/krypton_agent/tool_labels.h"

#include <algorithm>
#include <vector>

#include "base/strings/string_util.h"
#include "base/values.h"
#include "chrome/browser/krypton_agent/privacy_filter.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace krypton_agent {
namespace {

struct Entry {
  std::string_view tool;
  ToolLabels labels;
};

constexpr Entry kLabels[] = {
    {"act_batch", {"Running page actions", "Ran page actions"}},
    {"answer_dialog", {"Answering a page dialog", "Answered a page dialog"}},
    {"capture_page", {"Capturing the page", "Captured the page"}},
    {"click", {"Clicking", "Clicked"}},
    {"current_tab", {"Checking the active tab", "Checked the active tab"}},
    {"drag_and_release", {"Dragging a page element", "Dragged a page element"}},
    {"file_upload", {"Opening the file picker", "Opened the file picker"}},
    {"find_on_page", {"Searching the page", "Searched the page"}},
    {"go_back", {"Going back", "Went back"}},
    {"go_forward", {"Going forward", "Went forward"}},
    {"html_guide", {"Planning the design", "Planned the design"}},
    {"html_preview", {"Previewing a visual", "Previewed a visual"}},
    {"html_render", {"Drawing a visual", "Drew a visual"}},
    {"krypton_activate_tab", {"Activating a tab", "Activated a tab"}},
    {"krypton_add_essential", {"Adding an Essential", "Added an Essential"}},
    {"krypton_apply_organization", {"Organizing tabs", "Organized tabs"}},
    {"krypton_clear_space", {"Clearing a Space", "Cleared a Space"}},
    {"krypton_close_tabs", {"Closing tabs", "Closed tabs"}},
    {"krypton_create_folder", {"Creating a folder", "Created a folder"}},
    {"krypton_create_space", {"Creating a Space", "Created a Space"}},
    {"krypton_create_split", {"Creating a split", "Created a split"}},
    {"krypton_delete_space", {"Removing a Space", "Removed a Space"}},
    {"krypton_help", {"Reading Krypton help", "Read Krypton help"}},
    {"krypton_list_essentials",
     {"Looking up Essentials", "Looked up Essentials"}},
    {"krypton_list_folders", {"Looking up folders", "Looked up folders"}},
    {"krypton_list_spaces", {"Looking up Spaces", "Looked up Spaces"}},
    {"krypton_list_tabs", {"Looking at your tabs", "Looked at your tabs"}},
    {"krypton_move_folder", {"Moving a folder", "Moved a folder"}},
    {"krypton_move_tabs", {"Moving tabs", "Moved tabs"}},
    {"krypton_new_easel", {"Creating an easel", "Created an easel"}},
    {"krypton_new_note", {"Creating a note", "Created a note"}},
    {"krypton_open_glance", {"Opening a Glance", "Opened a Glance"}},
    {"krypton_open_tab", {"Opening a tab", "Opened a tab"}},
    {"krypton_pin_tabs", {"Pinning tabs", "Pinned tabs"}},
    {"krypton_plugin_guide",
     {"Reading how plugins work", "Read how plugins work"}},
    {"krypton_remove_essential",
     {"Removing an Essential", "Removed an Essential"}},
    {"krypton_remove_folder", {"Removing a folder", "Removed a folder"}},
    {"krypton_rename_folder", {"Renaming a folder", "Renamed a folder"}},
    {"krypton_rename_space", {"Renaming a Space", "Renamed a Space"}},
    {"krypton_search_chats", {"Searching saved chats", "Searched saved chats"}},
    {"krypton_search_history",
     {"Searching browsing history", "Searched browsing history"}},
    {"krypton_set_tab_icon", {"Setting a tab icon", "Set a tab icon"}},
    {"krypton_switch_space", {"Switching Spaces", "Switched Spaces"}},
    {"krypton_unpin_tabs", {"Unpinning tabs", "Unpinned tabs"}},
    {"krypton_write_plugin", {"Waiting for you in Settings", "Wrote a plugin"}},
    {"move_mouse", {"Hovering over the page", "Hovered over the page"}},
    {"open_url", {"Opening a page", "Opened a page"}},
    {"pause_media", {"Pausing media", "Paused media"}},
    {"play_media", {"Playing media", "Played media"}},
    {"press_key", {"Pressing", "Pressed"}},
    {"read_dialog", {"Reading a page dialog", "Read a page dialog"}},
    {"read_page", {"Reading the page", "Read the page"}},
    {"read_url", {"Reading pages", "Read pages"}},
    {"reload_page", {"Reloading the page", "Reloaded the page"}},
    {"request_handoff", {"Asking you to take over", "Returned control"}},
    {"save_pdf", {"Opening Save as PDF", "Opened Save as PDF"}},
    {"scroll_page", {"Scrolling the page", "Scrolled the page"}},
    {"scroll_to", {"Scrolling to an element", "Scrolled to an element"}},
    {"seek_media", {"Seeking in media", "Sought in media"}},
    {"select_option", {"Choosing an option", "Chose an option"}},
    {"set_checked", {"Setting a checkbox", "Set a checkbox"}},
    {"show", {"Drawing an answer", "Drew an answer"}},
    {"translate_page", {"Translating the page", "Translated the page"}},
    {"type", {"Typing into", "Typed into"}},
    {"wait", {"Waiting for the page", "Waited for the page"}},
    {"web_search", {"Searching the web", "Searched the web"}},
};

// All searches of a call, as the step shows them.
std::string Searches(const base::DictValue& arguments) {
  std::vector<std::string> searches;
  if (const auto* queries = arguments.FindList("queries")) {
    for (const auto& query : *queries) {
      if (query.is_string()) {
        searches.push_back(CleanToolDetail(query.GetString()));
      }
    }
  }
  return base::JoinString(searches, " · ");
}

std::string FirstString(const base::DictValue& arguments,
                        std::string_view key) {
  const auto* items = arguments.FindList(key);
  const auto* text =
      items && !items->empty() ? items->front().GetIfString() : nullptr;
  return text ? *text : std::string();
}

}  // namespace

ToolLabels GetToolLabels(std::string_view tool) {
  const auto found = std::ranges::find(kLabels, tool, &Entry::tool);
  return found == std::end(kLabels)
             ? ToolLabels{"Running a browser action", "Ran a browser action"}
             : found->labels;
}

std::string CleanToolDetail(std::string_view detail) {
  PrivacyFilter filter(PrivacyFilter::PlaceholderMode::kRedact);
  const auto filtered = filter.Text(detail.substr(0, 1024), url::Origin());
  auto line = base::CollapseWhitespaceASCII(filtered, false);
  std::string bounded;
  base::TruncateUTF8ToByteSize(line, 160, &bounded);
  return bounded;
}

std::string GetToolDetail(std::string_view tool,
                          const base::DictValue& arguments) {
  if (tool == "web_search") {
    return Searches(arguments);
  }
  if (tool == "press_key") {
    const auto* key = arguments.FindString("key");
    return key ? CleanToolDetail(*key) : std::string();
  }
  if (const auto* address = arguments.FindString("url")) {
    return std::string(GURL(*address).host());
  }
  // What a drawing is called, and a guide for one kind of them.
  if (tool == "html_render") {
    const auto* title = arguments.FindString("title");
    return title ? CleanToolDetail(*title) : std::string();
  }
  if (tool == "html_guide") {
    const auto* topic = arguments.FindString("topic");
    return topic && *topic != "design" ? CleanToolDetail(*topic)
                                       : std::string();
  }
  if (tool == "read_url") {
    return std::string(GURL(FirstString(arguments, "targets")).host());
  }
  return {};
}

}  // namespace krypton_agent
