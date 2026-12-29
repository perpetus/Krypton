// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

// What the controls around the pages of a split do.

#include <algorithm>
#include <memory>
#include <optional>
#include <span>
#include <utility>

#include "base/auto_reset.h"
#include "base/functional/bind.h"
#include "base/task/single_thread_task_runner.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/krypton_ui/browser_adapter.h"
#include "chrome/browser/ui/krypton_ui/layout_prefs.h"
#include "chrome/browser/ui/krypton_ui/multi_page_controller.h"
#include "chrome/browser/ui/krypton_ui/split_chrome.h"
#include "chrome/browser/ui/krypton_ui/split_menu.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "krypton_ui/abi.h"
#include "ui/base/window_open_disposition.h"
#include "ui/base/window_open_disposition_utils.h"
#include "ui/events/event_constants.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"

namespace krypton_ui {

void MultiPageController::SelectSplitPage(KrTabId tab) {
  if (auto* page = Tab(tab)) {
    Focus(page->GetContents());
  }
}

void MultiPageController::RunSplitAction(KrTabId tab,
                                         SplitAction action,
                                         const gfx::Rect& anchor,
                                         int event_flags) {
  if (!Describe(tab)) {
    return;
  }
  if (action == SplitAction::kRemove || action == SplitAction::kExpand) {
    RemoveFromSplit(tab, action == SplitAction::kExpand);
    return;
  }
  const auto weak = weak_factory_.GetWeakPtr();
  SelectSplitPage(tab);
  auto* page = weak ? Tab(tab) : nullptr;
  // A page can refuse to lose the focus, for example with a prompt.
  if (!page || !page->IsActivated()) {
    return;
  }
  auto* browser = &*owner_->browser_;
  switch (action) {
    case SplitAction::kBack:
      chrome::GoBack(browser, ui::DispositionFromEventFlags(event_flags));
      return;
    case SplitAction::kForward:
      chrome::GoForward(browser, ui::DispositionFromEventFlags(event_flags));
      return;
    case SplitAction::kReload:
      if (page->GetContents()->ShouldShowLoadingUI()) {
        chrome::Stop(browser);
      } else if (event_flags & ui::EF_SHIFT_DOWN) {
        chrome::ReloadBypassingCache(browser,
                                     WindowOpenDisposition::kCurrentTab);
      } else {
        chrome::Reload(browser, WindowOpenDisposition::kCurrentTab);
      }
      return;
    case SplitAction::kCopyLink:
      owner_->CopyCurrentLink();
      return;
    case SplitAction::kSiteSettings:
      std::ignore = owner_->ShowPageInfo(page, anchor);
      return;
    case SplitAction::kLayout:
      std::ignore = owner_->ShowSplitOptions(tab, anchor);
      return;
    case SplitAction::kAdd: {
      // A tall page has more room below it.
      const auto slot = SlotFor(tab);
      const auto bounds = slot ? surface_bounds_[*slot] : gfx::Rect();
      AddPageBeside(tab, bounds.height() > bounds.width() ? KR_SPLIT_SIDE_BOTTOM
                                                          : KR_SPLIT_SIDE_END);
      return;
    }
    case SplitAction::kContextMenu:
      OpenSplitMenu(tab, anchor.origin());
      return;
    case SplitAction::kRemove:
    case SplitAction::kExpand:
      return;
  }
}

void MultiPageController::EditSplitAddress(KrTabId tab, const gfx::Rect& bar) {
  const auto weak = weak_factory_.GetWeakPtr();
  SelectSplitPage(tab);
  if (!weak) {
    return;
  }
  // Selecting a page can send the module messages that close the field.
  (void)owner_->session_.Defer(base::BindOnce(
      [](base::WeakPtr<MultiPageController> self, KrTabId tab, gfx::Rect bar) {
        auto* page = self ? self->Tab(tab) : nullptr;
        if (page && page->IsActivated()) {
          self->owner_->EditAddressOver(bar);
        }
      },
      weak, tab, bar));
}

void MultiPageController::MoveSplitWindow(const gfx::Point& point) {
  // Moving a window runs a loop of its own, which must not start inside the
  // bar's own event.
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(
                     [](base::WeakPtr<views::Widget> widget, gfx::Point point) {
                       if (!widget) {
                         return;
                       }
                       const auto offset =
                           point - widget->GetWindowBoundsInScreen().origin();
                       widget->ReleaseCapture();
                       // The widget may be gone when this returns.
                       (void)widget->RunMoveLoop(
                           offset, views::Widget::MoveLoopSource::kMouse,
                           views::Widget::MoveLoopEscapeBehavior::kDontHide);
                     },
                     owner_->FrameWidget()->GetWeakPtr(), point));
}

