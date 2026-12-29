// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_SPLIT_DIVIDER_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_SPLIT_DIVIDER_H_

#include <cstddef>
#include <cstdint>

#include "base/memory/weak_ptr.h"
#include "chrome/browser/ui/krypton_ui/split_page_host.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/gfx/animation/slide_animation.h"
#include "ui/views/animation/animation_delegate_views.h"
#include "ui/views/view.h"

namespace krypton_ui {

// The gap between two pages of a split. It resizes them, and shows a short line
// under the pointer.
class SplitDivider final : public views::View,
                           public views::AnimationDelegateViews {
  METADATA_HEADER(SplitDivider, views::View)

 public:
  SplitDivider(base::WeakPtr<SplitPageHost> host, size_t index);
  ~SplitDivider() override;

  void Update(KrDividerBounds bounds,
              bool rtl,
              KrSplitGroupId group,
              uint64_t revision);
  void SetInk(SkColor ink);

  // views::View:
  void OnMouseEntered(const ui::MouseEvent& event) override;
  void OnMouseExited(const ui::MouseEvent& event) override;
  bool OnMousePressed(const ui::MouseEvent& event) override;
  bool OnMouseDragged(const ui::MouseEvent& event) override;
  void OnMouseReleased(const ui::MouseEvent& event) override;
  void OnMouseCaptureLost() override;
  ui::Cursor GetCursor(const ui::MouseEvent& event) override;
  bool OnKeyPressed(const ui::KeyEvent& event) override;

  // views::AnimationDelegateViews:
  void AnimationProgressed(const gfx::Animation* animation) override;

 private:
  void OnPaint(gfx::Canvas* canvas) override;
  void ShowLine();
  bool Resize(const ui::MouseEvent& event, bool complete);
  // The room the divider can move in.
  [[nodiscard]] float Extent() const;

  const base::WeakPtr<SplitPageHost> host_;
  const size_t index_;
  KrDividerBounds bounds_{};
  gfx::SlideAnimation line_{this};
  SkColor ink_ = SK_ColorBLACK;
  bool rtl_ = false;
  bool dragging_ = false;
  bool resized_ = false;
  float pending_weight_ = 0.5f;
  KrSplitGroupId group_ = 0;
  uint64_t revision_ = 0;
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_SPLIT_DIVIDER_H_
