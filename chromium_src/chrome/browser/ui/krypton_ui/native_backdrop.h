// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_NATIVE_BACKDROP_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_NATIVE_BACKDROP_H_

#include <memory>
#include <optional>
#include <vector>

#include "cc/paint/paint_flags.h"
#include "third_party/skia/include/core/SkRRect.h"
#include "krypton_ui/abi.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/size.h"
#include "ui/views/background.h"

class BrowserView;
class MultiContentsView;

namespace krypton_ui {

// Paints only data resolved by the module, in the same client-DIP coordinates
// as its islands. No design tokens or private module headers cross the seam.
class NativeBackdrop final : public views::Background {
 public:
  NativeBackdrop();
  ~NativeBackdrop() override;
  [[nodiscard]] bool Set(const KrWindowBackdrop& backdrop);
  void Paint(gfx::Canvas* canvas, views::View* view) const override;
  // ARGB outline of a split's focused page; transparent draws none.
  [[nodiscard]] KrColor pane_outline() const { return pane_outline_; }
  // The frame shows the platform's system backdrop instead of the theme.
  [[nodiscard]] bool transparent() const { return transparent_; }
  [[nodiscard]] bool wants_native_material() const {
    return wants_native_material_;
  }
  [[nodiscard]] bool native_material_active() const {
    return native_material_active_;
  }
  [[nodiscard]] bool SetNativeMaterialActive(bool active);
  [[nodiscard]] KrColor base() const { return base_; }
  // The restored window's own corners in DIPs, where the browser draws them.
  [[nodiscard]] float window_corner_radius() const {
    return window_corner_radius_;
  }
  // The module's Agent panel, in BrowserView coordinates: this rounded area
  // has the color `fill`, or stays transparent without one so the panel's
  // backdrop behind the browser's content shows through. An empty rectangle
  // paints the whole frame. Returns whether it changed.
  [[nodiscard]] bool SetHole(const gfx::RectF& rect,
                             float radius,
                             std::optional<KrColor> fill = std::nullopt);
  // Whether a part of the frame has to be transparent.
  [[nodiscard]] bool has_hole() const {
    return !hole_.isEmpty() && !hole_fill_;
  }

  [[nodiscard]] KrColor glance_button() const { return glance_button_; }
  [[nodiscard]] KrColor glance_button_hover() const {
    return glance_button_hover_;
  }
  [[nodiscard]] KrColor glance_button_icon() const {
    return glance_button_icon_;
  }
  [[nodiscard]] KrColor glance_shadow() const { return glance_shadow_; }
  [[nodiscard]] KrColor glance_button_shadow() const {
    return glance_button_shadow_;
  }

 private:
  void PaintFrame(gfx::Canvas* canvas, views::View* view) const;
  void Rebuild(gfx::Size size) const;
  KrColor base_ = 0;
  KrColor pane_outline_ = 0;
  KrColor glance_button_ = 0;
  KrColor glance_button_hover_ = 0;
  KrColor glance_button_icon_ = 0;
  KrColor glance_shadow_ = 0;
  KrColor glance_button_shadow_ = 0;

  std::vector<KrGradientLayer> layers_;
  cc::PaintFlags grain_;
  mutable std::vector<cc::PaintFlags> paints_;
  mutable gfx::Size cached_size_;
  mutable bool dirty_ = true;
  bool transparent_ = false;
  bool wants_native_material_ = false;
  bool native_material_active_ = false;
  KrColor window_material_tint_ = 0;
  float window_corner_radius_ = 0;
  SkRRect hole_ = SkRRect::MakeEmpty();
  std::optional<KrColor> hole_fill_;
};

// Four small sibling layers cover the page's corner ears without masking any
// ancestor of its native surface. BrowserAdapter owns their window lifetime.
class PageCornerOverlays final {
 public:
  PageCornerOverlays(BrowserView& browser, const NativeBackdrop& backdrop);
  ~PageCornerOverlays();
  PageCornerOverlays(const PageCornerOverlays&) = delete;
  PageCornerOverlays& operator=(const PageCornerOverlays&) = delete;

  void Update(MultiContentsView& contents, bool enabled, float top_radius,
              float bottom_radius);
  void BackdropChanged();

 private:
  struct State;
  std::unique_ptr<State> state_;
};
}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_NATIVE_BACKDROP_H_
