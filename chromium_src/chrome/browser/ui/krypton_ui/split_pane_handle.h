// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_SPLIT_PANE_HANDLE_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_SPLIT_PANE_HANDLE_H_

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/timer/timer.h"
#include "chrome/browser/ui/krypton_ui/split_page_host.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/view.h"

namespace krypton_ui {

class SplitPill;

// Three dots beside a page's bar. Under the pointer they open a column of
// buttons that take the page out of the split, add one next to it, or move it.
class SplitPaneHandle final : public views::View {
  METADATA_HEADER(SplitPaneHandle, views::View)

 public:
  explicit SplitPaneHandle(base::WeakPtr<SplitPageHost> host);
  ~SplitPaneHandle() override;

  void SetTab(KrTabId tab) { tab_ = tab; }
  void SetColors(SkColor surface, SkColor ink, SkColor shadow);
  // The bar draws the dots itself when they're on it.
  void SetShowsDots(bool shows);
  // Returns the bounds for a handle at `zone` whose buttons stay inside
  // `area`. All are in the parent's coordinates.
  [[nodiscard]] gfx::Rect Place(gfx::Rect zone, gfx::Rect area);
  // While a page moves its handle keeps the pointer, but nothing shows.
  void SetDragging(bool dragging);

  // views::View:
  void OnMouseEntered(const ui::MouseEvent& event) override;
  void OnMouseExited(const ui::MouseEvent& event) override;
  void Layout(PassKey) override;

  static void PaintDots(gfx::Canvas& canvas, gfx::Rect zone, SkColor ink);

 private:
  void OnPaint(gfx::Canvas* canvas) override;
  void VisibilityChanged(views::View* starting_from, bool visible) override;
  void Open();
  void Close();
  void Hide();
  void Run(SplitAction action, const views::View* source, int event_flags);
  [[nodiscard]] gfx::Rect Bounds() const;

  const base::WeakPtr<SplitPageHost> host_;
  raw_ptr<SplitPill> pill_ = nullptr;
  KrTabId tab_ = 0;
  gfx::Rect zone_;
  gfx::Rect pill_bounds_;
  SkColor ink_ = SK_ColorBLACK;
  bool shows_dots_ = true;
  bool open_ = false;
  bool dragging_ = false;
  base::OneShotTimer linger_;
  base::WeakPtrFactory<SplitPaneHandle> weak_factory_{this};
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_SPLIT_PANE_HANDLE_H_
