#include "chrome/browser/krypton_agent/organization.h"

#include <algorithm>

#include "base/json/string_escape.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/krypton_agent/privacy_filter.h"
#include "chrome/browser/krypton_agent/tab_ids.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/krypton_ui/browser_adapter.h"
#include "chrome/browser/ui/krypton_ui/workspace_session.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "content/public/browser/web_contents.h"

namespace krypton_agent {
namespace {

using Kind = TabIds::Kind;

constexpr Organization::Operation kOperations[]{
    {"krypton_list_tabs",
     "The user's tabs, folders and Spaces, with their IDs.", "", "",
     Step::kSeeTabs},
    {"krypton_open_tab",
     "Open an address in a new tab for the user. Gives its tab ID.", "url",
     "space folder position", Step::kOpenSite},
    {"krypton_activate_tab", "Show a tab to the user.", "tab", ""},
    {"krypton_close_tabs", "Close tabs.", "tabs", "", Step::kCloseTabs},
    {"krypton_apply_organization",
     "Sort up to 40 tabs in the background at once: move them to Spaces or "
     "folders, pin or unpin them. Each tab appears once.",
     "plan", "", Step::kCloseTabs},
    {"krypton_move_tabs",
     "Move tabs to a folder, a Space or a place in the list.", "tabs",
     "space folder position"},
    {"krypton_pin_tabs", "Pin tabs.", "tabs", ""},
    {"krypton_unpin_tabs", "Unpin tabs.", "tabs", ""},
    {"krypton_list_spaces", "The Spaces.", "", "", Step::kSeeTabs},
    {"krypton_list_folders", "The folders.", "", "space", Step::kSeeTabs},
    {"krypton_list_essentials", "The tabs in Essentials.", "", "",
     Step::kSeeTabs},
    {"krypton_add_essential", "Add a tab to Essentials.", "tab", ""},
    {"krypton_remove_essential", "Take a tab out of Essentials.", "tab", "",
     Step::kCloseTabs},
    {"krypton_create_space", "Create a Space and switch to it.", "name", ""},
    {"krypton_rename_space", "Rename a Space.", "space name", ""},
    {"krypton_switch_space", "Switch to a Space.", "space", ""},
    {"krypton_delete_space", "Delete a Space. Its tabs stay.", "space", "",
     Step::kConsequential},
    {"krypton_clear_space",
     "Close the tabs of the open Space that aren't pinned.", "space", "",
     Step::kCloseTabs},
    {"krypton_create_folder", "Create a folder.", "name", "space parent"},
    {"krypton_rename_folder", "Rename a folder.", "folder name", ""},
    {"krypton_move_folder", "Move a folder.", "folder",
     "space parent position"},
    {"krypton_remove_folder", "Delete a folder and close its tabs.", "folder",
     "", Step::kCloseTabs},
    {"krypton_create_split", "Show two tabs side by side.", "tabs", "layout"},
    {"krypton_open_glance", "Show an address in a card above a tab.", "tab url",
     "", Step::kOpenSite},
    {"krypton_new_note", "Create an empty note.", "", "", Step::kCloseTabs},
    {"krypton_new_easel", "Create an empty easel.", "", "", Step::kCloseTabs},
    {"krypton_set_tab_icon", "Give a tab an icon.", "tab glyph", ""},
};

constexpr size_t kMaxListedTabs = 250;

std::vector<std::string_view> Keys(std::string_view keys) {
  return base::SplitStringPiece(keys, " ", base::KEEP_WHITESPACE,
                                base::SPLIT_WANT_NONEMPTY);
}

base::DictValue Property(std::string_view key) {
  const auto text = [](std::string_view description) {
    return base::DictValue()
        .Set("type", "string")
        .Set("description", description);
  };
  const auto list = [](base::DictValue items, int most) {
    return base::DictValue()
        .Set("type", "array")
        .Set("minItems", 1)
        .Set("maxItems", most)
        .Set("items", std::move(items));
  };
  if (key == "tab") {
    return text("Tab ID, such as T3");
  }
  if (key == "tabs") {
    return list(text("Tab ID, such as T3"), 100);
  }
  if (key == "space") {
    return text("Space ID, such as SP1");
  }
  if (key == "folder" || key == "parent") {
    return text("Folder ID, such as F1, or empty for none");
  }
  if (key == "url") {
    return text("Address, link ID such as L17, or the number of a link");
  }
  if (key == "position") {
    return base::DictValue().Set("type", "integer").Set("minimum", 0);
  }
  if (key == "layout") {
    return base::DictValue()
        .Set("type", "integer")
        .Set("minimum", 0)
        .Set("maximum", 9)
        .Set("description", "0 side by side, 1 on top of each other");
  }
  if (key == "plan") {
    return list(
        base::DictValue()
            .Set("type", "object")
            .Set("properties",
                 base::DictValue()
                     .Set("do", base::DictValue()
                                    .Set("type", "string")
                                    .Set("enum", base::ListValue()
                                                     .Append("move")
                                                     .Append("pin")
                                                     .Append("unpin")))
                     .Set("tabs", Property("tabs"))
                     .Set("space", Property("space"))
                     .Set("folder", Property("folder")))
            .Set("required", base::ListValue().Append("do").Append("tabs")),
        8);
  }
  return base::DictValue().Set("type", "string").Set("maxLength", 256);
}

std::string Quoted(std::string_view text) {
  // Also escapes "<", so that a title can't write any tags.
  std::string quoted;
  base::EscapeJSONString(text, /*put_in_quotes=*/true, &quoted);
  return quoted;
}

// For the user, who reads it in a question.
std::string Named(std::string_view text) {
  const std::string line = base::CollapseWhitespaceASCII(text, false);
  return base::StrCat({"“", base::TruncateUTF8ToByteSize(line, 80), "”"});
}

std::string Counted(size_t count, std::string_view one, std::string_view more) {
  return base::StrCat(
      {base::NumberToString(count), " ", count == 1 ? one : more});
}

}  // namespace

Organization::Organization(TabIds& ids) : ids_(ids) {}
Organization::~Organization() = default;

const Organization::Operation* Organization::Find(std::string_view name) {
  const auto* found = std::ranges::find(kOperations, name, &Operation::name);
  return found == std::end(kOperations) ? nullptr : found;
}

base::span<const Organization::Operation> Organization::All() {
  return kOperations;
}

base::DictValue Organization::Schema(const Operation& operation) {
  base::DictValue properties;
  base::ListValue required;
  for (const auto key : Keys(operation.required)) {
    properties.Set(key, Property(key));
    required.Append(key);
  }
  for (const auto key : Keys(operation.optional)) {
    properties.Set(key, Property(key));
  }
  auto schema = base::DictValue()
                    .Set("type", "object")
                    .Set("properties", std::move(properties));
  if (!required.empty()) {
    schema.Set("required", std::move(required));
  }
  return schema;
}

tabs::TabInterface* Organization::FindTab(
    std::string_view id,
    BrowserWindowInterface& browser) const {
  auto* tab = ids_->FindTab(id).Get();
  return tab && tab->GetBrowserWindowInterface() == &browser &&
                 tab->GetContents() && tab->GetProfile() == browser.GetProfile()
             ? tab
             : nullptr;
}

Organization::Summary Organization::Describe(
    const Operation& operation,
    const base::DictValue& arguments,
    BrowserWindowInterface& browser) const {
  Summary summary{.step = operation.step,
                  .title = "Change your tabs?",
                  .detail = std::string(operation.description)};
  auto* view = BrowserView::GetBrowserViewForBrowser(&browser);
  const auto* adapter = view ? view->krypton_ui() : nullptr;
  if (!adapter) {
    return summary;
  }
  const auto text = [&arguments](std::string_view key) {
    const auto* value = arguments.FindString(key);
    return value ? std::string_view(*value) : std::string_view();
  };
  std::vector<tabs::TabInterface*> tabs;
  const auto add_tabs = [&](const base::DictValue& source) {
    if (const auto* list = source.FindList("tabs")) {
      for (const auto& id : *list) {
        if (auto* tab =
                id.is_string() ? FindTab(id.GetString(), browser) : nullptr) {
          tabs.push_back(tab);
        }
      }
    }
  };
  add_tabs(arguments);
  if (auto* tab = FindTab(text("tab"), browser)) {
    tabs.push_back(tab);
  }
  if (const auto* plan = arguments.FindList("plan")) {
    for (const auto& step : *plan) {
      if (const auto* entry = step.GetIfDict()) {
        add_tabs(*entry);
      }
    }
  }
  const auto space = ids_->FindCatalog(Kind::kSpace, text("space")).value_or(0);
  const auto* folder = adapter->folders_.Find(
      ids_->FindCatalog(Kind::kFolder, text("folder")).value_or(0));
  const auto* space_entry = space ? adapter->FindSpace(space) : nullptr;
  const auto name = operation.name;

  // Small changes are easy to take back, large ones aren't.
  if (summary.step == Step::kArrangeTabs) {
    size_t touched = tabs.size();
    bool leaves_space = false;
    if (name == "krypton_move_tabs") {
      const auto target = folder ? folder->space : space;
      leaves_space =
          target && std::ranges::any_of(tabs, [&](auto* tab) {
            return krypton_ui::WorkspaceForTab(tab->GetContents()) != target;
          });
    } else if (folder && name == "krypton_move_folder") {
      touched = 0;
      for (auto* tab : *browser.GetTabStripModel()) {
        touched += adapter->folders_.IsDescendant(
            krypton_ui::FolderForTab(tab->GetContents()), folder->id);
      }
      leaves_space = space && space != folder->space;
    }
    if (touched > 5 || leaves_space) {
      summary.step = Step::kCloseTabs;
    }
  }

  std::string titles;
  for (size_t index = 0; index < std::min<size_t>(tabs.size(), 6); ++index) {
    base::StrAppend(
        &titles,
        {titles.empty() ? "" : ", ",
         Named(base::UTF16ToUTF8(tabs[index]->GetContents()->GetTitle()))});
  }
  if (tabs.size() > 6) {
    base::StrAppend(&titles,
                    {" and ", base::NumberToString(tabs.size() - 6), " more"});
  }
  const auto count = Counted(tabs.size(), "tab", "tabs");
  if (name == "krypton_close_tabs") {
    summary = {summary.step, base::StrCat({"Close ", count, "?"}), titles};
  } else if (name == "krypton_apply_organization") {
    summary = {summary.step, base::StrCat({"Sort ", count, "?"}),
               base::StrCat({"They move to other folders or Spaces, or get "
                             "pinned or unpinned: ",
                             titles, "."})};
  } else if (name == "krypton_move_tabs") {
    summary = {summary.step, base::StrCat({"Move ", count, "?"}), titles};
  } else if (!tabs.empty()) {
    summary.detail = base::StrCat({operation.description, " ", titles});
  } else if (name == "krypton_delete_space" && space_entry) {
    summary = {
        summary.step,
        base::StrCat({"Delete the Space ", Named(space_entry->name), "?"}),
        "Its tabs move to your default Space."};
  } else if (name == "krypton_clear_space" && space_entry) {
    summary = {
        summary.step,
        base::StrCat({"Clear the Space ", Named(space_entry->name), "?"}),
        "The tabs that aren't pinned close."};
  } else if (name == "krypton_remove_folder" && folder) {
    size_t inside = 0;
    for (auto* tab : *browser.GetTabStripModel()) {
      inside += adapter->folders_.IsDescendant(
          krypton_ui::FolderForTab(tab->GetContents()), folder->id);
    }
    summary = {summary.step,
               base::StrCat({"Delete the folder ", Named(folder->name), "?"}),
               base::StrCat(
                   {"It closes ", Counted(inside, "tab", "tabs"), " in it."})};
  } else if (name == "krypton_new_note") {
    summary = {summary.step, "Create a note?", "It opens in a new tab."};
  } else if (name == "krypton_new_easel") {
    summary = {summary.step, "Create an easel?", "It opens in a new tab."};
  }
  return summary;
}

Organization::Result Organization::Read(const Operation& operation,
                                        const base::DictValue& arguments,
                                        BrowserWindowInterface& browser,
                                        krypton_ui::BrowserAdapter& adapter,
                                        PrivacyFilter& filter) {
  const auto name = operation.name;
  const bool all = name == "krypton_list_tabs";
  const url::Origin own;
  std::string text;
  if (all || name == "krypton_list_spaces") {
    for (const auto& space : adapter.workspaces_.spaces) {
      if (adapter.HostsSpace(space.id)) {
        base::StrAppend(
            &text, {"Space ", ids_->ForCatalog(Kind::kSpace, space.id), " ",
                    Quoted(filter.Text(space.name, own)),
                    space.id == adapter.active_space_ ? " open" : "", "\n"});
      }
    }
  }
  if (all || name == "krypton_list_folders") {
    const auto* only = arguments.FindString("space");
    const auto space = ids_->FindCatalog(
        Kind::kSpace, only ? std::string_view(*only) : std::string_view());
    if (!space) {
      return {.text = "Unknown Space. krypton_list_tabs names them.",
              .error = true};
    }
    for (const auto& folder : adapter.folders_.items) {
      if (!adapter.HostsSpace(folder.space) ||
          (*space && *space != folder.space)) {
        continue;
      }
      base::StrAppend(
          &text,
          {"Folder ", ids_->ForCatalog(Kind::kFolder, folder.id), " ",
           Quoted(filter.Text(folder.name, own)), " in ",
           ids_->ForCatalog(folder.parent ? Kind::kFolder : Kind::kSpace,
                            folder.parent ? folder.parent : folder.space),
           "\n"});
    }
  }
  if (all || name == "krypton_list_essentials") {
    size_t listed = 0;
    for (auto* tab : *browser.GetTabStripModel()) {
      auto* contents = tab->GetContents();
      if (!contents || contents->GetBrowserContext() != browser.GetProfile()) {
        continue;
      }
      const bool essential = krypton_ui::EssentialForTab(contents) != 0;
      if (!all && !essential) {
        continue;
      }
      if (listed++ == kMaxListedTabs) {
        text += "(There are more tabs.)\n";
        break;
      }
      const auto& url = contents->GetLastCommittedURL();
      const auto origin = url::Origin::Create(url);
      base::StrAppend(
          &text,
          {"Tab ", ids_->ForTab(tab->GetHandle()), " ",
           Quoted(filter.Text(base::UTF16ToUTF8(contents->GetTitle()), origin)),
           " ", filter.Url(url, origin)});
      const auto folder = krypton_ui::FolderForTab(contents);
      base::StrAppend(
          &text, {" in ", folder ? ids_->ForCatalog(Kind::kFolder, folder)
                                 : ids_->ForCatalog(
                                       Kind::kSpace,
                                       krypton_ui::WorkspaceForTab(contents))});
      base::StrAppend(&text, {essential         ? " essential"
                              : tab->IsPinned() ? " pinned"
                                                : "",
                              contents->IsCurrentlyAudible() ? " playing" : "",
                              tab->IsActivated() ? " on screen" : "", "\n"});
    }
  }
  return {.text = text.empty() ? "There are none." : std::move(text),
          .page_derived = true};
}

}  // namespace krypton_agent
