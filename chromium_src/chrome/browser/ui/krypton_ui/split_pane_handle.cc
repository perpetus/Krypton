// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/split_pane_handle.h"

#include <algorithm>
#include <memory>
#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "cc/paint/paint_flags.h"
#include "chrome/browser/ui/krypton_ui/split_button.h"
#include "chrome/browser/ui/krypton_ui/split_chrome_style.h"
#include "chrome/browser/ui/krypton_ui/split_motion.h"
#include "ui/base/cursor/cursor.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/compositor/layer.h"
#include "ui/compositor/layer_animator.h"
#include "ui/events/event.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/transform.h"
#include "ui/gfx/shadow_value.h"
#include "ui/gfx/skia_paint_util.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/animation/animation_builder.h"
#include "ui/views/layout/box_layout.h"

namespace krypton_ui {
namespace {

constexpr int kShadowMargin = 10;
constexpr int kPillShadowBlur = 12;

gfx::Transform Scaled(gfx::Size size) {
  gfx::Transform result;
  result.Translate(size.width() / 2.0f, 0);
  result.Scale(split_style::kPillScale, split_style::kPillScale);
  result.Translate(-size.width() / 2.0f, 0);
  return result;
}

// Drags its page to another place in the split.
class RearrangeButton final : public SplitButton {
  METADATA_HEADER(RearrangeButton, SplitButton)

 public:
  RearrangeButton(base::WeakPtr<SplitPageHost> host,
                  base::RepeatingCallback<KrTabId()> tab)
      : SplitButton(PressedCallback(),
                    SplitGlyph::kRearrange,
                    u"Drag to move this page"),
        host_(std::move(host)),
        tab_(std::move(tab)) {}
  ~RearrangeButton() override { End(false); }

  bool OnMousePressed(const ui::MouseEvent& event) override {
    if (!event.IsOnlyLeftMouseButton()) {
      return false;
    }
    start_ = event.location();
    pressed_ = true;
    return SplitButton::OnMousePressed(event);
  }
  bool OnMouseDragged(const ui::MouseEvent& event) override {
    auto point = event.location();
    if (pressed_ && !dragging_ && ExceededDragThreshold(point - start_)) {
      ConvertPointToScreen(this, &point);
      dragging_ = host_ && host_->BeginSplitDrag(tab_.Run(), point);
      pressed_ = dragging_;
    }
    if (dragging_ && host_) {
      point = event.location();
      ConvertPointToScreen(this, &point);
      host_->UpdateSplitDrag(point);
    }
    return true;
  }
  void OnMouseReleased(const ui::MouseEvent& event) override {
    if (dragging_) {
      End(true);
    } else {
      SplitButton::OnMouseReleased(event);
    }
    pressed_ = false;
  }
  void OnMouseCaptureLost() override {
    End(false);
    SplitButton::OnMouseCaptureLost();
  }
  ui::Cursor GetCursor(const ui::MouseEvent& event) override {
    return ui::Cursor(ui::mojom::CursorType::kMove);
  }

 private:
  void End(bool drop) {
    pressed_ = false;
    if (std::exchange(dragging_, false) && host_) {
      host_->EndSplitDrag(drop);
    }
  }

  const base::WeakPtr<SplitPageHost> host_;
  const base::RepeatingCallback<KrTabId()> tab_;
  gfx::Point start_;
  bool pressed_ = false;
  bool dragging_ = false;
};

BEGIN_METADATA(RearrangeButton)
END_METADATA

}  // namespace

// The column of buttons. It has a layer of its own to open and close with.
class SplitPill final : public views::View {
  METADATA_HEADER(SplitPill, views::View)

