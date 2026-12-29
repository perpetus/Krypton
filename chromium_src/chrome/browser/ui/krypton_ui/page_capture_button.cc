// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/page_capture_button.h"

#include <utility>

#include "cc/paint/paint_flags.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/highlight_path_generator.h"

namespace krypton_ui {
namespace {

constexpr int kFontSize = 14;
constexpr int kPadding = 12;
constexpr int kIconGap = 8;
constexpr SkAlpha kSubtleHover = 0x16;
constexpr SkAlpha kSubtlePressed = 0x0C;
constexpr SkAlpha kAccentHover = 0xE6;
constexpr SkAlpha kAccentPressed = 0xCC;
constexpr SkAlpha kDisabled = 0x5C;

}  // namespace

gfx::FontList CaptureFont() {
  const gfx::FontList font;
  return font.DeriveWithSizeDelta(kFontSize - font.GetFontSize());
}

CaptureButton::CaptureButton(PressedCallback callback,
                             Kind kind,
                             CaptureIcon icon,
                             std::u16string label,
                             std::u16string tooltip,
                             const DialogStyle& style)
    : Button(std::move(callback)),
      kind_(kind),
      icon_(icon),
      label_(std::move(label)),
      style_(style),
      font_(CaptureFont()) {
  // Clicking must not move keyboard focus out of the page.
  SetRequestFocusOnPress(false);
  SetTooltipText(tooltip);
  GetViewAccessibility().SetName(label_.empty() ? tooltip : label_);
  views::InstallRoundRectHighlightPathGenerator(this, gfx::Insets(),
                                                style.control_radius);
}

CaptureButton::~CaptureButton() = default;

void CaptureButton::SetLabelShown(bool shown) {
  if (std::exchange(label_shown_, shown) != shown) {
    PreferredSizeChanged();
  }
}

gfx::Size CaptureButton::CalculatePreferredSize(
    const views::SizeBounds& available_size) const {
  return gfx::Size(has_label() ? kPadding * 2 + kCaptureIconSize + kIconGap +
                                     gfx::GetStringWidth(label_, font_)
                               : kHeight,
                   kHeight);
}

void CaptureButton::PaintButtonContents(gfx::Canvas* canvas) {
  const bool pressed = GetState() == STATE_PRESSED;
  const bool hovered = pressed || GetState() == STATE_HOVERED;
  SkColor fill = SK_ColorTRANSPARENT;
  SkColor border = SK_ColorTRANSPARENT;
  SkColor text = style_.text;
  switch (kind_) {
    case Kind::kSubtle:
      if (hovered) {
        fill =
            SkColorSetA(style_.text, pressed ? kSubtlePressed : kSubtleHover);
      }
      break;
    case Kind::kStandard:
      fill = hovered ? style_.button_hover : style_.button;
      border = style_.button_border;
      break;
    case Kind::kAccent:
      fill = hovered ? color_utils::AlphaBlend(
                           style_.accent, style_.background,
                           pressed ? kAccentPressed : kAccentHover)
                     : style_.accent;
      text = style_.accent_text;
      break;
  }

  canvas->SaveLayerAlpha(GetEnabled() ? 0xFF : kDisabled);
  const float radius = style_.control_radius;
  gfx::RectF bounds(GetLocalBounds());
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  if (fill != SK_ColorTRANSPARENT) {
    flags.setColor(fill);
    canvas->DrawRoundRect(bounds, radius, flags);
  }
  if (border != SK_ColorTRANSPARENT) {
    flags.setStyle(cc::PaintFlags::kStroke_Style);
    flags.setStrokeWidth(1);
    flags.setColor(border);
    bounds.Inset(0.5f);
    canvas->DrawRoundRect(bounds, radius, flags);
  }

  const int left = has_label() ? kPadding : (width() - kCaptureIconSize) / 2;
  PaintCaptureIcon(
      *canvas, icon_,
      gfx::PointF(GetMirroredXWithWidthInView(left, kCaptureIconSize),
                  (height() - kCaptureIconSize) / 2.f),
      text);
  if (has_label()) {
    const int start = left + kCaptureIconSize + kIconGap;
    canvas->DrawStringRectWithFlags(
        label_, font_, text,
        GetMirroredRect(gfx::Rect(start, 0, width() - start, height())),
        gfx::Canvas::DefaultCanvasTextAlignment());
  }
  canvas->Restore();
}

BEGIN_METADATA(CaptureButton)
END_METADATA

}  // namespace krypton_ui