void MultiPageController::RemoveFromSplit(KrTabId tab, bool alone) {
  const auto info = Describe(tab);
  auto* page = Tab(tab);
  if (!info || !page) {
    return;
  }
  const auto weak = weak_factory_.GetWeakPtr();
  if (!alone && page->IsActivated()) {
    // The split stays on screen, so one of its other pages takes over.
    const auto& members = groups_.at(info->id).members;
    owner_->Activate(members[info->index + 1 < info->count ? info->index + 1
                                                           : info->index - 1]
                         .tab);
    if (!weak || page != Tab(tab) || page->IsActivated()) {
      return;
    }
  }
  if (DetachMember(tab) && alone) {
    owner_->Activate(tab);
  }
}

void MultiPageController::AddPageBeside(KrTabId tab, KrSplitSide side) {
  const auto* group = GroupFor(tab);
  auto* page = Tab(tab);
  if (!group || !page || group->count >= 4) {
    return;
  }
  auto* model = owner_->browser_->GetTabStripModel();
  const auto weak = weak_factory_.GetWeakPtr();
  const int index = model->GetIndexOfTab(page) + 1;
  const int count = model->count();
  {
    // It opens in the background: a selected tab outside the split would hide
    // the pages for a moment.
    const base::AutoReset<KrSpaceId> space(&owner_->new_tab_space_,
                                           group->space);
    chrome::AddTabAt(&*owner_->browser_, GURL(), page->IsPinned() ? -1 : index,
                     false);
  }
  if (!weak || model->count() != count + 1) {
    return;
  }
  auto* added = model->GetTabAtIndex(page->IsPinned() ? count : index);
  const auto id = BrowserAdapter::Identity(*added);
  group = GroupFor(tab);
  if (!group || membership_.contains(id)) {
    return;
  }
  if (page->IsPinned()) {
    if (JoinSplit(tab, id, KR_SPLIT_COLUMNS) != KR_OK) {
      return;
    }
  } else {
    auto edit = PlaceEdit(*group, id, {tab, side});
    if (!placement_) {
      edit.kind = KR_SPLIT_INSERT;
      edit.index = group->count;
    }
    if (EditGroup(group->id, edit) != KR_OK) {
      return;
    }
  }
  owner_->Activate(id);
  if (!weak) {
    return;
  }
  // The new page has its bar after the next layout.
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](base::WeakPtr<MultiPageController> self, KrTabId tab) {
            if (!self || !self->view_->GetWidget()) {
              return;
            }
            self->view_->GetWidget()->LayoutRootViewIfNecessary();
            const auto slot = self ? self->SlotFor(tab) : std::nullopt;
            if (slot && self->split_chrome_) {
              self->EditSplitAddress(
                  tab, self->split_chrome_->BarBoundsInScreen(*slot));
            }
          },
          weak, id));
}

KrTabId MultiPageController::Neighbor(KrTabId tab, KrSplitSide side) const {
  const auto slots = VisibleSlots();
  const auto from = std::ranges::find(slots, tab, &SplitSlot::tab);
  if (from == slots.end()) {
    return 0;
  }
  const bool vertical =
      side == KR_SPLIT_SIDE_TOP || side == KR_SPLIT_SIDE_BOTTOM;
  const bool before = side == KR_SPLIT_SIDE_START || side == KR_SPLIT_SIDE_TOP;
  KrTabId nearest = 0;
  int shared = 0;
  int distance = 0;
  for (const auto& slot : slots) {
    const auto& a = from->bounds;
    const auto& b = slot.bounds;
    const int gap = vertical
                        ? (before ? a.y() - b.bottom() : b.y() - a.bottom())
                        : (before ? a.x() - b.right() : b.x() - a.right());
    const int edge =
        vertical ? std::min(a.right(), b.right()) - std::max(a.x(), b.x())
                 : std::min(a.bottom(), b.bottom()) - std::max(a.y(), b.y());
    if (slot.tab == tab || gap < 0 || edge <= 0) {
      continue;
    }
    // The nearest page, and of those the one with the longest common edge.
    if (!nearest || gap < distance || (gap == distance && edge > shared)) {
      nearest = slot.tab;
      distance = gap;
      shared = edge;
    }
  }
  return nearest;
}

