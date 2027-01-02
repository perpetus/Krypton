#include "chrome/browser/krypton_agent/organization.h"

#include <algorithm>
#include <utility>

#include "base/containers/flat_set.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "chrome/browser/krypton_agent/tab_ids.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/krypton_ui/browser_adapter.h"
#include "chrome/browser/ui/krypton_ui/document_store.h"
#include "chrome/browser/ui/krypton_ui/site_customization.h"
#include "chrome/browser/ui/krypton_ui/workspace_session.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "content/public/browser/web_contents.h"

namespace krypton_agent {
namespace {

using Kind = TabIds::Kind;
using Result = Organization::Result;

Result Error(std::string message) {
  return {.text = std::move(message), .error = true};
}

Result Done(std::string message) {
  return {.text = std::move(message)};
}

std::string_view String(const base::DictValue& arguments,
                        std::string_view key) {
  const auto* value = arguments.FindString(key);
  return value ? std::string_view(*value) : std::string_view();
}

KrStr Wire(std::string_view text) {
  return {text.data(), text.size()};
}

}  // namespace

Result Organization::Run(const Operation& operation,
                         const base::DictValue& arguments,
                         BrowserWindowInterface& browser,
                         PrivacyFilter& filter) {
  auto* view = BrowserView::GetBrowserViewForBrowser(&browser);
  auto* adapter = view ? view->krypton_ui() : nullptr;
  if (!adapter || !adapter->ready() || !adapter->presented() ||
      !browser.GetProfile() || !browser.GetProfile()->IsRegularProfile() ||
      !browser.GetTabStripModel()) {
    return Error("This window's tabs can't be changed right now.");
  }
  if (operation.step == Step::kSeeTabs) {
    return Read(operation, arguments, browser, *adapter, filter);
  }
  const auto space =
      ids_->FindCatalog(Kind::kSpace, String(arguments, "space"));
  const auto folder =
      ids_->FindCatalog(Kind::kFolder, String(arguments, "folder"));
  const auto parent =
      ids_->FindCatalog(Kind::kFolder, String(arguments, "parent"));
  if (!space || (*space && !adapter->HostsSpace(*space))) {
    return Error(
        "Unknown Space. Use an ID from krypton_list_tabs, such as "
        "SP1.");
  }
  if (!folder || !parent || (*folder && !adapter->folders_.Find(*folder)) ||
      (*parent && !adapter->folders_.Find(*parent))) {
    return Error(
        "Unknown folder. Use an ID from krypton_list_tabs, such as "
        "F1.");
  }
  const auto name = operation.name;
  if (name == "krypton_apply_organization") {
    return ApplyPlan(*arguments.FindList("plan"), browser, *adapter);
  }
  if (name == "krypton_open_tab") {
    return OpenTab(arguments, *space, *folder, browser, *adapter);
  }
  if (name.ends_with("_space")) {
    return ChangeSpace(name, arguments, *space, *adapter);
  }
  if (name.ends_with("_folder")) {
    return ChangeFolder(name, arguments, *space, *folder, *parent, *adapter);
  }
  if (name == "krypton_new_note" || name == "krypton_new_easel") {
    if (!adapter->CanCreateDocument()) {
      return Error("Notes and easels can't be created right now.");
    }
    const bool note = name == "krypton_new_note";
    adapter->NewDocument(note ? krypton_ui::DocumentKind::kNote
                              : krypton_ui::DocumentKind::kEasel);
    return Done(note ? "Created an empty note." : "Created an empty easel.");
  }
  return ChangeTabs(name, arguments, *space, *folder, browser, *adapter);
}

Result Organization::ChangeSpace(std::string_view name,
                                 const base::DictValue& arguments,
                                 uint64_t space,
                                 krypton_ui::BrowserAdapter& adapter) {
  const auto label = String(arguments, "name");
  const auto* entry = space ? adapter.FindSpace(space) : nullptr;
  if (name == "krypton_create_space") {
    if (adapter.hosted() || label.empty()) {
      return Error(
          "A Space needs a name, and can be created only in the "
          "profile's main window.");
    }
    base::flat_set<uint64_t> known;
    for (const auto& existing : adapter.workspaces_.spaces) {
      known.insert(existing.id);
    }
    krypton_ui::Workspace value;
    value.name = label;
    adapter.EditWorkspace(KR_WORKSPACE_UPSERT, std::move(value));
    for (const auto& existing : adapter.workspaces_.spaces) {
      if (!known.contains(existing.id)) {
        return Done(base::StrCat({"Created Space ",
                                  ids_->ForCatalog(Kind::kSpace, existing.id),
                                  ". It's open now."}));
      }
    }
    return Error("The Space could not be created.");
  }
  if (!entry) {
    return Error(
        "Unknown Space. Use an ID from krypton_list_tabs, such as "
        "SP1.");
  }
  if (name == "krypton_switch_space") {
    adapter.SwitchWorkspace(space);
    return Done("The Space is open now.");
  }
  if (name == "krypton_clear_space") {
    if (adapter.active_space_ != space) {
      return Error("Only the open Space can be cleared. Switch to it first.");
    }
    adapter.ClearTemporaryTabs(space);
    return Done("Closed the tabs that weren't pinned.");
  }
  if (adapter.hosted()) {
    return Error("This works only in the profile's main window.");
  }
  auto value = *entry;
  if (name == "krypton_delete_space") {
    if (space == krypton_ui::kDefaultWorkspace) {
      return Error("The default Space can't be deleted.");
    }
    adapter.EditWorkspace(KR_WORKSPACE_REMOVE, std::move(value));
    return adapter.FindSpace(space) ? Error("Close the Space's tabs first.")
                                    : Done("Deleted the Space.");
  }
  if (label.empty()) {
    return Error("The Space needs a name.");
  }
  value.name = label;
  adapter.EditWorkspace(KR_WORKSPACE_UPSERT, std::move(value));
  return Done("Renamed the Space.");
}

Result Organization::ChangeFolder(std::string_view name,
                                  const base::DictValue& arguments,
                                  uint64_t space,
                                  uint64_t folder,
                                  uint64_t parent,
                                  krypton_ui::BrowserAdapter& adapter) {
  const auto* current = folder ? adapter.folders_.Find(folder) : nullptr;
  const bool creates = name == "krypton_create_folder";
  if (!creates && !current) {
    return Error(
        "Unknown folder. Use an ID from krypton_list_tabs, such as "
        "F1.");
  }
  // FolderCommand() replaces the entry that `current` points to.
  const std::string glyph = current ? current->glyph : std::string();
  const std::string label(String(arguments, "name"));
  const auto next_id = adapter.folders_.next_id;
  KrFolderCommand command{};
  command.struct_size = sizeof(command);
  command.kind = creates                           ? KR_FOLDER_CREATE
                 : name == "krypton_rename_folder" ? KR_FOLDER_RENAME
                 : name == "krypton_remove_folder" ? KR_FOLDER_DELETE
                                                   : KR_FOLDER_MOVE;
  command.folder = folder;
  command.space = space;
  command.parent = parent;
  command.index = arguments.FindInt("position").value_or(0);
  command.name = Wire(label);
  command.glyph = Wire(glyph);
  if (adapter.FolderCommand(command) != KR_OK) {
    return Error("The browser refused this change to the folder.");
  }
  if (creates) {
    return Done(base::StrCat(
        {"Created folder ", ids_->ForCatalog(Kind::kFolder, next_id), "."}));
  }
  return Done(name == "krypton_remove_folder" ? "Deleted the folder."
                                              : "Changed the folder.");
}

Result Organization::OpenTab(const base::DictValue& arguments,
                             uint64_t space,
                             uint64_t folder,
                             BrowserWindowInterface& browser,
                             krypton_ui::BrowserAdapter& adapter) {
  const auto* destination = folder ? adapter.folders_.Find(folder) : nullptr;
  if (destination) {
    if (space && space != destination->space) {
      return Error("The folder is in another Space. Leave the Space out.");
    }
    space = destination->space;
  }
  NavigateParams params(&browser, GURL(String(arguments, "url")),
                        ui::PAGE_TRANSITION_AUTO_BOOKMARK);
  params.disposition = WindowOpenDisposition::kNewBackgroundTab;
  if (const auto position = arguments.FindInt("position")) {
    params.tabstrip_index = *position;
  }
  Navigate(&params);
  auto* tab = params.navigated_or_inserted_contents
                  ? tabs::TabInterface::MaybeGetFromContents(
                        params.navigated_or_inserted_contents)
                  : nullptr;
  if (!tab || tab->GetBrowserWindowInterface() != &browser) {
    return Error("The tab didn't open in this window.");
  }
  adapter.AssignWorkspace(*tab, space ? space : adapter.active_space_);
  if (folder) {
    adapter.AssignFolder(*tab, folder);
  }
  return {.opened = tab->GetHandle()};
}

Result Organization::ChangeTabs(std::string_view name,
                                const base::DictValue& arguments,
                                uint64_t space,
                                uint64_t folder,
                                BrowserWindowInterface& browser,
                                krypton_ui::BrowserAdapter& adapter) {
  std::vector<tabs::TabHandle> targets;
  std::string changed;
  const auto add_tab = [&](std::string_view id) {
    auto* tab = FindTab(id, browser);
    if (tab && !std::ranges::contains(targets, tab->GetHandle())) {
      targets.push_back(tab->GetHandle());
      base::StrAppend(&changed, {changed.empty() ? "" : ", ",
                                 ids_->ForTab(tab->GetHandle())});
    }
    return tab != nullptr;
  };
  const auto unknown = [](std::string_view id) {
    return Error(base::StrCat({"There is no tab ", id,
                               " in this window. krypton_list_tabs has the "
                               "IDs."}));
  };
  if (const auto* list = arguments.FindList("tabs")) {
    for (const auto& id : *list) {
      if (!add_tab(id.GetString())) {
        return unknown(id.GetString());
      }
    }
  } else if (!add_tab(String(arguments, "tab"))) {
    return unknown(String(arguments, "tab"));
  }
  auto* first = targets.front().Get();
  const auto first_id = krypton_ui::BrowserAdapter::Identity(*first);
  if (name == "krypton_activate_tab") {
    adapter.Activate(first_id);
    return Done(base::StrCat({"The user sees ", changed, " now."}));
  }
  if (name == "krypton_open_glance") {
    const std::string url(String(arguments, "url"));
    KrMultiPageCommand command{};
    command.struct_size = sizeof(command);
    command.kind = KR_MULTI_PAGE_OPEN_GLANCE;
    command.tab = first_id;
    command.url = Wire(url);
    return adapter.MultiPageCommand(command) == KR_OK
               ? Done("The card is open.")
               : Error("The card didn't open. Show the tab first.");
  }
  if (name == "krypton_create_split") {
    auto* second = targets.size() == 2 ? targets[1].Get() : nullptr;
    if (!second) {
      return Error("A split view takes two tabs.");
    }
    if (krypton_ui::WorkspaceForTab(first->GetContents()) !=
        krypton_ui::WorkspaceForTab(second->GetContents())) {
      return Error("Both tabs have to be in the same Space.");
    }
    return adapter.JoinNativeSplit(
               first_id, krypton_ui::BrowserAdapter::Identity(*second),
               static_cast<KrSplitLayout>(
                   arguments.FindInt("layout").value_or(0)))
               ? Done(base::StrCat({changed, " are side by side."}))
               : Error("These tabs can't be shown side by side.");
  }
  auto* model = browser.GetTabStripModel();
  const auto position = arguments.FindInt("position");
  if (position && *position >= model->count()) {
    return Error(base::StrCat({"The position has to be below ",
                               base::NumberToString(model->count()), "."}));
  }
  if (const auto* entry = folder ? adapter.folders_.Find(folder) : nullptr) {
    space = entry->space;
  }
  for (const auto handle : targets) {
    auto* tab = handle.Get();
    if (!tab || tab->GetBrowserWindowInterface() != &browser) {
      return Error("A tab closed in the meantime.");
    }
    const auto id = krypton_ui::BrowserAdapter::Identity(*tab);
    if (name == "krypton_close_tabs") {
      adapter.CloseTab(id);
    } else if (name == "krypton_move_tabs") {
      if (position || space) {
        adapter.MoveTab(
            id, space ? space : krypton_ui::WorkspaceForTab(tab->GetContents()),
            std::min(position.value_or(model->GetIndexOfTab(tab)),
                     model->count() - 1));
      }
      if (arguments.contains("folder")) {
        adapter.AssignFolder(*tab, folder);
      }
    } else if (name == "krypton_pin_tabs" || name == "krypton_unpin_tabs") {
      adapter.SetTabFlags(id, KR_TAB_PINNED,
                          name == "krypton_pin_tabs" ? KR_TAB_PINNED : 0);
    } else if (name == "krypton_add_essential" ||
               name == "krypton_remove_essential") {
      adapter.SetEssential(*tab, name == "krypton_add_essential");
    } else if (auto* customization = adapter.site_customization();
               customization && name == "krypton_set_tab_icon") {
      customization->SetTabIcon(id, String(arguments, "glyph"));
    } else {
      return Error("This change isn't available right now.");
    }
  }
  return Done(base::StrCat({name == "krypton_close_tabs"  ? "Closed "
                            : name == "krypton_move_tabs" ? "Moved "
                                                          : "Changed ",
                            changed, "."}));
}

}  // namespace krypton_agent
