// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.
#include "chrome/browser/ui/krypton_ui/live_folder_menu.h"

#include "krypton_ui/abi.h"

namespace krypton_ui {

bool IsLiveFolderCommand(int command) {
  return command >= kLiveFolderMenu && command <= kLiveFolderFeed;
}

uint32_t LiveFolderCommandKind(int command) {
  switch (command) {
    case kLiveFolderPulls:
      return KR_LIVE_FOLDER_GITHUB_PULLS;
    case kLiveFolderIssues:
      return KR_LIVE_FOLDER_GITHUB_ISSUES;
    case kLiveFolderFeed:
      return KR_LIVE_FOLDER_RSS;
    default:
      return KR_LIVE_FOLDER_NONE;
  }
}

std::string_view LiveFolderCommandGlyph(int command) {
  switch (command) {
    case kLiveFolderMenu:
      return "\uE8F4";
    case kLiveFolderPulls:
    case kLiveFolderIssues:
      return "\uE943";
    case kLiveFolderFeed:
      return "\uEC05";
    default:
      return {};
  }
}

LiveFolderMenu::LiveFolderMenu(ui::SimpleMenuModel::Delegate* delegate)
    : menu_(delegate) {
  menu_.AddItem(kLiveFolderPulls, u"Pull Requests");
  menu_.AddItem(kLiveFolderIssues, u"Issues");
  menu_.AddItem(kLiveFolderFeed, u"RSS Feed");
}

LiveFolderMenu::~LiveFolderMenu() = default;

void LiveFolderMenu::AddTo(ui::SimpleMenuModel& model) {
  model.AddSubMenu(kLiveFolderMenu, u"Live Folder", &menu_);
}

}  // namespace krypton_ui
