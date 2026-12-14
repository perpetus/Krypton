// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.
#ifndef CHROME_BROWSER_UI_KRYPTON_UI_CONTAINER_OPEN_MENU_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_CONTAINER_OPEN_MENU_H_

#include <memory>

#include "base/containers/span.h"
#include "base/functional/callback_forward.h"

class BrowserWindowInterface;
namespace content {
struct OpenURLParams;
class WebContents;
}  // namespace content
namespace ui {
class SimpleMenuModel;
}  // namespace ui

namespace krypton_ui {

bool ManageContainerSettings(BrowserWindowInterface& browser, bool open);

// Owns the submenu for one context-menu request.
class ContainerOpenMenu {
 public:
  static std::unique_ptr<ContainerOpenMenu> ForTabs(
      BrowserWindowInterface& browser,
      base::span<content::WebContents* const> tabs,
      float scale);
  static std::unique_ptr<ContainerOpenMenu> ForLink(
      BrowserWindowInterface& browser,
      content::OpenURLParams params,
      content::WebContents* source,
      float scale,
      base::RepeatingCallback<bool()> can_open);

  virtual ~ContainerOpenMenu() = default;
  virtual ui::SimpleMenuModel* model() = 0;
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_CONTAINER_OPEN_MENU_H_
