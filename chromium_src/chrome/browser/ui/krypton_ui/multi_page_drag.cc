// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

// How the user moves pages: a page to another place in its split, and a tab
// from the module's chrome to a side of the pages. The pages themselves show
// what a drop would do.

#include <algorithm>
#include <array>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "base/check.h"
#include "base/functional/bind.h"
#include "base/i18n/rtl.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/krypton_ui/browser_adapter.h"
#include "chrome/browser/ui/krypton_ui/multi_page_controller.h"
#include "chrome/browser/ui/krypton_ui/multi_page_session.h"
#include "chrome/browser/ui/krypton_ui/split_chrome.h"
#include "chrome/browser/ui/krypton_ui/split_drag.h"
#include "chrome/browser/ui/krypton_ui/workspace_session.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/contents_container_view.h"
#include "chrome/browser/ui/views/frame/contents_web_view.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "krypton_ui/abi.h"
#include "ui/compositor/layer.h"
#include "ui/gfx/geometry/rect_conversions.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/views/view.h"

namespace krypton_ui {
namespace {

bool IsSavedTab(const tabs::TabInterface& tab) {
  return tab.IsPinned() || EssentialForTab(tab.GetContents());
}

// Whether a page on `side` comes before the ones that it joins.
bool ComesFirst(KrSplitSide side) {
  return side == KR_SPLIT_SIDE_START || side == KR_SPLIT_SIDE_TOP;
}

KrSplitLayout PairLayout(KrSplitSide side) {
  return side == KR_SPLIT_SIDE_TOP || side == KR_SPLIT_SIDE_BOTTOM
             ? KR_SPLIT_ROWS
             : KR_SPLIT_COLUMNS;
}

std::array<KrTabId, 2> Pair(KrTabId page, KrTabId joining, KrSplitSide side) {
  return ComesFirst(side) ? std::array{joining, page}
                          : std::array{page, joining};
}

}  // namespace

// The user moves a page of the split.

bool MultiPageController::BeginSplitDrag(KrTabId tab, const gfx::Point& point) {
  const auto weak = weak_factory_.GetWeakPtr();
  SelectSplitPage(tab);
  if (!weak) {
    return false;
  }
  ClearDrag();
  const auto info = Describe(tab);
  auto* page = Tab(tab);
  if (!info || !page || !visible_ || visible_->id != info->id ||
      glance_.phase != KR_GLANCE_CLOSED || IsPageFullscreen()) {
    return false;
  }
  PageDrag drag{.tab = tab, .group = info->id, .revision = info->revision};
  drag.slots = VisibleSlots();
  if (drag.slots.size() != info->count) {
    return false;
  }
  for (const auto& slot : drag.slots) {
    drag.area.Union(slot.bounds);
  }
  drag.shown = true;
  drag_ = std::move(drag);
  split_chrome_->BeginDrag(*page->GetContents(), true);
  // An empty place stands for the page. The picture at the pointer is its page.
  if (const auto slot = SlotFor(tab)) {
    containers_[*slot]->layer()->SetOpacity(0);
    split_chrome_->SetMoving(*slot, true);
  }
  UpdateSplitDrag(point);
  ScheduleLayout();
  return true;
}

void MultiPageController::UpdateSplitDrag(const gfx::Point& screen) {
  if (!drag_ || drag_->joins) {
    return;
  }
  auto point = screen;
  views::View::ConvertPointFromScreen(view_, &point);
  split_chrome_->MoveDrag(point);
  if (const auto hover =
          SplitHoverAt(drag_->slots, drag_->tab, point, base::i18n::IsRTL())) {
    SetDragPlace(hover->place);
  } else if (!drag_->area.Contains(point)) {
    SetDragPlace(std::nullopt);
  }
  // The gap between two pages keeps the place that the pointer comes from.
}

void MultiPageController::EndSplitDrag(bool drop) {
  if (!drag_ || drag_->joins) {
    return;
  }
  const auto tab = drag_->tab;
  const auto place = drop ? drag_->place : std::nullopt;
  const auto* group = GroupFor(tab);
  if (!place || !group || group->id != drag_->group ||
      group->revision != drag_->revision) {
    ClearDrag();
    return;
  }
  const auto edit = PlaceEdit(*group, tab, *place);
  const auto id = group->id;
  // The pages stay where the preview put them.
  ResetDrag();
  if (EditGroup(id, edit) == KR_OK) {
    if (auto* page = Tab(tab)) {
      Focus(page->GetContents());
    }
  } else {
    ScheduleLayout(true);
  }
}

// The user moves a tab from the module's chrome.

bool MultiPageController::DragTab(KrTabId tab, gfx::Point point) {
  if (drag_ && !drag_->joins) {
    return false;
  }
  if (!drag_ || drag_->tab != tab) {
    if (drag_) {
      // The views change once the module's call has returned.
      CancelTabDrag();
      return false;
    }
    auto drag = JoinDrag(tab);
    if (!drag) {
      return false;
    }
    drag_ = std::move(drag);
  }
  if (!drag_->area.Contains(point)) {
    CancelTabDrag();
    return false;
  }
  drag_->point = point;
  ScheduleTabDrag();
  return true;
}

bool MultiPageController::DropTab(KrTabId tab, gfx::Point point) {
  if (!drag_ || !drag_->joins || drag_->tab != tab) {
    return false;
  }
  const auto side = SplitJoinSideAt(drag_->area, point, base::i18n::IsRTL());
  if (!side) {
    CancelTabDrag();
    return false;
  }
  return owner_->session_.Defer(base::BindOnce(
      [](base::WeakPtr<MultiPageController> self, KrTabId tab,
         SplitPlace place) {
        if (self && self->drag_ && self->drag_->joins &&
            self->drag_->tab == tab) {
          self->JoinAt(tab, place);
        }
      },
      weak_factory_.GetWeakPtr(), tab, SplitPlace{0, *side}));
}

void MultiPageController::CancelTabDrag() {
  if (!drag_ || !drag_->joins) {
    return;
  }
  (void)owner_->session_.Defer(base::BindOnce(
      [](base::WeakPtr<MultiPageController> self) {
        if (self && self->drag_ && self->drag_->joins) {
          self->ClearDrag();
        }
      },
      weak_factory_.GetWeakPtr()));
}

std::optional<MultiPageController::PageDrag> MultiPageController::JoinDrag(
    KrTabId tab) const {
  auto* const joining = Tab(tab);
  auto* const active = owner_->browser_->GetActiveTabInterface();
  if (!placement_ || !joining || !active || joining == active ||
      glance_.phase != KR_GLANCE_CLOSED || IsPageFullscreen() ||
      joining->IsSplit() || active->IsSplit() ||
      IsTransientGlance(joining->GetContents()) || membership_.contains(tab)) {
    return std::nullopt;
  }
  const auto page = BrowserAdapter::Identity(*active);
  if (!EssentialForTab(joining->GetContents()) &&
      WorkspaceForTab(joining->GetContents()) != owner_->active_space_) {
    return std::nullopt;
  }
  PageDrag drag{.tab = tab, .joins = true, .page = page};
  if (const auto info = Describe(page)) {
    if (info->count >= 4 || !visible_ || visible_->id != info->id) {
      return std::nullopt;
    }
    drag.group = info->id;
    drag.revision = info->revision;
    for (const auto& slot : VisibleSlots()) {
      drag.area.Union(slot.bounds);
    }
  } else {
    auto* const container =
        view_->GetContentsContainerViewFor(active->GetContents());
    drag.area = container ? container->bounds() : gfx::Rect();
  }
  return drag.area.IsEmpty() ? std::nullopt : std::optional(std::move(drag));
}

void MultiPageController::ScheduleTabDrag() {
  if (std::exchange(drag_scheduled_, true)) {
    return;
  }
  drag_scheduled_ = owner_->session_.Defer(base::BindOnce(
      [](base::WeakPtr<MultiPageController> self) {
        if (self) {
          self->drag_scheduled_ = false;
          self->UpdateTabDrag();
        }
      },
      weak_factory_.GetWeakPtr()));
}

void MultiPageController::UpdateTabDrag() {
  if (!drag_ || !drag_->joins) {
    return;
  }
  auto* const tab = Tab(drag_->tab);
  const auto now = JoinDrag(drag_->tab);
  if (!tab || !now || now->group != drag_->group ||
      now->revision != drag_->revision || now->page != drag_->page) {
    ClearDrag();
    return;
  }
  auto& chrome = EnsureSplitChrome();
  if (!std::exchange(drag_->shown, true)) {
    chrome.BeginDrag(*tab->GetContents(), false);
  }
  chrome.MoveDrag(drag_->point);
  const auto side =
      SplitJoinSideAt(drag_->area, drag_->point, base::i18n::IsRTL());
  SetDragPlace(side ? std::optional(SplitPlace{0, *side}) : std::nullopt);
}

void MultiPageController::JoinAt(KrTabId tab, SplitPlace place) {
  const auto drag = *drag_;
  auto* joining = Tab(tab);
  auto* page = Tab(drag.page);
  const auto now = JoinDrag(tab);
  if (!joining || !page || !now || now->page != drag.page ||
      now->group != drag.group || now->revision != drag.revision) {
    ClearDrag();
    return;
  }
  ResetDrag();
  auto result = KR_ERR_INVALID_ARGUMENT;
  if (!drag.group) {
    const auto pair = Pair(drag.page, tab, place.side);
    result = CreateGroup(pair, PairLayout(place.side), tab);
  } else if (page->IsPinned()) {
    // The pinned split stays as it is, and copies of its pages take the tab.
    result = JoinSplit(drag.page, tab, KR_SPLIT_COLUMNS);
  } else {
    if (IsSavedTab(*joining)) {
      joining = CopyAsRegularTab(*joining);
    }
    // Copying a tab can change the selection, and with it the split.
    const auto* group = joining ? GroupFor(drag.page) : nullptr;
    if (group) {
      tab = BrowserAdapter::Identity(*joining);
      result = EditGroup(group->id, PlaceEdit(*group, tab, place));
      if (result == KR_OK) {
        owner_->Activate(tab);
      }
    }
  }
  if (result != KR_OK) {
    if (auto* active = owner_->browser_->GetActiveTabInterface()) {
      (void)PrepareSelection(active->GetContents());
    }
    ScheduleLayout(true);
  }
}

// Both kinds of drags.

std::vector<SplitSlot> MultiPageController::VisibleSlots() const {
  std::vector<SplitSlot> slots;
  if (!visible_) {
    return slots;
  }
  for (const auto& member :
       std::span(visible_->members).first(visible_->count)) {
    // The last layout may be older than the split.
    const auto pane =
        std::ranges::find(pane_bounds_, member.tab, &KrPaneBounds::tab);
    if (pane != pane_bounds_.end()) {
      const auto& bounds = pane->bounds;
      slots.push_back(
          {member.tab, gfx::ToEnclosedRect(gfx::RectF(
                           bounds.x, bounds.y, bounds.width, bounds.height))});
    }
  }
  return slots;
}

KrSplitEdit MultiPageController::PlaceEdit(const Group& group,
                                           KrTabId tab,
                                           SplitPlace place) const {
  KrSplitEdit edit{sizeof(KrSplitEdit),
                   KR_SPLIT_PLACE,
                   group.revision,
                   tab,
                   group.space,
                   0,
                   group.layout,
                   0.5f,
                   static_cast<uint32_t>(place.side),
                   place.target};
  if (!placement_) {
    // An older module can only change the order of the pages.
    const auto members = std::span(group.members).first(group.count);
    const auto target =
        std::ranges::find(members, place.target, &KrSplitMember::tab);
    edit.kind = KR_SPLIT_MOVE;
    edit.index = static_cast<size_t>(target - members.begin());
  }
  return edit;
}

std::optional<MultiPageController::Group> MultiPageController::Preview(
    SplitPlace place) const {
  const auto* api = owner_->session_.api();
  Group next;
  next.count = next.members.size();
  auto output = next.Record();
  if (visible_) {
    auto now = *visible_;
    const auto input = now.Record();
    const auto edit = PlaceEdit(now, drag_->tab, place);
    if (api->reduce_split(api->self, &input, &edit, &output) != KR_OK) {
      return std::nullopt;
    }
  } else {
    std::array<KrSplitMember, 2> members{};
    std::ranges::transform(
        Pair(drag_->page, drag_->tab, place.side), members.begin(),
        [](KrTabId tab) { return KrSplitMember{sizeof(KrSplitMember), tab}; });
    const KrSplitCreateRequest create{sizeof(KrSplitCreateRequest),
                                      next_group_,
                                      owner_->active_space_,
                                      members.data(),
                                      members.size(),
                                      sizeof(KrSplitMember),
                                      drag_->page,
                                      PairLayout(place.side)};
    if (api->make_split(api->self, &create, &output) != KR_OK) {
      return std::nullopt;
    }
  }
  next.Adopt(output);
  return next;
}

void MultiPageController::SetDragPlace(std::optional<SplitPlace> place) {
  if (drag_->place == place) {
    return;
  }
  drag_->place = place;
  preview_ = place ? Preview(*place) : std::nullopt;
  if (!preview_) {
    drag_->place.reset();
  }
  if (preview_ && !visible_ && !drag_->staged) {
    drag_->staged = true;
    if (auto* page = Tab(drag_->page)) {
      (void)PrepareSelection(page->GetContents());
    }
  }
  ScheduleLayout(true);
}

void MultiPageController::ResetDrag() {
  preview_.reset();
  if (!std::exchange(drag_, std::nullopt)) {
    return;
  }
  if (split_chrome_) {
    split_chrome_->EndDrag();
  }
  for (size_t slot = 0; slot < SplitChrome::kSlots; ++slot) {
    if (containers_[slot] && containers_[slot]->layer() &&
        containers_[slot] != dimmed_parent_) {
      containers_[slot]->layer()->SetOpacity(1);
    }
  }
}

void MultiPageController::ClearDrag() {
  if (!drag_) {
    return;
  }
  const bool staged = drag_->staged;
  ResetDrag();
  if (staged) {
    if (auto* active = owner_->browser_->GetActiveTabInterface()) {
      (void)PrepareSelection(active->GetContents());
    }
  }
  ScheduleLayout(true);
}

void MultiPageController::DropStaleDrag(KrTabId page) {
  if (!drag_) {
    return;
  }
  const auto* group = GroupFor(page);
  if (glance_.phase != KR_GLANCE_CLOSED ||
      (group ? group->id != drag_->group
             : drag_->group || drag_->page != page)) {
    ResetDrag();
  }
}

}  // namespace krypton_ui
