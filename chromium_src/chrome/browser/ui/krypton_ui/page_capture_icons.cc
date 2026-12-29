// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/page_capture_icons.h"

#include "cc/paint/paint_flags.h"
#include "third_party/skia/include/core/SkMatrix.h"
#include "third_party/skia/include/core/SkPath.h"
#include "third_party/skia/include/core/SkPathBuilder.h"
#include "third_party/skia/include/core/SkRRect.h"
#include "third_party/skia/include/core/SkRect.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/point_f.h"

namespace krypton_ui {
namespace {

constexpr float kStroke = 1.1f;

void AddBox(SkPathBuilder& path,
            float x,
            float y,
            float width,
            float height,
            float radius) {
  path.addRRect(SkRRect::MakeRectXY(SkRect::MakeXYWH(x, y, width, height),
                                    radius, radius));
}

void AddLine(SkPathBuilder& path, SkPoint from, SkPoint to) {
  path.moveTo(from);
  path.lineTo(to);
}

void AddCorner(SkPathBuilder& path, SkPoint from, SkPoint corner, SkPoint to) {
  path.moveTo(from);
  path.lineTo(corner);
  path.lineTo(to);
}

// On a 16 unit square, for a thin outline.
SkPath Outline(CaptureIcon icon) {
  SkPathBuilder path;
  switch (icon) {
    case CaptureIcon::kFullPage:
      // A page with an arrow from its top to its bottom.
      AddBox(path, 2.5f, 1.5f, 11, 13, 2);
      AddLine(path, {8, 4.5f}, {8, 11.5f});
      AddCorner(path, {6, 6.4f}, {8, 4.4f}, {10, 6.4f});
      AddCorner(path, {6, 9.6f}, {8, 11.6f}, {10, 9.6f});
      break;
    case CaptureIcon::kVisibleArea:
      // What a frame's four corners hold.
      AddCorner(path, {1.8f, 5}, {1.8f, 1.8f}, {5, 1.8f});
      AddCorner(path, {11, 1.8f}, {14.2f, 1.8f}, {14.2f, 5});
      AddCorner(path, {14.2f, 11}, {14.2f, 14.2f}, {11, 14.2f});
      AddCorner(path, {5, 14.2f}, {1.8f, 14.2f}, {1.8f, 11});
      AddBox(path, 4.8f, 4.8f, 6.4f, 6.4f, 1.2f);
      break;
    case CaptureIcon::kCopy:
      AddBox(path, 5.5f, 1.5f, 8, 10, 1.8f);
      path.moveTo(3, 4.4f);
      path.lineTo(3, 11.8f);
      path.quadTo(3, 14.5f, 5.7f, 14.5f);
      path.lineTo(10.4f, 14.5f);
      break;
    case CaptureIcon::kSave:
      AddLine(path, {8, 1.8f}, {8, 10.6f});
      AddCorner(path, {4.4f, 7.1f}, {8, 10.7f}, {11.6f, 7.1f});
      AddLine(path, {3, 14}, {13, 14});
      break;
    case CaptureIcon::kClose:
      AddLine(path, {3.2f, 3.2f}, {12.8f, 12.8f});
      AddLine(path, {12.8f, 3.2f}, {3.2f, 12.8f});
      break;
  }
  return path.detach();
}

}  // namespace

void PaintCaptureIcon(gfx::Canvas& canvas,
                      CaptureIcon icon,
                      const gfx::PointF& origin,
                      SkColor color) {
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setStyle(cc::PaintFlags::kStroke_Style);
  flags.setStrokeWidth(kStroke);
  flags.setStrokeCap(cc::PaintFlags::kRound_Cap);
  flags.setStrokeJoin(cc::PaintFlags::kRound_Join);
  flags.setColor(color);
  canvas.DrawPath(
      Outline(icon).makeTransform(SkMatrix::Translate(origin.x(), origin.y())),
      flags);
}

}  // namespace krypton_ui
