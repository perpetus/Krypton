// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/page_capture_ui.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/containers/span.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/notreached.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "cc/paint/paint_flags.h"
#include "chrome/browser/ui/krypton_ui/page_capture_button.h"
#include "chrome/browser/ui/krypton_ui/page_capture_icons.h"
#include "chrome/browser/ui/krypton_ui/page_capture_keys.h"
#include "content/public/browser/web_contents.h"
#include "third_party/skia/include/core/SkPath.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/cursor/cursor.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/compositor/layer.h"
#include "ui/compositor/layer_animator.h"
#include "ui/compositor/scoped_layer_animation_settings.h"
#include "ui/events/event.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/linear_animation.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/gfx/geometry/vector2d.h"
#include "ui/gfx/shadow_value.h"
#include "ui/gfx/skia_paint_util.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/animation/animation_delegate_views.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"

namespace krypton_ui {
namespace {

constexpr SkColor kScrim = SkColorSetARGB(0x66, 0, 0, 0);
constexpr SkAlpha kHoverFill = 0x33;
constexpr float kOutline = 2;
constexpr float kHandleRadius = 7;
constexpr float kHandleDot = 4;
constexpr int kCardElevation = 6;
constexpr int kBarInset = 12;
constexpr int kCardPadding = 4;
constexpr int kCardGap = 4;
constexpr int kCardHeight = CaptureButton::kHeight + kCardPadding * 2;
constexpr int kHintPadding = 10;
constexpr int kActionsGap = 12;
constexpr int kSizeGap = 8;
constexpr int kSizePadding = 8;
constexpr auto kFadeIn = base::Milliseconds(120);
constexpr auto kHoverTransition = base::Milliseconds(100);
constexpr int kDragThreshold = 4;
constexpr int kMinSelection = 4;
constexpr int kCornerHit = 16;
constexpr int kEdgeHit = 10;
// How far the handles and the size of a selection reach past it.
constexpr gfx::Outsets kSelectionReach = gfx::Outsets::VH(48, 160);
constexpr std::u16string_view kHint =
    u"Drag to select an area, or click a part of the page";

void PaintCard(gfx::Canvas* canvas,
               const gfx::Rect& rect,
               float radius,
               const DialogStyle& style,
               const gfx::ShadowValues& shadow) {
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(style.background);
  flags.setLooper(gfx::CreateShadowDrawLooper(shadow));
  canvas->DrawRoundRect(gfx::RectF(rect), radius, flags);
  cc::PaintFlags border;
  border.setAntiAlias(true);
  border.setStyle(cc::PaintFlags::kStroke_Style);
  border.setStrokeWidth(1);
  border.setColor(style.border);
  gfx::RectF edge(rect);
  edge.Inset(0.5f);
  canvas->DrawRoundRect(edge, radius, border);
}

// The background of a bar, with its hint. It keeps what it drew while the rest
// of the overlay follows the pointer.
class CaptureCard final : public views::View {
  METADATA_HEADER(CaptureCard, views::View)

 public:
  explicit CaptureCard(const DialogStyle& style)
      : style_(style),
        font_(CaptureFont()),
        shadow_(gfx::ShadowValue::MakeMdShadowValues(kCardElevation)) {
    SetCanProcessEventsWithinSubtree(false);
    SetVisible(false);
  }

  // Shows it at `card`, in the parent's coordinates. An empty card hides it.
  void Place(const gfx::Rect& card, const gfx::Rect& hint) {
    SetVisible(!card.IsEmpty());
    if (card.IsEmpty()) {
      return;
    }
    // The margin of a shadow is negative.
    gfx::Rect bounds = card;
    bounds.Inset(gfx::ShadowValue::GetMargin(shadow_));
    SetBoundsRect(bounds);
    const gfx::Rect inner_card = card - bounds.OffsetFromOrigin();
    const gfx::Rect inner_hint =
        hint.IsEmpty() ? hint : hint - bounds.OffsetFromOrigin();
    if (inner_card != card_ || inner_hint != hint_) {
      card_ = inner_card;
      hint_ = inner_hint;
      SchedulePaint();
    }
  }

  // views::View:
  void OnPaint(gfx::Canvas* canvas) override {
    PaintCard(canvas, card_, style_.dialog_radius, style_, shadow_);
    if (!hint_.IsEmpty()) {
      canvas->DrawStringRectWithFlags(kHint, font_, style_.secondary_text,
                                      hint_, gfx::Canvas::TEXT_ALIGN_CENTER);
    }
  }

