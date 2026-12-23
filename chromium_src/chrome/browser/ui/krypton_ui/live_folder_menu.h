// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.
#ifndef CHROME_BROWSER_UI_KRYPTON_UI_LIVE_FOLDER_MENU_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_LIVE_FOLDER_MENU_H_

#include <cstdint>
#include <string_view>

#include "ui/menus/simple_menu_model.h"

namespace krypton_ui {

// The rows of the Live Folder submenu. KryptonUI picks their icons by these
// ids, so the values stay fixed.
enum LiveFolderCommand : int {
  kLiveFolderMenu = 0x6c300000,
  kLiveFolderPulls,
  kLiveFolderIssues,
  kLiveFolderFeed,
};

bool IsLiveFolderCommand(int command);
// The KrLiveFolderKind a row creates. NONE for the submenu row.
uint32_t LiveFolderCommandKind(int command);
std::string_view LiveFolderCommandGlyph(int command);

// The submenu that follows New folder in the sidebar and Create menus. The
// delegate answers which sources are available and creates the folder.
class LiveFolderMenu {
 public:
  explicit LiveFolderMenu(ui::SimpleMenuModel::Delegate* delegate);
  LiveFolderMenu(const LiveFolderMenu&) = delete;
  LiveFolderMenu& operator=(const LiveFolderMenu&) = delete;
  ~LiveFolderMenu();

  // Adds the submenu as the next row of `model`, which must not outlive this.
  void AddTo(ui::SimpleMenuModel& model);

 private:
  ui::SimpleMenuModel menu_;
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_LIVE_FOLDER_MENU_H_
