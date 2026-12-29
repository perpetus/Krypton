// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/split_button.h"

#include <utility>

#include "base/numerics/safe_conversions.h"
#include "cc/paint/paint_flags.h"
#include "chrome/browser/ui/krypton_ui/split_chrome_style.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/paint_vector_icon.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/views/accessibility/view_accessibility.h"

namespace krypton_ui {

SkColor SplitInk(SkColor ink, float share) {
  return SkColorSetA(ink, base::ClampRound<U8CPU>(SkColorGetA(ink) * share));
}

SplitButton::SplitButton(PressedCallback callback,
                         SplitGlyph glyph,
                         const std::u16string& name)
    : views::Button(std::move(callback)), glyph_(glyph) {
  SetFocusBehavior(FocusBehavior::ACCESSIBLE_ONLY);
  SetRequestFocusOnPress(false);
  SetAnimateOnStateChange(true);
  SetAnimationDuration(split_style::kButtonFade);
  SetPreferredSize(
      gfx::Size(split_style::kButtonSize, split_style::kButtonSize));
  SetTooltipText(name);
  GetViewAccessibility().SetName(name);
}

SplitButton::~SplitButton() = default;

void SplitButton::SetInk(SkColor ink) {
  if (std::exchange(ink_, ink) != ink) {
    SchedulePaint();
  }
}

void SplitButton::SetGlyph(SplitGlyph glyph, const std::u16string& name) {
  if (std::exchange(glyph_, glyph) == glyph) {
    return;
  }
  SetTooltipText(name);
  GetViewAccessibility().SetName(name);
  SchedulePaint();
}

void SplitButton::PaintButtonContents(gfx::Canvas* canvas) {
  const bool enabled = GetState() != STATE_DISABLED;
  const float fill =
      GetState() == STATE_PRESSED
          ? split_style::kPressedFill
          : static_cast<float>(hover_animation().GetCurrentValue()) *
                split_style::kHoverFill;
  if (enabled && fill > 0) {
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(SplitInk(ink_, fill));
    canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()),
                          split_style::kButtonRadius, flags);
  }
  gfx::ScopedCanvas scoped(canvas);
  canvas->Translate(gfx::Vector2d((width() - split_style::kIconSize) / 2,
                                  (height() - split_style::kIconSize) / 2));
  gfx::PaintVectorIcon(
      canvas, SplitIcon(glyph_), split_style::kIconSize,
      SplitInk(ink_, split_style::kIconOpacity *
                         (enabled ? 1 : split_style::kDisabledOpacity)));
}

void SplitButton::StateChanged(ButtonState old_state) {
  views::Button::StateChanged(old_state);
  SchedulePaint();
}

BEGIN_METADATA(SplitButton)
END_METADATA

}  // namespace krypton_ui
