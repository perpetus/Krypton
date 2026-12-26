// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.
#include "chrome/browser/ui/krypton_ui/new_tab_position.h"

#include <cstdint>

#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/krypton_ui/browser_adapter.h"
#include "chrome/browser/ui/krypton_ui/include/krypton_ui/abi.h"
#include "chrome/browser/ui/krypton_ui/quick_window.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_service.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"

namespace krypton_ui {
namespace {

constexpr uint32_t kHorizontalTabs =
    KR_LAYOUT_TABS_CLASSIC | KR_LAYOUT_TABS_COMPACT | KR_LAYOUT_TABS_DYNAMIC;

// New tabs, addresses, links from other apps and the browser's own pages.
// Page links stay beside their page, and bookmarks keep their order.
bool OpensWithoutPage(const NavigateParams& params) {
  if (params.opener) {
    return false;
  }
  switch (params.disposition) {
    case WindowOpenDisposition::kSingletonTab:
      return true;
    case WindowOpenDisposition::kNewForegroundTab:
      if (ui::PageTransitionCoreTypeIs(params.transition,
                                       ui::PAGE_TRANSITION_AUTO_TOPLEVEL)) {
        return true;
      }
      [[fallthrough]];
    case WindowOpenDisposition::kNewBackgroundTab:
      return (params.transition & ui::PAGE_TRANSITION_FROM_ADDRESS_BAR) ||
             (ui::PageTransitionCoreTypeIs(params.transition,
                                           ui::PAGE_TRANSITION_TYPED) &&
              params.url == chrome::GetNewTabURL(params.browser));
    default:
      return false;
  }
}

}  // namespace

std::optional<int> GetNewTabIndex(const NavigateParams& params) {
  if (!params.browser || params.tabstrip_index != -1 ||
      (params.tabstrip_add_types & AddTabTypes::ADD_PINNED) ||
      !OpensWithoutPage(params) || IsQuickWindow(*params.browser)) {
    return std::nullopt;
  }
  const auto* view = BrowserView::GetBrowserViewForBrowser(params.browser);
  const auto* owner = view ? view->krypton_ui() : nullptr;
  if (!owner || owner->placing_new_tab() ||
      (owner->LinkLayoutFlags() &
       (kHorizontalTabs | KR_LAYOUT_NEW_TABS_AT_END)) ||
      params.browser->GetProfile()->GetPrefs()->GetBoolean(
          prefs::kNewTabNextToActive)) {
    return std::nullopt;
  }
  const auto* model = params.browser->GetTabStripModel();
  const int index = model->IndexOfFirstNonPinnedTab();
  // With no other ordinary tab, the top is also the end.
  return index < model->count() ? std::make_optional(index) : std::nullopt;
}

}  // namespace krypton_ui