 public:
  SplitPill() {
    SetPaintToLayer();
    layer()->SetFillsBoundsOpaquely(false);
    SetVisible(false);
    SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical,
        gfx::Insets(kShadowMargin + split_style::kPillPadding),
        split_style::kBarGap / 2));
    GetViewAccessibility().SetRole(ax::mojom::Role::kToolbar);
    GetViewAccessibility().SetName(u"Page placement");
  }

  void SetColors(SkColor surface, SkColor ink, SkColor shadow) {
    if (surface_ == surface && ink_ == ink && shadow_ == shadow) {
      return;
    }
    surface_ = surface;
    ink_ = ink;
    shadow_ = shadow;
    for (views::View* child : children()) {
      static_cast<SplitButton*>(child)->SetInk(ink);
    }
    SchedulePaint();
  }

  // Without its shadow, which nothing below it has to make room for.
  [[nodiscard]] gfx::Size CardSize() const {
    auto size = GetPreferredSize({});
    size.Enlarge(-2 * kShadowMargin, -2 * kShadowMargin);
    return size;
  }

 private:
  void OnPaint(gfx::Canvas* canvas) override {
    gfx::RectF card(GetLocalBounds());
    card.Inset(kShadowMargin);
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(surface_);
    flags.setLooper(gfx::CreateShadowDrawLooper(
        {gfx::ShadowValue(gfx::Vector2d(0, 2), kPillShadowBlur, shadow_)}));
    canvas->DrawRoundRect(card, split_style::kPillRadius, flags);
    flags.setLooper(nullptr);
    flags.setStyle(cc::PaintFlags::kStroke_Style);
    flags.setStrokeWidth(1);
    flags.setColor(SplitInk(ink_, split_style::kHoverFill));
    card.Inset(0.5f);
    canvas->DrawRoundRect(card, split_style::kPillRadius - 0.5f, flags);
  }

  SkColor surface_ = SK_ColorWHITE;
  SkColor ink_ = SK_ColorBLACK;
  SkColor shadow_ = SK_ColorTRANSPARENT;
};

BEGIN_METADATA(SplitPill)
END_METADATA

SplitPaneHandle::SplitPaneHandle(base::WeakPtr<SplitPageHost> host)
    : host_(std::move(host)) {
  SetPaintToLayer();
  layer()->SetFillsBoundsOpaquely(false);
  SetFocusBehavior(FocusBehavior::NEVER);
  SetNotifyEnterExitOnChild(true);
  pill_ = AddChildView(std::make_unique<SplitPill>());
  const auto button = [this](SplitAction action, SplitGlyph glyph,
                             const std::u16string& name) {
    auto* view = pill_->AddChildView(std::make_unique<SplitButton>(
        views::Button::PressedCallback(), glyph, name));
    view->SetCallback(base::BindRepeating(
        [](SplitPaneHandle* handle, SplitAction action,
           const views::View* source, const ui::Event& event) {
          handle->Run(action, source, event.flags());
        },
        base::Unretained(this), action, base::Unretained(view)));
  };
  button(SplitAction::kExpand, SplitGlyph::kExpand, u"Show only this page");
  button(SplitAction::kRemove, SplitGlyph::kRemove, u"Remove from split");
  button(SplitAction::kAdd, SplitGlyph::kAdd, u"Add a page next to this one");
  pill_->AddChildView(std::make_unique<RearrangeButton>(
      host_, base::BindRepeating(
                 [](const SplitPaneHandle* handle) { return handle->tab_; },
                 base::Unretained(this))));
}

SplitPaneHandle::~SplitPaneHandle() = default;

void SplitPaneHandle::SetColors(SkColor surface, SkColor ink, SkColor shadow) {
  if (std::exchange(ink_, ink) != ink) {
    SchedulePaint();
  }
  pill_->SetColors(surface, ink, shadow);
}

void SplitPaneHandle::SetShowsDots(bool shows) {
  if (std::exchange(shows_dots_, shows) != shows) {
    SchedulePaint();
  }
}

gfx::Rect SplitPaneHandle::Place(gfx::Rect zone, gfx::Rect area) {
  const auto card = pill_->CardSize();
  // The buttons open just under the dots, so that they never cover the bars.
  gfx::Rect pill(zone.CenterPoint().x() - card.width() / 2,
                 zone.bottom() - split_style::kBarPadding, card.width(),
                 card.height());
  pill.AdjustToFit(area);
  if (zone_ != zone || pill_bounds_ != pill) {
    zone_ = zone;
    pill_bounds_ = pill;
    InvalidateLayout();
    SchedulePaint();
  }
  return Bounds();
}

void SplitPaneHandle::SetDragging(bool dragging) {
  if (std::exchange(dragging_, dragging) == dragging) {
    return;
  }
  layer()->SetOpacity(dragging ? 0 : 1);
  if (!dragging) {
    linger_.Stop();
    Hide();
  }
}

