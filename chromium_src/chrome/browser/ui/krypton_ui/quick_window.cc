// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.
#include "chrome/browser/ui/krypton_ui/quick_window.h"

#include <utility>

#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_init_state.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/browser_window/public/create_browser_window.h"
#include "chrome/browser/ui/krypton_ui/browser_adapter.h"
#include "chrome/browser/ui/krypton_ui/layout_prefs.h"
#include "chrome/browser/ui/krypton_ui/workspace_session.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "components/tabs/public/tab_interface.h"
#include "ui/display/display.h"
#include "ui/display/screen.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/size.h"
#include "url/gurl.h"

namespace krypton_ui {
namespace {
constexpr char kQuickWindowAppName[] = "krypton-quick-window";

BrowserWindowInterface* FindMainWindow(Profile& profile) {
  BrowserWindowInterface* target = nullptr;
  ForEachCurrentBrowserWindowInterfaceOrderedByActivation(
      [&](BrowserWindowInterface* browser) {
        if (browser->GetType() != BrowserWindowInterface::Type::TYPE_NORMAL ||
            browser->GetProfile() != &profile || browser->IsDeleteScheduled()) {
          return true;
        }
        if (auto* view = BrowserView::GetBrowserViewForBrowser(browser);
            view && view->krypton_ui() && view->krypton_ui()->presented() &&
            view->krypton_ui()->browser_initialized() &&
            browser->GetWindow()->IsVisible()) {
          target = browser;
          return false;
        }
        return true;
      });
  return target;
}
}  // namespace

bool IsQuickWindow(const BrowserWindowInterface& browser) {
  if (browser.GetType() != BrowserWindowInterface::Type::TYPE_POPUP) {
    return false;
  }
  const auto* state = BrowserInitState::From(&browser);
  return state && state->create_params().app_name == kQuickWindowAppName;
}

bool OpensExternalLinksInQuickWindow(Profile& profile) {
  return profile.IsRegularProfile() &&
         !(ReadLayoutPrefs(*profile.GetPrefs()).flags &
           KR_LAYOUT_EXTERNAL_LINKS_IN_MAIN);
}

bool OpenQuickWindow(Profile& profile, const GURL& url) {
  if (!profile.IsRegularProfile() ||
      (!url.is_empty() && !url.SchemeIsHTTPOrHTTPS())) {
    return false;
  }
  BrowserWindowCreateParams params(BrowserWindowInterface::Type::TYPE_POPUP,
                                   profile, /*from_user_gesture=*/true);
  params.app_name = kQuickWindowAppName;
  params.omit_from_session_restore = true;
  params.should_trigger_session_restore = false;
  if (auto* screen = display::Screen::Get()) {
    params.initial_bounds =
        screen->GetDisplayNearestPoint(screen->GetCursorScreenPoint())
            .work_area();
    params.initial_bounds.ClampToCenteredSize(gfx::Size(840, 640));
    params.initial_origin_specified =
        BrowserWindowCreateParams::ValueSpecified::kSpecified;
  }
  auto* browser = CreateBrowserWindow(std::move(params));
  if (!browser) {
    return false;
  }
  chrome::AddTabAt(browser, url, /*index=*/0, /*foreground=*/true);
  browser->GetWindow()->Show();
  if (url.is_empty()) {
    chrome::ExecuteCommand(browser, IDC_FOCUS_LOCATION);
  }
  return true;
}

void BrowserAdapter::PromoteQuickWindow() {
  if (!IsQuickWindow(*browser_)) {
    return;
  }
  auto* tab = browser_->GetActiveTabInterface();
  if (!tab) {
    return;
  }
  auto& profile = *browser_->GetProfile();
  auto* destination = FindMainWindow(profile);
  if (!destination) {
    BrowserWindowCreateParams params(profile, /*from_user_gesture=*/true);
    params.should_trigger_session_restore = false;
    destination = CreateBrowserWindow(std::move(params));
  }
  auto* view = destination ? BrowserView::GetBrowserViewForBrowser(destination)
                           : nullptr;
  auto* target = view ? view->krypton_ui() : nullptr;
  if (!target || target->closed_) {
    return;
  }
  auto* from = browser_->GetTabStripModel();
  auto* to = destination->GetTabStripModel();
  auto* contents = tab->GetContents();
  const int index = from->GetIndexOfTab(tab);
  if (index == TabStripModel::kNoTab) {
    return;
  }
  auto detached = from->DetachTabAtForInsertion(index);
  SetWorkspaceForTab(contents, target->active_space_);
  SetWorkspaceCatalogForTab(contents, target->CatalogKey());
  SetFolderForTab(contents, 0);
  to->InsertDetachedTabAt(to->count(), std::move(detached),
                          AddTabTypes::ADD_ACTIVE);
  destination->GetWindow()->Show();
}
}  // namespace krypton_ui