void MultiPageController::OpenSplitMenu(KrTabId tab, gfx::Point point) {
  const auto info = Describe(tab);
  auto* page = Tab(tab);
  if (!info || !page) {
    return;
  }
  SplitMenuModel::State state;
  for (const auto side : {KR_SPLIT_SIDE_START, KR_SPLIT_SIDE_END,
                          KR_SPLIT_SIDE_TOP, KR_SPLIT_SIDE_BOTTOM}) {
    state.neighbors[side] = Neighbor(tab, side) != 0;
  }
  state.can_add = info->count < 4;
  state.pair = info->count == 2;
  state.stacked = state.neighbors[KR_SPLIT_SIDE_TOP] ||
                  state.neighbors[KR_SPLIT_SIDE_BOTTOM];
  state.can_copy_link =
      page->GetContents()->GetVisibleURL().SchemeIsHTTPOrHTTPS();
  state.full_address = owner_->WindowPrefs().GetBoolean(kSplitFullAddressPref);
  // The lease ends the menu that the old model belongs to.
  split_menu_lease_.RunAndReset();
  split_menu_ = std::make_unique<SplitMenuModel>(
      state, base::BindRepeating(&MultiPageController::RunSplitMenu,
                                 weak_factory_.GetWeakPtr(), tab));
  split_menu_lease_ = owner_->RequestPageMenu(*split_menu_, point);
}

void MultiPageController::RunSplitMenu(KrTabId tab,
                                       const SplitMenuCommand& command) {
  using Kind = SplitMenuCommand::Kind;
  const auto* group = GroupFor(tab);
  if (!group) {
    return;
  }
  const auto edit = [&](KrSplitEditKind kind, KrSplitLayout layout) {
    return KrSplitEdit{sizeof(KrSplitEdit), kind, group->revision, tab,
                       group->space,        0,    layout,          0.5f};
  };
  switch (command.kind) {
    case Kind::kCopyLink:
      owner_->CopyCurrentLink();
      return;
    case Kind::kFullAddress: {
      auto& prefs = owner_->WindowPrefs();
      const bool full = !prefs.GetBoolean(kSplitFullAddressPref);
      prefs.SetBoolean(kSplitFullAddressPref, full);
      EnsureSplitChrome().SetFullAddress(full);
      return;
    }
    case Kind::kMove:
      if (const auto target = Neighbor(tab, command.side)) {
        (void)EditGroup(group->id,
                        PlaceEdit(*group, tab, {target, KR_SPLIT_SIDE_CENTER}));
      }
      return;
    case Kind::kAdd:
      AddPageBeside(tab, command.side);
      return;
    case Kind::kSeparate:
      RemoveFromSplit(tab, false);
      return;
    case Kind::kStack: {
      const bool stacked = Neighbor(tab, KR_SPLIT_SIDE_TOP) ||
                           Neighbor(tab, KR_SPLIT_SIDE_BOTTOM);
      (void)EditGroup(group->id,
                      edit(KR_SPLIT_SET_LAYOUT,
                           stacked ? KR_SPLIT_COLUMNS : KR_SPLIT_ROWS));
      return;
    }
    case Kind::kLayouts:
      std::ignore = owner_->ShowSplitOptions(tab);
      return;
    case Kind::kUnsplit:
      (void)EditGroup(group->id, edit(KR_SPLIT_UNSPLIT, group->layout));
      return;
  }
}

}  // namespace krypton_ui
