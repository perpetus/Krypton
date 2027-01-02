#include "chrome/browser/krypton_agent/page_picture.h"

#include "chrome/browser/krypton_agent/page_reader.h"
#include "components/paint_preview/common/mojom/paint_preview_types.mojom.h"
#include "content/public/browser/render_widget_host_view.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rect_conversions.h"

namespace krypton_agent {

page_content_annotations::PageContentScreenshotService::RequestParams PictureOf(
    const gfx::Rect& area,
    const content::RenderWidgetHostView& view,
    bool whole_page) {
  using paint_preview::mojom::ClipCoordOverride;
  const float scale = view.GetDeviceScaleFactor();
  const auto start = whole_page ? ClipCoordOverride::kNone
                                : ClipCoordOverride::kScrollOffset;
  return {.clip_rect = gfx::ScaleToEnclosingRect(area, scale),
          .scale_factor = 1.0 / scale,
          .clip_x_coord_override = start,
          .clip_y_coord_override = start,
          .redaction_params = {},
          .max_per_capture_bytes = kMaxPaintPreviewRecordingBytes};
}

}  // namespace krypton_agent
