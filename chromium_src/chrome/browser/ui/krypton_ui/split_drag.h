// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_SPLIT_DRAG_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_SPLIT_DRAG_H_

#include <optional>
#include <span>

#include "krypton_ui/abi/multi_page.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect.h"

namespace krypton_ui {

struct SplitSlot {
  KrTabId tab = 0;
  gfx::Rect bounds;
};

// A place for a page beside `target`, or beside the whole split without one.
struct SplitPlace {
  KrTabId target = 0;
  KrSplitSide side = KR_SPLIT_SIDE_CENTER;
  friend bool operator==(const SplitPlace&, const SplitPlace&) = default;
};

// Where a page dropped at `point` goes. `slots` are the pages' places when the
// drag began: the preview moves the pages, and must not change what the pointer
// is over. The place is empty over the page's own slot, which means its old
// place, and there is no answer between and outside the slots.
struct SplitHover {
  std::optional<SplitPlace> place;
};
[[nodiscard]] std::optional<SplitHover> SplitHoverAt(
    std::span<const SplitSlot> slots,
    KrTabId dragged,
    gfx::Point point,
    bool rtl);

// The side of all the pages that a tab from the sidebar joins at `point`, or
// nothing in the middle and right at the edge.
[[nodiscard]] std::optional<KrSplitSide> SplitJoinSideAt(gfx::Rect pages,
                                                         gfx::Point point,
                                                         bool rtl);

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_SPLIT_DRAG_H_
