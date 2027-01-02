#include "chrome/browser/krypton_agent/organization.h"

#include <algorithm>
#include <utility>

#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "chrome/browser/krypton_agent/tab_ids.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/krypton_ui/browser_adapter.h"
#include "chrome/browser/ui/krypton_ui/multi_page_session.h"
#include "chrome/browser/ui/krypton_ui/workspace_session.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"

namespace krypton_agent {
namespace {

constexpr size_t kMaxTabs = 40;

// Why a plan has to leave the tab where it is. Empty when it can change.
std::string_view StaysInPlace(tabs::TabInterface& tab, TabStripModel& model) {
  if (krypton_ui::EssentialForTab(tab.GetContents())) {
    return "is an Essential, which a plan leaves where it is.";
  }
  if (krypton_ui::SplitSessionForTab(tab.GetContents())) {
    return "is side by side with another tab, which a plan leaves as it is.";
  }
  if (model.GetTabGroupForTab(model.GetIndexOfTab(&tab))) {
    return "belongs to a group, which a plan leaves as it is.";
  }
  return {};
}

}  // namespace

Organization::Result Organization::ApplyPlan(
    const base::ListValue& plan,
    BrowserWindowInterface& browser,
    krypton_ui::BrowserAdapter& adapter) {
  std::vector<TabState> original;
  std::vector<TabState> desired;
  auto* model = browser.GetTabStripModel();
  if (model->closing_all()) {
    return {.text = "The window is closing.", .error = true};
  }

  for (const auto& entry : plan) {
    const auto& step = entry.GetDict();
    const auto& action = *step.FindString("do");
    const auto* space_id = step.FindString("space");
    const auto* folder_id = step.FindString("folder");
    const auto space = ids_->FindCatalog(
        TabIds::Kind::kSpace, space_id ? std::string_view(*space_id) : "");
    const auto folder = ids_->FindCatalog(
        TabIds::Kind::kFolder, folder_id ? std::string_view(*folder_id) : "");
    const auto* target_folder =
        folder && *folder ? adapter.folders_.Find(*folder) : nullptr;
    if (!space || !folder || (*space && !adapter.HostsSpace(*space)) ||
        (*folder && !target_folder) ||
        (target_folder && *space && target_folder->space != *space)) {
      return {.text =
                  "Unknown Space or folder in the plan. Use IDs from "
                  "krypton_list_tabs. A folder decides its Space itself.",
              .error = true};
    }

    for (const auto& id : *step.FindList("tabs")) {
      auto* tab = FindTab(id.GetString(), browser);
      if (!tab) {
        return {.text = base::StrCat({"There is no tab ", id.GetString(),
                                      " in this window. krypton_list_tabs has "
                                      "the IDs."}),
                .error = true};
      }
      // A later step goes on from where an earlier one left the tab.
      auto known = std::ranges::find(desired, tab->GetHandle(), &TabState::tab);
      if (known == desired.end()) {
        if (original.size() == kMaxTabs) {
          return {.text = "One plan can change up to 40 tabs. Split it up.",
                  .error = true};
        }
        if (const auto reason = StaysInPlace(*tab, *model); !reason.empty()) {
          return {.text = base::StrCat({id.GetString(), " ", reason}),
                  .error = true};
        }
        auto* contents = tab->GetContents();
        const TabState state{.tab = tab->GetHandle(),
                             .position = model->GetIndexOfTab(tab),
                             .space = krypton_ui::WorkspaceForTab(contents),
                             .folder = krypton_ui::FolderForTab(contents),
                             .pinned = tab->IsPinned()};
        if (state.position < 0 || !adapter.HostsSpace(state.space) ||
            (state.folder && !adapter.folders_.Find(state.folder))) {
          return {.text = base::StrCat({id.GetString(), " can't be moved."}),
                  .error = true};
        }
        original.push_back(state);
        desired.push_back(state);
        known = std::prev(desired.end());
      }
      const TabState before = *known;
      auto& after = *known;
      if (action == "move") {
        if (target_folder) {
          after.space = target_folder->space;
        } else if (*space) {
          after.space = *space;
        }
        if (step.contains("folder") || after.space != before.space) {
          after.folder = *folder;
        }
        after.pinned |= after.folder != 0;
        if (after.space != before.space && tab->IsActivated()) {
          return {.text = base::StrCat(
                      {id.GetString(),
                       " is on screen. Bring another tab to the front with "
                       "krypton_activate_tab before you move this one to "
                       "another Space."}),
                  .error = true};
        }
      } else {
        after.pinned = action == "pin";
        if (!after.pinned && after.folder) {
          return {.text = base::StrCat({id.GetString(),
                                        " is in a folder. Move it out before "
                                        "you unpin it."}),
                  .error = true};
        }
      }
    }
  }
  const auto apply = [&](const TabState& state) {
    auto* tab = state.tab.Get();
    if (!tab || tab->GetBrowserWindowInterface() != &browser ||
        !tab->GetContents()) {
      return false;
    }
    auto* contents = tab->GetContents();
    if (krypton_ui::WorkspaceForTab(contents) != state.space) {
      adapter.AssignWorkspace(*tab, state.space);
    }
    if (krypton_ui::FolderForTab(contents) != state.folder) {
      adapter.AssignFolder(*tab, state.folder);
    }
    if (tab->IsPinned() != state.pinned) {
      model->SetTabPinned(model->GetIndexOfTab(tab), state.pinned);
    }
    adapter.PublishTab(*tab);
    return krypton_ui::WorkspaceForTab(contents) == state.space &&
           krypton_ui::FolderForTab(contents) == state.folder &&
           tab->IsPinned() == state.pinned;
  };

  size_t applied = 0;
  for (const auto& item : desired) {
    ++applied;
    if (!apply(item)) {
      bool restored = true;
      for (size_t i = applied; i > 0; --i) {
        restored &= apply(original[i - 1]);
      }
      return {
          .text = restored
                      ? "The browser refused a change, so nothing changed."
                      : "A tab changed while the plan ran. List the tabs to "
                        "see where they are.",
          .error = true};
    }
  }
  return {.text =
              base::StrCat({"Done. Changed ",
                            base::NumberToString(desired.size()), " tabs."})};
}

}  // namespace krypton_agent
