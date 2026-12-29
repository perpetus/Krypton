// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/split_drag_views.h"

#include <algorithm>
#include <memory>
#include <utility>

#include "base/functional/bind.h"
#include "base/numerics/safe_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/bind_post_task.h"
#include "cc/paint/paint_flags.h"
#include "chrome/browser/ui/krypton_ui/split_button.h"
#include "chrome/browser/ui/krypton_ui/split_chrome_style.h"
#include "components/favicon/content/content_favicon_driver.h"
#include "components/viz/common/frame_sinks/copy_output_result.h"
#include "content/public/browser/render_widget_host_view.h"
#include "content/public/browser/web_contents.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "third_party/skia/include/core/SkPath.h"
#include "third_party/skia/include/core/SkRRect.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/compositor/layer.h"
#include "ui/display/screen.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/gfx/image/image.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/gfx/shadow_value.h"
#include "ui/gfx/skia_paint_util.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/widget/widget.h"

namespace krypton_ui {
namespace {

constexpr int kFaviconSize = 16;
constexpr int kTitlePadding = 10;
constexpr int kTitleGap = 8;
constexpr base::TimeDelta kPictureTimeout = base::Milliseconds(750);

void MakePassive(views::View& view) {
  view.SetPaintToLayer();
  view.layer()->SetFillsBoundsOpaquely(false);
  view.SetFocusBehavior(views::View::FocusBehavior::NEVER);
  view.SetCanProcessEventsWithinSubtree(false);
  view.GetViewAccessibility().SetIsIgnored(true);
}

}  // namespace

SplitPlaceholder::SplitPlaceholder() {
  MakePassive(*this);
}

SplitPlaceholder::~SplitPlaceholder() = default;

void SplitPlaceholder::SetStyle(SkColor accent, float radius) {
  if (accent_ != accent || radius_ != radius) {
    accent_ = accent;
    radius_ = radius;
    SchedulePaint();
  }
}

void SplitPlaceholder::OnPaint(gfx::Canvas* canvas) {
  gfx::RectF card(GetLocalBounds());
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(SplitInk(accent_, split_style::kPlaceFill));
  canvas->DrawRoundRect(card, radius_, flags);
  card.Inset(split_style::kDragOutline / 2);
  flags.setStyle(cc::PaintFlags::kStroke_Style);
  flags.setStrokeWidth(split_style::kDragOutline);
  flags.setColor(accent_);
  canvas->DrawRoundRect(
      card, std::max(0.f, radius_ - split_style::kDragOutline / 2), flags);
}

BEGIN_METADATA(SplitPlaceholder)
END_METADATA

SplitDragGhost::SplitDragGhost() {
  MakePassive(*this);
}

SplitDragGhost::~SplitDragGhost() = default;

void SplitDragGhost::SetPage(content::WebContents& page, bool picture) {
  title_ = page.GetTitle();
  if (title_.empty()) {
    title_ = base::UTF8ToUTF16(page.GetVisibleURL().host());
  }
  title_width_ = gfx::GetStringWidth(title_, font_);
  const auto* driver = favicon::ContentFaviconDriver::FromWebContents(&page);
  icon_ = driver ? driver->GetFavicon().AsImageSkia() : gfx::ImageSkia();
  picture_ = gfx::ImageSkia();
  const uint64_t request = ++request_;
  SchedulePaint();
  auto* view = picture ? page.GetRenderWidgetHostView() : nullptr;
  if (!view || !view->IsSurfaceAvailableForCopy()) {
    return;
  }
  // Fill the card's width. What is too tall for it is cut off when drawing.
  const auto visible = view->GetVisibleViewportSize();
  const float scale = display::Screen::Get()
                          ->GetDisplayNearestView(GetWidget()->GetNativeView())
                          .device_scale_factor();
  if (visible.IsEmpty()) {
    return;
  }
  const int width = base::ClampRound(split_style::kGhostWidth * scale);
  const gfx::Size output(
      width, std::max(1, base::ClampRound(static_cast<float>(width) *
                                          visible.height() / visible.width())));
  view->CopyFromSurface(
      gfx::Rect(), output, kPictureTimeout,
      base::BindPostTaskToCurrentDefault(base::BindOnce(
          [](base::WeakPtr<SplitDragGhost> self, uint64_t request,
             const content::CopyFromSurfaceResult& result) {
            if (self && result.has_value()) {
              self->SetPicture(request, result->bitmap);
            }
          },
          weak_factory_.GetWeakPtr(), request)));
}

void SplitDragGhost::SetPicture(uint64_t request, const SkBitmap& picture) {
  if (request != request_ || picture.drawsNothing()) {
    return;
  }
  picture_ = gfx::ImageSkia::CreateFrom1xBitmap(picture);
  Follow(point_);
  SchedulePaint();
}

void SplitDragGhost::SetColors(SkColor surface, SkColor ink, SkColor shadow) {
  surface_ = surface;
  ink_ = ink;
  shadow_ = shadow;
  SchedulePaint();
}

void SplitDragGhost::Follow(gfx::Point point) {
  point_ = point;
  gfx::Rect card(point + gfx::Vector2d(split_style::kGhostOffset,
                                       split_style::kGhostOffset),
                 CardSize());
  card.Outset(split_style::kGhostShadow);
  SetBoundsRect(card);
}

gfx::Size SplitDragGhost::CardSize() const {
  if (!picture_.isNull()) {
    return {split_style::kGhostWidth, split_style::kGhostHeight};
  }
  const int icon = icon_.isNull() ? 0 : kFaviconSize + kTitleGap;
  const int text = std::min(title_width_, split_style::kGhostTitleWidth);
  return {2 * kTitlePadding + icon + text, split_style::kBarHeight};
}

void SplitDragGhost::OnPaint(gfx::Canvas* canvas) {
  gfx::RectF card(GetLocalBounds());
  card.Inset(split_style::kGhostShadow);
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(surface_);
  flags.setLooper(gfx::CreateShadowDrawLooper({gfx::ShadowValue(
      gfx::Vector2d(0, 4), split_style::kGhostShadow, shadow_)}));
  canvas->DrawRoundRect(card, split_style::kGhostRadius, flags);
  if (!picture_.isNull()) {
    gfx::ScopedCanvas scoped(canvas);
    canvas->ClipPath(SkPath::RRect(SkRRect::MakeRectXY(
                         gfx::RectFToSkRect(card), split_style::kGhostRadius,
                         split_style::kGhostRadius)),
                     /*do_anti_alias=*/true);
    const int height =
        base::ClampRound(card.width() * picture_.height() / picture_.width());
    canvas->DrawImageInt(picture_, 0, 0, picture_.width(), picture_.height(),
                         base::ClampRound(card.x()), base::ClampRound(card.y()),
                         base::ClampRound(card.width()), height, true);
    return;
  }
  gfx::Rect text = gfx::ToEnclosedRect(card);
  text.Inset(gfx::Insets::VH(0, kTitlePadding));
  if (!icon_.isNull()) {
    canvas->DrawImageInt(icon_, 0, 0, icon_.width(), icon_.height(), text.x(),
                         text.CenterPoint().y() - kFaviconSize / 2,
                         kFaviconSize, kFaviconSize, true);
    text.Inset(gfx::Insets::TLBR(0, kFaviconSize + kTitleGap, 0, 0));
  }
  canvas->DrawStringRectWithFlags(
      title_, font_, ink_, text,
      gfx::Canvas::TEXT_ALIGN_LEFT | gfx::Canvas::NO_SUBPIXEL_RENDERING);
}

BEGIN_METADATA(SplitDragGhost)
END_METADATA

}  // namespace krypton_ui
