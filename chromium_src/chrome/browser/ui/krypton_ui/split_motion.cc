// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/split_motion.h"

#include <memory>

#include "chrome/browser/ui/krypton_ui/split_chrome_style.h"
#include "ui/compositor/compositor.h"
#include "ui/compositor/layer.h"
#include "ui/compositor/layer_animation_element.h"
#include "ui/compositor/layer_animator.h"
#include "ui/compositor/scoped_layer_animation_settings.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/geometry/transform.h"
#include "ui/views/view.h"

namespace krypton_ui {
namespace {

// Where a part shows now, which a running motion may have moved.
gfx::RectF Shown(const ui::Layer& layer) {
  gfx::RectF shown =
      layer.transform().MapRect(gfx::RectF(gfx::SizeF(layer.size())));
  shown.Offset(layer.bounds().OffsetFromOrigin());
  return shown;
}

}  // namespace

struct SplitMotion::Part {
  std::unique_ptr<views::ViewTracker> view;
  gfx::RectF shown;
};

bool SplitMotionAllowed(views::View& view) {
  auto* layer = view.layer();
  auto* compositor = layer ? layer->GetCompositor() : nullptr;
  return compositor && compositor->IsVisible() &&
         compositor->animations_are_enabled() &&
         gfx::Animation::ShouldRenderRichAnimation() &&
         !gfx::Animation::PrefersReducedMotion();
}

SplitMotion::SplitMotion() = default;
SplitMotion::~SplitMotion() = default;

void SplitMotion::Capture(const std::vector<views::View*>& parts) {
  parts_.clear();
  for (auto* view : parts) {
    if (view && view->layer() && view->GetVisible() &&
        !view->size().IsEmpty()) {
      parts_.push_back(
          {std::make_unique<views::ViewTracker>(view), Shown(*view->layer())});
    }
  }
}

void SplitMotion::Play() {
  for (const auto& part : parts_) {
    auto* view = part.view->view();
    if (!view || !view->layer()) {
      continue;
    }
    auto* layer = view->layer();
    layer->GetAnimator()->StopAnimatingProperty(
        ui::LayerAnimationElement::TRANSFORM);
    layer->SetTransform(gfx::Transform());
    const gfx::RectF place(layer->bounds());
    if (!view->GetVisible() || place.IsEmpty() || place == part.shown ||
        !SplitMotionAllowed(*view)) {
      continue;
    }
    gfx::Transform start;
    start.Translate(part.shown.x() - place.x(), part.shown.y() - place.y());
    start.Scale(part.shown.width() / place.width(),
                part.shown.height() / place.height());
    layer->SetTransform(start);
    ui::ScopedLayerAnimationSettings settings(layer->GetAnimator());
    settings.SetTransitionDuration(split_style::kPageMotion);
    settings.SetTweenType(gfx::Tween::EASE_OUT);
    layer->SetTransform(gfx::Transform());
  }
  parts_.clear();
}

}  // namespace krypton_ui
