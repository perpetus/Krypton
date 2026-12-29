// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_PAGE_CAPTURE_ICONS_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_PAGE_CAPTURE_ICONS_H_

#include "third_party/skia/include/core/SkColor.h"

namespace gfx {
class Canvas;
class PointF;
}  // namespace gfx

namespace krypton_ui {

inline constexpr int kCaptureIconSize = 16;

enum class CaptureIcon { kFullPage, kVisibleArea, kCopy, kSave, kClose };

// Draws the icon with its top left corner at `origin`.
void PaintCaptureIcon(gfx::Canvas& canvas,
                      CaptureIcon icon,
                      const gfx::PointF& origin,
                      SkColor color);

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_PAGE_CAPTURE_ICONS_H_
