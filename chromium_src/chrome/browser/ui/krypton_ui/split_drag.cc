// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/split_drag.h"

#include <algorithm>
#include <array>

#include "chrome/browser/ui/krypton_ui/split_chrome_style.h"

namespace krypton_ui {
namespace {

// The edge of `bounds` nearest to `point`, as a share of its size, or nothing
// when the point is further in than a drag reaches.
std::optional<KrSplitSide> EdgeAt(gfx::Rect bounds,
                                  gfx::Point point,
                                  bool rtl) {
  const float x =
      static_cast<float>(point.x() - bounds.x()) / std::max(1, bounds.width());
  const float y =
      static_cast<float>(point.y() - bounds.y()) / std::max(1, bounds.height());
  struct Edge {
    float distance;
    KrSplitSide side;
  };
  const std::array edges{
      Edge{x, rtl ? KR_SPLIT_SIDE_END : KR_SPLIT_SIDE_START},
      Edge{1 - x, rtl ? KR_SPLIT_SIDE_START : KR_SPLIT_SIDE_END},
      Edge{y, KR_SPLIT_SIDE_TOP},
      Edge{1 - y, KR_SPLIT_SIDE_BOTTOM},
  };
  const auto nearest = std::ranges::min(edges, {}, &Edge::distance);
  if (nearest.distance > split_style::kDragEdge) {
    return std::nullopt;
  }
  return nearest.side;
}

}  // namespace

std::optional<SplitHover> SplitHoverAt(std::span<const SplitSlot> slots,
                                       KrTabId dragged,
                                       gfx::Point point,
                                       bool rtl) {
  for (const auto& slot : slots) {
    if (!slot.bounds.Contains(point)) {
      continue;
    }
    if (slot.tab == dragged) {
      return SplitHover{};
    }
    return SplitHover{SplitPlace{
        slot.tab,
        EdgeAt(slot.bounds, point, rtl).value_or(KR_SPLIT_SIDE_CENTER)}};
  }
  return std::nullopt;
}

std::optional<KrSplitSide> SplitJoinSideAt(gfx::Rect pages,
                                           gfx::Point point,
                                           bool rtl) {
  gfx::Rect inside = pages;
  inside.Inset(split_style::kDragEdgeInset);
  if (!inside.Contains(point)) {
    return std::nullopt;
  }
  return EdgeAt(pages, point, rtl);
}

}  // namespace krypton_ui