void SplitPaneHandle::OnMouseEntered(const ui::MouseEvent& event) {
  linger_.Stop();
  Open();
}

void SplitPaneHandle::OnMouseExited(const ui::MouseEvent& event) {
  if (!dragging_) {
    linger_.Start(FROM_HERE, split_style::kPillLinger, this,
                  &SplitPaneHandle::Close);
  }
}

void SplitPaneHandle::Layout(PassKey) {
  gfx::Rect pill = pill_bounds_ - Bounds().OffsetFromOrigin();
  pill.Outset(kShadowMargin);
  pill_->SetBoundsRect(pill);
}

// static
void SplitPaneHandle::PaintDots(gfx::Canvas& canvas,
                                gfx::Rect zone,
                                SkColor ink) {
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(SplitInk(ink, split_style::kHandleOpacity));
  const auto center = gfx::RectF(zone).CenterPoint();
  const float step = split_style::kHandleDot + split_style::kHandleDotGap;
  for (const int row : {-1, 0, 1}) {
    canvas.DrawCircle(gfx::PointF(center.x(), center.y() + row * step),
                      split_style::kHandleDot / 2, flags);
  }
}

void SplitPaneHandle::OnPaint(gfx::Canvas* canvas) {
  if (shows_dots_) {
    PaintDots(*canvas, zone_ - Bounds().OffsetFromOrigin(), ink_);
  }
}

void SplitPaneHandle::VisibilityChanged(views::View* starting_from,
                                        bool visible) {
  views::View::VisibilityChanged(starting_from, visible);
  if (!visible) {
    linger_.Stop();
    Hide();
  }
}

void SplitPaneHandle::Open() {
  if (std::exchange(open_, true)) {
    return;
  }
  SetBoundsRect(Bounds());
  // The callback of a close that still runs must not hide this opening.
  weak_factory_.InvalidateWeakPtrs();
  const bool shown = pill_->GetVisible();
  pill_->SetVisible(true);
  if (!SplitMotionAllowed(*this)) {
    pill_->layer()->GetAnimator()->StopAnimating();
    pill_->layer()->SetOpacity(1);
    pill_->SetTransform(gfx::Transform());
    return;
  }
  if (!shown) {
    pill_->layer()->SetOpacity(0);
    pill_->SetTransform(Scaled(pill_->size()));
  }
  views::AnimationBuilder()
      .SetPreemptionStrategy(
          ui::LayerAnimator::IMMEDIATELY_ANIMATE_TO_NEW_TARGET)
      .Once()
      .SetDuration(split_style::kPillOpen)
      .SetOpacity(pill_, 1, gfx::Tween::EASE_OUT)
      .SetTransform(pill_, gfx::Transform(), gfx::Tween::EASE_OUT);
}

void SplitPaneHandle::Close() {
  if (!open_ || !SplitMotionAllowed(*this)) {
    Hide();
    return;
  }
  open_ = false;
  SetBoundsRect(Bounds());
  weak_factory_.InvalidateWeakPtrs();
  views::AnimationBuilder()
      .SetPreemptionStrategy(
          ui::LayerAnimator::IMMEDIATELY_ANIMATE_TO_NEW_TARGET)
      .OnEnded(
          base::BindOnce(&SplitPaneHandle::Hide, weak_factory_.GetWeakPtr()))
      .Once()
      .SetDuration(split_style::kPillClose)
      .SetOpacity(pill_, 0, gfx::Tween::EASE_OUT)
      .SetTransform(pill_, Scaled(pill_->size()), gfx::Tween::EASE_OUT);
}

void SplitPaneHandle::Hide() {
  weak_factory_.InvalidateWeakPtrs();
  if (std::exchange(open_, false)) {
    SetBoundsRect(Bounds());
  }
  pill_->SetVisible(false);
  pill_->layer()->GetAnimator()->StopAnimating();
}

void SplitPaneHandle::Run(SplitAction action,
                          const views::View* source,
                          int event_flags) {
  if (host_ && tab_) {
    host_->RunSplitAction(tab_, action, source->GetBoundsInScreen(),
                          event_flags);
  }
}

gfx::Rect SplitPaneHandle::Bounds() const {
  return open_ ? gfx::UnionRects(zone_, pill_bounds_) : zone_;
}

BEGIN_METADATA(SplitPaneHandle)
END_METADATA

}  // namespace krypton_ui
