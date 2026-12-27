// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/frame_view_linux.h"

#include <utility>

#include "chrome/browser/ui/krypton_ui/browser_adapter.h"
#include "chrome/browser/ui/krypton_ui/frame_material.h"
#include "chrome/browser/ui/krypton_ui/window_session.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/browser_widget.h"
#include "third_party/skia/include/core/SkRRect.h"
#include "ui/base/hit_test.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/insets_f.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/rounded_corners_f.h"
#include "ui/gfx/shadow_value.h"
#include "ui/views/layout/layout_provider.h"
#include "ui/views/widget/widget_delegate.h"
#include "ui/views/window/frame_view_utils_linux.h"

namespace krypton_ui {
namespace {

// How far outside the window its edges can still be grabbed.
constexpr int kResizeBorder = 10;
// How far along an edge, from the window's corner, it resizes diagonally.
constexpr int kResizeCorner = 8;

gfx::ShadowValues ShadowOf(bool active) {
  return gfx::ShadowValue::MakeMdShadowValues(
      views::LayoutProvider::Get()->GetShadowElevationMetric(
          active ? views::Emphasis::kMaximum : views::Emphasis::kMedium));
}

}  // namespace

FrameViewLinux::FrameViewLinux(BrowserWidget* widget,
                               BrowserView* view,
                               base::WeakPtr<WindowSession> session)
    : FrameView(widget, view, std::move(session)) {}

FrameViewLinux::~FrameViewLinux() = default;

int FrameViewLinux::GetTopInset(bool restored) const {
  return restored || !IsFrameCondensed()
             ? RestoredMirroredFrameBorderInsets().top()
             : 0;
}

gfx::Insets FrameViewLinux::RestoredMirroredFrameBorderInsets() const {
  // The active window's larger shadow, so that activation moves nothing. The
  // shadow is as wide on the left as on the right, so there is nothing to
  // mirror. A window that can hold the module can always draw its shadow.
  return views::GetRestoredFrameBorderInsetsLinux(
      /*showing_shadow=*/true, /*default_border=*/gfx::Insets(),
      browser_widget()->tiled() ? gfx::ShadowValues() : ShadowOf(true),
      gfx::Insets(kResizeBorder));
}

gfx::Insets FrameViewLinux::GetInputInsets() const {
  return gfx::Insets(IsFrameCondensed() ? 0 : kResizeBorder);
}

SkRRect FrameViewLinux::GetRestoredClipRegion() const {
  return views::GetRestoredClipRegion(
      gfx::RectF(GetLocalBounds()),
      gfx::InsetsF(RestoredMirroredFrameBorderInsets()),
      gfx::RoundedCornersF(RestoredCornerRadius()));
}

int FrameViewLinux::GetTranslucentTopAreaHeight() const {
  // A see-through window has no part that the system may leave undrawn behind.
  return FrameMaterialOf(browser_widget()) == FrameMaterial::kTransparent
             ? height()
             : 0;
}

gfx::RoundedCornersF FrameViewLinux::GetWindowRoundedCorners() const {
  return gfx::RoundedCornersF(IsFrameCondensed() ? 0 : RestoredCornerRadius());
}

gfx::Rect FrameViewLinux::GetBoundsForClientView() const {
  auto bounds = GetLocalBounds();
  if (!IsFrameCondensed()) {
    bounds.Inset(RestoredMirroredFrameBorderInsets());
  }
  return bounds;
}

int FrameViewLinux::NonClientHitTest(const gfx::Point& point) {
  if (!GetLocalBounds().Contains(point)) {
    return HTNOWHERE;
  }
  // The module handles captions inside its own surfaces.
  if (const auto client = GetBoundsForClientView(); client.Contains(point)) {
    const auto* view = GetBrowserView();
    const auto* adapter = view ? view->krypton_ui() : nullptr;
    return adapter && adapter->MovesWindowAt(
                          gfx::PointF(point - client.OffsetFromOrigin()))
               ? HTCAPTION
               : HTCLIENT;
  }
  const auto* delegate = browser_widget()->widget_delegate();
  const auto border = RestoredMirroredFrameBorderInsets();
  return GetHTComponentForFrame(point, border, border.top() + kResizeCorner,
                                border.left() + kResizeCorner,
                                delegate && delegate->CanResize());
}

void FrameViewLinux::OnPaint(gfx::Canvas* canvas) {
  if (IsFrameCondensed()) {
    return;
  }
  const bool tiled = browser_widget()->tiled();
  const bool active = ShouldPaintAsActive();
  views::PaintRestoredFrameBorderLinux(
      *canvas, *this, /*frame_background=*/nullptr, GetRestoredClipRegion(),
      /*showing_shadow=*/true, active, RestoredMirroredFrameBorderInsets(),
      tiled ? gfx::ShadowValues() : ShadowOf(active), tiled);
}

float FrameViewLinux::RestoredCornerRadius() const {
  // Null while the window is being torn down.
  const auto* view = GetBrowserView();
  const auto* adapter = view ? view->krypton_ui() : nullptr;
  return adapter && !browser_widget()->tiled() ? adapter->WindowCornerRadius()
                                               : 0;
}

BEGIN_METADATA(FrameViewLinux)
END_METADATA

}  // namespace krypton_ui
