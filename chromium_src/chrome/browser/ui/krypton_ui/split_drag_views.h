// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_SPLIT_DRAG_VIEWS_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_SPLIT_DRAG_VIEWS_H_

#include <string>

#include "base/memory/weak_ptr.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/views/view.h"

class SkBitmap;
namespace content {
class WebContents;
}

namespace krypton_ui {

// The place that a page or tab takes when the user drops it.
class SplitPlaceholder final : public views::View {
  METADATA_HEADER(SplitPlaceholder, views::View)

 public:
  SplitPlaceholder();
  ~SplitPlaceholder() override;

  void SetStyle(SkColor accent, float radius);

 private:
  void OnPaint(gfx::Canvas* canvas) override;

  SkColor accent_ = SK_ColorBLUE;
  float radius_ = 0;
};

// What follows the pointer: a small picture of the page, or its icon and title
// while there is none.
class SplitDragGhost final : public views::View {
  METADATA_HEADER(SplitDragGhost, views::View)

 public:
  SplitDragGhost();
  ~SplitDragGhost() override;

  // `picture` asks the page for one; a tab from the sidebar shows its title.
  void SetPage(content::WebContents& page, bool picture);
  void SetColors(SkColor surface, SkColor ink, SkColor shadow);
  // Moves the ghost beside the pointer, in the parent's coordinates.
  void Follow(gfx::Point point);

 private:
  void OnPaint(gfx::Canvas* canvas) override;
  void SetPicture(uint64_t request, const SkBitmap& picture);
  [[nodiscard]] gfx::Size CardSize() const;

  gfx::ImageSkia picture_;
  gfx::ImageSkia icon_;
  std::u16string title_;
  gfx::FontList font_;
  // Measured once per title. The ghost moves with every step of the pointer.
  int title_width_ = 0;
  gfx::Point point_;
  SkColor surface_ = SK_ColorWHITE;
  SkColor ink_ = SK_ColorBLACK;
  SkColor shadow_ = SK_ColorTRANSPARENT;
  uint64_t request_ = 0;
  base::WeakPtrFactory<SplitDragGhost> weak_factory_{this};
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_SPLIT_DRAG_VIEWS_H_
