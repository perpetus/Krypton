// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_SPLIT_CHROME_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_SPLIT_CHROME_H_

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "chrome/browser/ui/krypton_ui/split_page_host.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect.h"

class MultiContentsView;
namespace content {
class WebContents;
}
namespace views {
struct ProposedLayout;
class View;
}  // namespace views

namespace krypton_ui {

class NativeBackdrop;
class SplitDragGhost;
class SplitPageBar;
class SplitPaneHandle;
class SplitPlaceholder;

// The browser's own parts around the pages of a split: a bar over each page, a
// handle beside it, and what shows while the user moves a page. The pages
// belong to the split's controller, which names them by their container's slot.
class SplitChrome final {
 public:
  static constexpr size_t kSlots = 4;

  struct Pane {
    size_t slot = 0;
    // The bar and the page under it.
    gfx::Rect bounds;
    // Whether it is the page the user works in.
    bool selected = false;
  };

  SplitChrome(MultiContentsView& view, base::WeakPtr<SplitPageHost> host);
  ~SplitChrome();
  SplitChrome(const SplitChrome&) = delete;
  SplitChrome& operator=(const SplitChrome&) = delete;

  // The parts of a pane.
  [[nodiscard]] static gfx::Rect BarBounds(gfx::Rect pane);
  [[nodiscard]] static gfx::Rect PageBounds(gfx::Rect pane);
  // Where the bar of a slot is now.
  [[nodiscard]] gfx::Rect BarBoundsInScreen(size_t slot) const;

  void Bind(size_t slot, KrTabId tab, content::WebContents& contents);
  // Forgets the page of a slot.
  void Unbind(size_t slot);
  void SetPageColor(KrTabId tab, uint32_t color);
  void SetFullAddress(bool full);
  void SetTheme(const NativeBackdrop& theme, float radius);

  // Adds every part to `layout`. Parts that `panes` don't need hide. `gap` is
  // what lies between two pages.
  void Append(std::span<const Pane> panes,
              gfx::Rect available,
              int gap,
              bool handles,
              std::optional<gfx::Rect> place,
              views::ProposedLayout& layout);
  // Keeps the handles and the moving page over the pages.
  void Raise();
  [[nodiscard]] SkColor ink() const { return ink_; }
  void Hide();

  // The user moves `page`. `picture` asks for a picture of it.
  void BeginDrag(content::WebContents& page, bool picture);
  // `point` is in the view's coordinates.
  void MoveDrag(gfx::Point point);
  void EndDrag();
  // The bar of a page that moves hides with the page.
  void SetMoving(size_t slot, bool moving);

  // The parts that glide to a new place, with the pages.
  void AddMovingParts(std::vector<views::View*>& parts) const;

 private:
  const raw_ref<MultiContentsView> view_;
  const base::WeakPtr<SplitPageHost> host_;
  std::array<raw_ptr<SplitPageBar>, kSlots> bars_{};
  std::array<raw_ptr<SplitPaneHandle>, kSlots> handles_{};
  raw_ptr<SplitPlaceholder> placeholder_ = nullptr;
  raw_ptr<SplitDragGhost> ghost_ = nullptr;
  float radius_ = 0;
  bool full_address_ = false;
  SkColor surface_ = SK_ColorWHITE;
  SkColor ink_ = SK_ColorBLACK;
  SkColor shadow_ = SK_ColorTRANSPARENT;
  SkColor accent_ = SK_ColorTRANSPARENT;
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_SPLIT_CHROME_H_
