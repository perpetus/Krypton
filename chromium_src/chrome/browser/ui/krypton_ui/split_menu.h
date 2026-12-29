// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_SPLIT_MENU_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_SPLIT_MENU_H_

#include <array>

#include "base/functional/callback.h"
#include "krypton_ui/abi/multi_page.h"
#include "ui/menus/simple_menu_model.h"

namespace krypton_ui {

struct SplitMenuCommand {
  enum class Kind {
    kCopyLink,
    kFullAddress,
    kMove,
    kAdd,
    kSeparate,
    kStack,
    kLayouts,
    kUnsplit,
  };
  Kind kind = Kind::kLayouts;
  KrSplitSide side = KR_SPLIT_SIDE_CENTER;
};

// What the user can do with one page of a split. The menu opens from the
// page's bar.
class SplitMenuModel final : public ui::SimpleMenuModel,
                             public ui::SimpleMenuModel::Delegate {
 public:
  // The sides follow each other in the order of KrSplitSide.
  enum Command : int {
    kCopyLink = 0x6d110000,
    kFullAddress,
    kMoveStart,
    kMoveEnd,
    kMoveUp,
    kMoveDown,
    kAddMenu,
    kAddStart,
    kAddEnd,
    kAddAbove,
    kAddBelow,
    kSeparate,
    kStack,
    kLayouts,
    kUnsplit,
  };

  struct State {
    // Whether the page has a neighbour on each side, by KrSplitSide.
    std::array<bool, 4> neighbors{};
    bool can_add = false;
    // A pair of pages can turn from side by side to stacked and back.
    bool pair = false;
    bool stacked = false;
    bool can_copy_link = false;
    bool full_address = false;
  };

  SplitMenuModel(const State& state,
                 base::RepeatingCallback<void(const SplitMenuCommand&)> run);
  ~SplitMenuModel() override;

  // ui::SimpleMenuModel::Delegate:
  bool IsCommandIdEnabled(int command) const override;
  bool IsCommandIdChecked(int command) const override;
  void ExecuteCommand(int command, int event_flags) override;

 private:
  const State state_;
  const base::RepeatingCallback<void(const SplitMenuCommand&)> run_;
  ui::SimpleMenuModel add_{this};
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_SPLIT_MENU_H_