 private:
  const DialogStyle style_;
  const gfx::FontList font_;
  const gfx::ShadowValues shadow_;
  gfx::Rect card_;
  gfx::Rect hint_;
};

BEGIN_METADATA(CaptureCard)
END_METADATA

}  // namespace

class CaptureOverlayView final : public views::View,
                                 public views::AnimationDelegateViews {
  METADATA_HEADER(CaptureOverlayView, views::View)
 public:
  CaptureOverlayView(
      PageCaptureOptions options,
      base::RepeatingCallback<void(gfx::Point)> hover,
      base::RepeatingCallback<void(gfx::Rect, PageCaptureAction)> region,
      base::RepeatingClosure full_page,
      base::RepeatingClosure cancel)
      : AnimationDelegateViews(this),
        options_(options),
        hover_(std::move(hover)),
        region_(std::move(region)),
        full_page_(std::move(full_page)),
        cancel_(std::move(cancel)),
        font_(CaptureFont()) {
    // The bars follow the selection, which is wherever the page is.
    SetMirrored(false);
    SetPaintToLayer();
    layer()->SetFillsBoundsOpaquely(false);
    GetViewAccessibility().SetRole(ax::mojom::Role::kPane);
    GetViewAccessibility().SetName(std::u16string(kHint));
    // Under the buttons.
    bar_card_ = AddChildView(std::make_unique<CaptureCard>(style()));
    actions_card_ = AddChildView(std::make_unique<CaptureCard>(style()));
    hint_width_ = gfx::GetStringWidth(kHint, font_);
    using Kind = CaptureButton::Kind;
    const bool easel = options_.add_to_easel;
    const auto add = [&](views::Button::PressedCallback callback, Kind kind,
                         CaptureIcon icon, std::u16string label,
                         std::u16string tooltip) {
      return AddChildView(std::make_unique<CaptureButton>(
          std::move(callback), kind, icon, std::move(label), std::move(tooltip),
          style()));
    };
    full_page_button_ =
        add(base::BindRepeating(&CaptureOverlayView::FullPage,
                                base::Unretained(this)),
            Kind::kSubtle, CaptureIcon::kFullPage, u"Full page",
            easel ? u"Add the full page to Easel" : u"Capture the full page");
    visible_button_ = add(
        base::BindRepeating(&CaptureOverlayView::Visible,
                            base::Unretained(this)),
        Kind::kSubtle, CaptureIcon::kVisibleArea, u"Visible area",
        easel ? u"Add the visible area to Easel" : u"Capture the visible area");
    leave_ =
        add(cancel_, Kind::kSubtle, CaptureIcon::kClose, {}, u"Cancel (Esc)");
    close_ =
        add(cancel_, Kind::kSubtle, CaptureIcon::kClose, {}, u"Cancel (Esc)");
    if (!easel) {
      copy_ = add(
          base::BindRepeating(&CaptureOverlayView::Run, base::Unretained(this),
                              PageCaptureAction::kCopy),
          Kind::kStandard, CaptureIcon::kCopy, u"Copy", u"Copy (Ctrl+C)");
    }
    primary_ = add(base::BindRepeating(&CaptureOverlayView::Run,
                                       base::Unretained(this), Primary()),
                   Kind::kAccent, CaptureIcon::kSave,
                   easel ? u"Add to Easel" : u"Save",
                   easel ? u"Add to Easel (Enter)" : u"Save (Ctrl+S)");
  }

  // Fades in, on the compositor.
  void Appear() {
    if (!gfx::Animation::ShouldRenderRichAnimation())
      return;
    layer()->SetOpacity(0);
    ui::ScopedLayerAnimationSettings settings(layer()->GetAnimator());
    settings.SetTransitionDuration(kFadeIn);
    settings.SetTweenType(gfx::Tween::EASE_OUT);
    layer()->SetOpacity(1);
  }

  void SetHover(std::optional<gfx::Rect> bounds) {
    if (hidden_ || state_ != State::kCrosshairs || !pointer_inside_)
      bounds.reset();
    hover_target_ = bounds;
    if (!bounds) {
      if (std::exchange(hover_visible_, false)) {
        hover_animation_.Stop();
        PaintAround(hover_shown_);
      }
      return;
    }
    const gfx::RectF target(*bounds);
    if (!hover_visible_) {
      hover_visible_ = true;
      hover_shown_ = hover_to_ = target;
      PaintAround(hover_shown_);
      return;
    }
    if (target == hover_to_)
      return;
    hover_from_ = hover_shown_;
    hover_to_ = target;
    hover_animation_.Start();
  }

  void SetFullPageUnavailable(const std::u16string& reason) {
    full_page_button_->SetEnabled(false);
    full_page_button_->SetTooltipText(reason);
  }

  void HideOverlay() {
    hidden_ = true;
    pressed_ = false;
    hover_animation_.Stop();
    hover_visible_ = false;
    UpdateChildren();
  }

  // Keys arrive from the page's window, so focus never leaves the page.
  bool HandleKey(const ui::KeyEvent& event) {
    if (event.key_code() == ui::VKEY_ESCAPE) {
      cancel_.Run();
      return true;
    }
    if (hidden_ || state_ != State::kSelected)
      return false;
    // A focused overlay button handles its own activation keys.
    if (const auto* focus = GetFocusManager();
        focus && Contains(focus->GetFocusedView()))
      return false;
    if (event.key_code() == ui::VKEY_RETURN ||
        (event.IsControlDown() && event.key_code() == ui::VKEY_S)) {
      Run(Primary());
      return true;
    }
    if (copy_ && event.IsControlDown() && event.key_code() == ui::VKEY_C) {
      Run(PageCaptureAction::kCopy);
      return true;
    }
    return false;
  }

  // views::View:
  void OnBoundsChanged(const gfx::Rect& previous_bounds) override {
    UpdateChildren();
  }

  void OnPaint(gfx::Canvas* canvas) override {
    if (hidden_)
      return;
    const gfx::Rect bounds = GetLocalBounds();
    if (state_ == State::kCrosshairs) {
      canvas->FillRect(bounds, kScrim);
      if (hover_visible_)
        PaintHover(canvas);
      return;
    }
    canvas->Save();
    canvas->ClipPath(SkPath::Rect(gfx::RectToSkRect(selection_)), false,
                     SkClipOp::kDifference);
    canvas->FillRect(bounds, kScrim);
    canvas->Restore();
    PaintSelection(canvas);
  }

  ui::Cursor GetCursor(const ui::MouseEvent& event) override {
    using ui::mojom::CursorType;
    if (state_ != State::kSelected)
      return ui::Cursor(CursorType::kCross);
    switch (pressed_ ? grip_ : GripAt(event.location())) {
      case Grip::kMove:
        return ui::Cursor(pressed_ ? CursorType::kGrabbing : CursorType::kMove);
      case Grip::kTopLeft:
      case Grip::kBottomRight:
        return ui::Cursor(CursorType::kNorthWestSouthEastResize);
      case Grip::kTopRight:
      case Grip::kBottomLeft:
        return ui::Cursor(CursorType::kNorthEastSouthWestResize);
      case Grip::kTop:
      case Grip::kBottom:
        return ui::Cursor(CursorType::kNorthSouthResize);
      case Grip::kLeft:
      case Grip::kRight:
        return ui::Cursor(CursorType::kEastWestResize);
      case Grip::kNone:
        return ui::Cursor(CursorType::kCross);
    }
    NOTREACHED();
  }

  void OnMouseEntered(const ui::MouseEvent& event) override {
    pointer_inside_ = true;
  }
  void OnMouseExited(const ui::MouseEvent& event) override {
    pointer_inside_ = false;
    SetHover(std::nullopt);
  }
  void OnMouseMoved(const ui::MouseEvent& event) override {
    pointer_inside_ = true;
    if (hidden_ || state_ != State::kCrosshairs)
      return;
    if (!bar_.Contains(event.location()))
      hover_.Run(event.location());
  }

  bool OnMousePressed(const ui::MouseEvent& event) override {
    if (hidden_ || !event.IsOnlyLeftMouseButton())
      return false;
    const gfx::Point point = Clamp(event.location());
    // Swallow presses beside the buttons of either bar.
    if (bar_.Contains(point) || actions_.Contains(point))
      return true;
    pressed_ = true;
    moved_ = false;
    press_ = point;
    origin_ = selection_;
    grip_ = state_ == State::kSelected ? GripAt(point) : Grip::kNone;
    if (grip_ != Grip::kNone)
      LayoutActions();
    return true;
  }

  bool OnMouseDragged(const ui::MouseEvent& event) override {
    if (!pressed_)
      return true;
    const gfx::Point point = Clamp(event.location());
    if (!moved_ && std::abs(point.x() - press_.x()) < kDragThreshold &&
        std::abs(point.y() - press_.y()) < kDragThreshold)
      return true;
    if (!std::exchange(moved_, true) && grip_ == Grip::kNone) {
      // A drag outside the selection starts a new one.
      state_ = State::kDragging;
      SetHover(std::nullopt);
      UpdateChildren();
    }
    const gfx::Rect previous =
        std::exchange(selection_, grip_ == Grip::kNone ? Between(press_, point)
                                                       : Adjusted(point));
    if (selection_ != previous) {
      gfx::Rect changed = gfx::UnionRects(previous, selection_);
      changed.Outset(kSelectionReach);
      SchedulePaintInRect(changed);
    }
    return true;
  }

  void OnMouseReleased(const ui::MouseEvent& event) override {
    if (!std::exchange(pressed_, false))
      return;
    if (moved_) {
      Settle();
    } else if (state_ == State::kCrosshairs) {
      // A click selects the highlighted element.
      if (hover_target_)
        Select(*hover_target_);
    } else if (state_ == State::kSelected && grip_ == Grip::kNone) {
      // A click outside the selection starts over.
      Reset();
    } else {
      LayoutActions();
    }
  }

  void OnMouseCaptureLost() override {
    if (!std::exchange(pressed_, false))
      return;
    if (moved_)
      Settle();
    else
      LayoutActions();
  }

  // Scrolling would move the page under a fixed selection.
  bool OnMouseWheel(const ui::MouseWheelEvent& event) override { return true; }

  // views::AnimationDelegateViews:
  void AnimationProgressed(const gfx::Animation* animation) override {
    const gfx::RectF previous = std::exchange(
        hover_shown_,
        gfx::Tween::RectFValueBetween(
            gfx::Tween::CalculateValue(gfx::Tween::EASE_OUT,
                                       animation->GetCurrentValue()),
            hover_from_, hover_to_));
    PaintAround(gfx::UnionRects(previous, hover_shown_));
  }

 private:
  enum class State { kCrosshairs, kDragging, kSelected };
  enum class Grip {
    kNone,
    kMove,
    kTopLeft,
    kTop,
    kTopRight,
    kLeft,
    kRight,
    kBottomLeft,
    kBottom,
    kBottomRight,
  };

  const DialogStyle& style() const { return options_.style; }

  // Paints only `changed`, so that the rest of the page's area stays as it is.
  void PaintAround(const gfx::RectF& changed) {
    gfx::Rect rect = gfx::ToEnclosingRect(changed);
    rect.Outset(1);
    SchedulePaintInRect(rect);
  }

  PageCaptureAction Primary() const {
    return options_.add_to_easel ? PageCaptureAction::kEasel
                                 : PageCaptureAction::kDownload;
  }
  void Run(PageCaptureAction action) {
    if (!hidden_ && state_ == State::kSelected && !selection_.IsEmpty())
      region_.Run(selection_, action);
  }
  void FullPage() {
    if (!hidden_)
      full_page_.Run();
  }
  void Visible() {
    if (!hidden_)
      region_.Run(GetLocalBounds(), options_.add_to_easel
                                        ? PageCaptureAction::kEasel
                                        : PageCaptureAction::kPreview);
  }

  gfx::Point Clamp(gfx::Point point) const {
    point.SetToMax(gfx::Point());
    point.SetToMin(gfx::Point(width(), height()));
    return point;
  }
  gfx::Rect Between(gfx::Point a, gfx::Point b) const {
    gfx::Rect rect = gfx::BoundingRect(a, b);
    rect.Intersect(GetLocalBounds());
    return rect;
  }
  gfx::Rect Adjusted(gfx::Point point) const {
    const gfx::Vector2d delta = point - press_;
    if (grip_ == Grip::kMove) {
      gfx::Rect moved = origin_;
      moved.Offset(delta);
      moved.AdjustToFit(GetLocalBounds());
      return moved;
    }
    int left = origin_.x(), top = origin_.y();
    int right = origin_.right(), bottom = origin_.bottom();
    if (grip_ == Grip::kTopLeft || grip_ == Grip::kLeft ||
        grip_ == Grip::kBottomLeft)
      left += delta.x();
    if (grip_ == Grip::kTopRight || grip_ == Grip::kRight ||
        grip_ == Grip::kBottomRight)
      right += delta.x();
    if (grip_ == Grip::kTopLeft || grip_ == Grip::kTop ||
        grip_ == Grip::kTopRight)
      top += delta.y();
    if (grip_ == Grip::kBottomLeft || grip_ == Grip::kBottom ||
        grip_ == Grip::kBottomRight)
      bottom += delta.y();
    return Between(Clamp(gfx::Point(left, top)),
                   Clamp(gfx::Point(right, bottom)));
  }
  Grip GripAt(gfx::Point point) const {
    const gfx::Rect& r = selection_;
    const auto close_to = [](int value, int edge, int reach) {
      return std::abs(value - edge) <= reach;
    };
    const bool left = close_to(point.x(), r.x(), kCornerHit);
    const bool right = close_to(point.x(), r.right(), kCornerHit);
    const bool top = close_to(point.y(), r.y(), kCornerHit);
    const bool bottom = close_to(point.y(), r.bottom(), kCornerHit);
    if (top && left)
      return Grip::kTopLeft;
    if (top && right)
      return Grip::kTopRight;
    if (bottom && left)
      return Grip::kBottomLeft;
    if (bottom && right)
      return Grip::kBottomRight;
    const bool across = point.x() >= r.x() && point.x() <= r.right();
    const bool down = point.y() >= r.y() && point.y() <= r.bottom();
    if (across && close_to(point.y(), r.y(), kEdgeHit))
      return Grip::kTop;
    if (across && close_to(point.y(), r.bottom(), kEdgeHit))
      return Grip::kBottom;
    if (down && close_to(point.x(), r.x(), kEdgeHit))
      return Grip::kLeft;
    if (down && close_to(point.x(), r.right(), kEdgeHit))
      return Grip::kRight;
    return r.Contains(point) ? Grip::kMove : Grip::kNone;
  }

  void Settle() {
    if (selection_.width() >= kMinSelection &&
        selection_.height() >= kMinSelection)
      Select(selection_);
    else
      Reset();
  }
  void Select(const gfx::Rect& selection) {
    selection_ = selection;
    state_ = State::kSelected;
    SetHover(std::nullopt);
    UpdateChildren();
    SchedulePaint();
  }
  void Reset() {
    selection_ = {};
    state_ = State::kCrosshairs;
    UpdateChildren();
    SchedulePaint();
  }

  void UpdateChildren() {
    LayoutBar();
    LayoutActions();
  }

  // Lines the visible buttons up in a card whose top left corner is `origin`,
  // after `lead` DIPs for something else.
  gfx::Rect PlaceCard(base::span<CaptureButton* const> buttons,
                      gfx::Point origin,
                      int lead) {
    int x = origin.x() + kCardPadding + lead;
    for (auto* button : buttons) {
      const int width = button->GetPreferredSize().width();
      button->SetBounds(x, origin.y() + kCardPadding, width,
                        CaptureButton::kHeight);
      x += width + kCardGap;
    }
    return gfx::Rect(origin, gfx::Size(x - kCardGap + kCardPadding - origin.x(),
                                       kCardHeight));
  }
  static int CardWidth(base::span<CaptureButton* const> buttons) {
    int width = kCardPadding * 2 + kCardGap * (int(buttons.size()) - 1);
    for (const auto* button : buttons)
      width += button->GetPreferredSize().width();
    return width;
  }

  // What to capture without selecting anything. A narrow page loses the hint
  // first and then the labels.
  void LayoutBar() {
    CaptureButton* const buttons[] = {full_page_button_, visible_button_,
                                      leave_};
    const bool show = !hidden_ && state_ == State::kCrosshairs;
    for (auto* button : buttons)
      button->SetVisible(show);
    bar_ = hint_ = {};
    if (!show) {
      bar_card_->Place(bar_, hint_);
      return;
    }
    const int room = width() - kBarInset * 2;
    const int text = hint_width_;
    int lead = text + kHintPadding * 2;
    full_page_button_->SetLabelShown(true);
    visible_button_->SetLabelShown(true);
    if (CardWidth(buttons) + lead > room) {
      lead = 0;
      const bool labels = CardWidth(buttons) <= room;
      full_page_button_->SetLabelShown(labels);
      visible_button_->SetLabelShown(labels);
    }
    const int left = std::max(0, (width() - CardWidth(buttons) - lead) / 2);
    bar_ = PlaceCard(buttons, gfx::Point(left, kBarInset), lead);
    if (lead) {
      hint_ = gfx::Rect(left + kCardPadding + kHintPadding, kBarInset, text,
                        kCardHeight);
    }
    bar_card_->Place(bar_, hint_);
  }

  // What to do with the selection: below it, or above or inside it when there
  // is no room.
  void LayoutActions() {
    std::vector<CaptureButton*> buttons;
    const bool show = !hidden_ && state_ == State::kSelected && !pressed_;
    for (CaptureButton* button : {close_.get(), copy_.get(), primary_.get()}) {
      if (button) {
        button->SetVisible(show);
        buttons.push_back(button);
      }
    }
    actions_ = {};
    SchedulePaint();
    if (!show) {
      actions_card_->Place(actions_, {});
      return;
    }
    const int card = CardWidth(buttons);
    const int x =
        std::clamp(selection_.right() - card, 0, std::max(0, width() - card));
    int y = selection_.bottom() + kActionsGap;
    if (y + kCardHeight > height()) {
      y = selection_.y() - kActionsGap - kCardHeight;
      if (y < 0)
        y = std::max(0, selection_.bottom() - kActionsGap - kCardHeight);
    }
    actions_ = PlaceCard(buttons, gfx::Point(x, y), 0);
    actions_card_->Place(actions_, {});
  }

  void PaintHover(gfx::Canvas* canvas) {
    const float radius = style().control_radius;
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(SkColorSetA(style().accent, kHoverFill));
    canvas->DrawRoundRect(hover_shown_, radius, flags);
    flags.setStyle(cc::PaintFlags::kStroke_Style);
    flags.setStrokeWidth(kOutline);
    flags.setColor(style().accent);
    gfx::RectF outline = hover_shown_;
    outline.Inset(kOutline / 2);
    canvas->DrawRoundRect(outline, radius, flags);
  }

  void PaintSelection(gfx::Canvas* canvas) {
    if (selection_.IsEmpty())
      return;
    cc::PaintFlags outline;
    outline.setAntiAlias(true);
    outline.setStyle(cc::PaintFlags::kStroke_Style);
    outline.setStrokeWidth(kOutline);
    outline.setColor(style().accent);
    canvas->DrawRect(gfx::RectF(selection_), outline);
    PaintSize(canvas);
    if (state_ != State::kSelected)
      return;
    // Like the thumb of the interface's sliders.
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    const gfx::RectF r(selection_);
    for (const gfx::PointF& point :
         {r.origin(), r.top_center(), r.top_right(), r.left_center(),
          r.right_center(), r.bottom_left(), r.bottom_center(),
          r.bottom_right()}) {
      flags.setColor(style().border);
      canvas->DrawCircle(point, kHandleRadius + 1, flags);
      flags.setColor(style().background);
      canvas->DrawCircle(point, kHandleRadius, flags);
      flags.setColor(style().accent);
      canvas->DrawCircle(point, kHandleDot, flags);
    }
  }

  // The size of the picture in pixels, above the selection's top left corner,
  // or inside it when something else is there.
  void PaintSize(gfx::Canvas* canvas) {
    const float scale = layer()->device_scale_factor();
    const std::u16string size = base::StrCat(
        {base::NumberToString16(
             static_cast<int>(std::lround(selection_.width() * scale))),
         u" \u00D7 ",
         base::NumberToString16(
             static_cast<int>(std::lround(selection_.height() * scale)))});
    const gfx::FontList font;
    const gfx::Size label(gfx::GetStringWidth(size, font) + kSizePadding * 2,
                          font.GetHeight() + kSizePadding);
    gfx::Rect place(gfx::Point(std::clamp(selection_.x(), 0,
                                          std::max(0, width() - label.width())),
                               selection_.y() - kSizeGap - label.height()),
                    label);
    if (place.y() < 0 || place.Intersects(actions_)) {
      const gfx::Vector2d inside(kActionsGap, kActionsGap);
      place.set_origin(selection_.origin() + inside);
      if (!selection_.Contains(place) || place.Intersects(actions_))
        return;
    }
    PaintCard(canvas, place, style().control_radius, style(),
              gfx::ShadowValue::MakeMdShadowValues(kCardElevation));
    canvas->DrawStringRectWithFlags(size, font, style().text, place,
                                    gfx::Canvas::TEXT_ALIGN_CENTER);
  }

  const PageCaptureOptions options_;
  base::RepeatingCallback<void(gfx::Point)> hover_;
  base::RepeatingCallback<void(gfx::Rect, PageCaptureAction)> region_;
  base::RepeatingClosure full_page_;
  base::RepeatingClosure cancel_;
  const gfx::FontList font_;
  int hint_width_ = 0;
  raw_ptr<CaptureCard> bar_card_ = nullptr;
  raw_ptr<CaptureCard> actions_card_ = nullptr;
  raw_ptr<CaptureButton> full_page_button_ = nullptr;
  raw_ptr<CaptureButton> visible_button_ = nullptr;
  raw_ptr<CaptureButton> leave_ = nullptr;
  raw_ptr<CaptureButton> close_ = nullptr;
  raw_ptr<CaptureButton> copy_ = nullptr;
  raw_ptr<CaptureButton> primary_ = nullptr;
  State state_ = State::kCrosshairs;
  Grip grip_ = Grip::kNone;
  bool hidden_ = false;
  bool pressed_ = false;
  bool moved_ = false;
  bool pointer_inside_ = false;
  gfx::Point press_;
  gfx::Rect origin_;
  gfx::Rect selection_;
  gfx::Rect bar_;
  gfx::Rect hint_;
  gfx::Rect actions_;
  std::optional<gfx::Rect> hover_target_;
  bool hover_visible_ = false;
  gfx::RectF hover_shown_;
  gfx::RectF hover_from_;
  gfx::RectF hover_to_;
  // Runs only for the 100 ms transition after a hover change.
  gfx::LinearAnimation hover_animation_{
      kHoverTransition, gfx::LinearAnimation::kDefaultFrameRate, this};
};
BEGIN_METADATA(CaptureOverlayView)
END_METADATA

PageCaptureUI::PageCaptureUI(
    content::WebContents& contents,
    PageCaptureOptions options,
    base::RepeatingCallback<void(gfx::Point)> hover,
    base::RepeatingCallback<void(gfx::Rect, PageCaptureAction)> region,
    base::RepeatingClosure full_page,
    base::RepeatingClosure cancel) {
  auto overlay = std::make_unique<CaptureOverlayView>(
      options, std::move(hover), std::move(region), std::move(full_page),
      std::move(cancel));
  overlay_ = overlay.get();
  widget_ = std::make_unique<views::Widget>();
  views::Widget::InitParams params(
      views::Widget::InitParams::CLIENT_OWNS_WIDGET,
      views::Widget::InitParams::TYPE_CONTROL);
  params.parent = contents.GetNativeView();
  params.child = true;
  params.opacity = views::Widget::InitParams::WindowOpacity::kTranslucent;
  params.name = "KryptonPageCapture";
  params.bounds = gfx::Rect(contents.GetViewBounds().size());
  widget_->Init(std::move(params));
  widget_->SetContentsView(std::move(overlay));
  widget_->ShowInactive();
  widget_->StackAtTop();
  overlay_->Appear();
  // Esc and the selection shortcuts. The destructor drops `keys_` first.
  keys_ = PageCaptureKeys::Create(
      contents.GetNativeView(),
      base::BindRepeating(&CaptureOverlayView::HandleKey,
                          base::Unretained(overlay_.get())));
}

PageCaptureUI::~PageCaptureUI() {
  keys_.reset();
  overlay_ = nullptr;
  widget_.reset();
}

void PageCaptureUI::SetHover(std::optional<gfx::Rect> bounds) {
  overlay_->SetHover(bounds);
}

void PageCaptureUI::SetFullPageUnavailable(const std::u16string& reason) {
  overlay_->SetFullPageUnavailable(reason);
}

void PageCaptureUI::Hide() {
  overlay_->HideOverlay();
  widget_->Hide();
}
}  // namespace krypton_ui
