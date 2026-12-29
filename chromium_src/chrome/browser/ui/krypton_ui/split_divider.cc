// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/split_divider.h"

#include <algorithm>
#include <utility>

#include "cc/paint/paint_flags.h"
#include "chrome/browser/ui/krypton_ui/split_button.h"
#include "chrome/browser/ui/krypton_ui/split_chrome_style.h"
#include "ui/base/cursor/cursor.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/events/event.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/focus_ring.h"

namespace krypton_ui {

SplitDivider::SplitDivider(base::WeakPtr<SplitPageHost> host, size_t index)
    : views::AnimationDelegateViews(this),
      host_(std::move(host)),
      index_(index) {
  // The keyboard reaches it. A press leaves the keyboard with the page.
  SetFocusBehavior(FocusBehavior::ALWAYS);
  views::FocusRing::Install(this);
  GetViewAccessibility().SetRole(ax::mojom::Role::kSplitter);
  GetViewAccessibility().SetName(u"Resize split pages");
  line_.SetSlideDuration(split_style::kButtonFade);
}

SplitDivider::~SplitDivider() = default;

void SplitDivider::Update(KrDividerBounds bounds,
                          bool rtl,
                          KrSplitGroupId group,
                          uint64_t revision) {
  if (dragging_ && (group != group_ || revision != revision_)) {
    dragging_ = false;
    ShowLine();
  }
  bounds_ = bounds;
  rtl_ = rtl;
  if (!dragging_) {
    group_ = group;
    revision_ = revision;
  }
}

void SplitDivider::SetInk(SkColor ink) {
  if (std::exchange(ink_, ink) != ink) {
    SchedulePaint();
  }
}

void SplitDivider::OnMouseEntered(const ui::MouseEvent& event) {
  ShowLine();
}

void SplitDivider::OnMouseExited(const ui::MouseEvent& event) {
  ShowLine();
}

bool SplitDivider::OnMousePressed(const ui::MouseEvent& event) {
  if (!event.IsOnlyLeftMouseButton()) {
    return false;
  }
  dragging_ = true;
  resized_ = false;
  return true;
}

bool SplitDivider::OnMouseDragged(const ui::MouseEvent& event) {
  return Resize(event, false);
}

void SplitDivider::OnMouseReleased(const ui::MouseEvent& event) {
  (void)Resize(event, true);
  ShowLine();
}

void SplitDivider::OnMouseCaptureLost() {
  const bool resized = std::exchange(dragging_, false) && resized_;
  ShowLine();
  if (resized && host_) {
    // Losing capture completes the gesture too, for example on Alt+Tab. The
    // last accepted size stays.
    (void)host_->ResizeSplit(index_, pending_weight_, true, group_, revision_);
  }
}

ui::Cursor SplitDivider::GetCursor(const ui::MouseEvent& event) {
  return ui::Cursor(bounds_.horizontal ? ui::mojom::CursorType::kRowResize
                                       : ui::mojom::CursorType::kColumnResize);
}

bool SplitDivider::OnKeyPressed(const ui::KeyEvent& event) {
  const bool decrease =
      event.key_code() == (bounds_.horizontal ? ui::VKEY_UP : ui::VKEY_LEFT);
  const bool increase =
      event.key_code() == (bounds_.horizontal ? ui::VKEY_DOWN : ui::VKEY_RIGHT);
  if ((!decrease && !increase) || !host_) {
    return false;
  }
  const float extent = Extent();
  if (extent <= 0) {
    return true;
  }
  const auto& available = bounds_.available;
  float weight = bounds_.horizontal ? (bounds_.bounds.y - available.y) / extent
                                    : (bounds_.bounds.x - available.x) / extent;
  weight += increase ? 0.02f : -0.02f;
  if (rtl_ && !bounds_.horizontal) {
    weight = 1 - weight;
  }
  const auto revision =
      host_->ResizeSplit(index_, weight, true, group_, revision_);
  if (revision) {
    revision_ = *revision;
  }
  return revision.has_value();
}

void SplitDivider::AnimationProgressed(const gfx::Animation* animation) {
  SchedulePaint();
}

void SplitDivider::OnPaint(gfx::Canvas* canvas) {
  const auto shown = static_cast<float>(line_.GetCurrentValue());
  if (shown <= 0) {
    return;
  }
  gfx::RectF line(GetLocalBounds());
  const float length = std::min(split_style::kDividerLine,
                                std::max(line.width(), line.height()));
  line.ClampToCenteredSize(
      bounds_.horizontal ? gfx::SizeF(length, split_style::kDividerWidth)
                         : gfx::SizeF(split_style::kDividerWidth, length));
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(SplitInk(ink_, shown * split_style::kHandleOpacity));
  canvas->DrawRoundRect(line, split_style::kDividerWidth / 2, flags);
}

void SplitDivider::ShowLine() {
  const bool show = dragging_ || IsMouseHovered();
  if (!gfx::Animation::ShouldRenderRichAnimation()) {
    line_.Reset(show ? 1 : 0);
    SchedulePaint();
  } else if (show) {
    line_.Show();
  } else {
    line_.Hide();
  }
}

bool SplitDivider::Resize(const ui::MouseEvent& event, bool complete) {
  const float extent = Extent();
  if (!host_ || !parent() || !dragging_ || extent <= 0) {
    return false;
  }
  auto point = event.location();
  views::View::ConvertPointToTarget(this, parent(), &point);
  const auto& available = bounds_.available;
  float weight =
      (bounds_.horizontal ? point.y() - available.y : point.x() - available.x) /
      extent;
  if (rtl_ && !bounds_.horizontal) {
    weight = 1 - weight;
  }
  const auto revision =
      host_->ResizeSplit(index_, weight, complete, group_, revision_);
  dragging_ = revision.has_value() && !complete;
  if (revision) {
    revision_ = *revision;
    pending_weight_ = weight;
    resized_ = true;
  }
  return revision.has_value();
}

float SplitDivider::Extent() const {
  return bounds_.horizontal ? bounds_.available.height - bounds_.bounds.height
                            : bounds_.available.width - bounds_.bounds.width;
}

BEGIN_METADATA(SplitDivider)
END_METADATA

}  // namespace krypton_ui
