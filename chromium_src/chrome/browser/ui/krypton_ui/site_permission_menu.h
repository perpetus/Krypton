// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.
#ifndef CHROME_BROWSER_UI_KRYPTON_UI_SITE_PERMISSION_MENU_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_SITE_PERMISSION_MENU_H_

#include <memory>
#include <string_view>

class BrowserWindowInterface;
namespace tabs {
class TabInterface;
}
namespace ui {
class MenuModel;
}

namespace krypton_ui {
// The page's permissions, one submenu each, whose only item is the switch.
// Null for pages that have none, such as the browser's own.
std::unique_ptr<ui::MenuModel> CreateSitePermissionMenu(
    BrowserWindowInterface& browser,
    tabs::TabInterface& tab);
std::string_view SitePermissionGlyph(int command);
}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_SITE_PERMISSION_MENU_H_
