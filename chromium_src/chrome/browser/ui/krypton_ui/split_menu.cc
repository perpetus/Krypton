// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/split_menu.h"

#include <utility>

namespace krypton_ui {
namespace {

using Model = SplitMenuModel;

SplitMenuCommand Read(int command) {
  using Kind = SplitMenuCommand::Kind;
  if (command >= Model::kMoveStart && command <= Model::kMoveDown) {
    return {Kind::kMove, static_cast<KrSplitSide>(command - Model::kMoveStart)};
  }
  if (command >= Model::kAddStart && command <= Model::kAddBelow) {
    return {Kind::kAdd, static_cast<KrSplitSide>(command - Model::kAddStart)};
  }
  switch (command) {
    case Model::kCopyLink:
      return {Kind::kCopyLink};
    case Model::kFullAddress:
      return {Kind::kFullAddress};
    case Model::kSeparate:
      return {Kind::kSeparate};
    case Model::kStack:
      return {Kind::kStack};
    case Model::kUnsplit:
      return {Kind::kUnsplit};
    default:
      return {Kind::kLayouts};
  }
}

}  // namespace

SplitMenuModel::SplitMenuModel(
    const State& state,
    base::RepeatingCallback<void(const SplitMenuCommand&)> run)
    : ui::SimpleMenuModel(this), state_(state), run_(std::move(run)) {
  AddItem(kCopyLink, u"Copy link");
  AddCheckItem(kFullAddress, u"Show full address");
  AddSeparator(ui::NORMAL_SEPARATOR);
  // Only the moves that this page can make.
  if (state_.neighbors[KR_SPLIT_SIDE_START]) {
    AddItem(kMoveStart, u"Move left");
  }
  if (state_.neighbors[KR_SPLIT_SIDE_END]) {
    AddItem(kMoveEnd, u"Move right");
  }
  if (state_.neighbors[KR_SPLIT_SIDE_TOP]) {
    AddItem(kMoveUp, u"Move up");
  }
  if (state_.neighbors[KR_SPLIT_SIDE_BOTTOM]) {
    AddItem(kMoveDown, u"Move down");
  }
  if (state_.pair) {
    AddItem(kStack, state_.stacked ? u"Place side by side" : u"Stack pages");
  }
  AddItem(kLayouts, u"Snap layouts\u2026");
  add_.AddItem(kAddStart, u"On the left");
  add_.AddItem(kAddEnd, u"On the right");
  add_.AddItem(kAddAbove, u"Above");
  add_.AddItem(kAddBelow, u"Below");
  AddSubMenu(kAddMenu, u"Add a page", &add_);
  AddSeparator(ui::NORMAL_SEPARATOR);
  AddItem(kSeparate, u"Remove from split");
  AddItem(kUnsplit, u"Unsplit all pages");
}

SplitMenuModel::~SplitMenuModel() = default;

bool SplitMenuModel::IsCommandIdEnabled(int command) const {
  if (command == kCopyLink) {
    return state_.can_copy_link;
  }
  return command < kAddMenu || command > kAddBelow || state_.can_add;
}

bool SplitMenuModel::IsCommandIdChecked(int command) const {
  return command == kFullAddress && state_.full_address;
}

void SplitMenuModel::ExecuteCommand(int command, int event_flags) {
  if (command != kAddMenu && IsCommandIdEnabled(command)) {
    run_.Run(Read(command));
  }
}

}  // namespace krypton_ui
