// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_SPLIT_PAGE_BAR_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_SPLIT_PAGE_BAR_H_

#include <cstdint>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "chrome/browser/ui/krypton_ui/split_page_host.h"
#include "content/public/browser/web_contents_observer.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/gfx/animation/linear_animation.h"
#include "ui/views/animation/animation_delegate_views.h"
#include "ui/views/view.h"

namespace krypton_ui {

class SplitAddressButton;
class SplitButton;

// The bar at the top of one page of a split. It takes the colour of the top of
// its page.
class SplitPageBar final : public views::View,
                           public views::AnimationDelegateViews,
                           public content::WebContentsObserver {
  METADATA_HEADER(SplitPageBar, views::View)

 public:
  explicit SplitPageBar(base::WeakPtr<SplitPageHost> host);
  ~SplitPageBar() override;

  [[nodiscard]] KrTabId tab() const { return tab_; }

  void SetPage(KrTabId tab, content::WebContents* contents);
  // Whether its page is the one the user works in.
  void SetActive(bool active);
  void SetFullAddress(bool full);
  // The colours of a page that doesn't say its own.
  void SetSurface(SkColor surface, SkColor ink);
  // The opaque colour of the top of the page, or 0 while it's unknown.
  void SetPageColor(uint32_t color);
  // The corners it shares with the page's card, and what it leaves at its end
  // for the page's handle.
  void SetShape(float radius, int end_inset);

  // views::View:
  bool OnMousePressed(const ui::MouseEvent& event) override;
  bool OnMouseDragged(const ui::MouseEvent& event) override;
  void OnMouseReleased(const ui::MouseEvent& event) override;
  void OnMouseCaptureLost() override;
  void Layout(PassKey) override;
  void OnBoundsChanged(const gfx::Rect& previous_bounds) override;

  // views::AnimationDelegateViews:
  void AnimationProgressed(const gfx::Animation* animation) override;
  void AnimationEnded(const gfx::Animation* animation) override;

 private:
  void OnPaint(gfx::Canvas* canvas) override;

  // content::WebContentsObserver:
  void DidStartLoading() override;
  void DidStopLoading() override;
  void DidStartNavigation(content::NavigationHandle* navigation) override;
  void DidFinishNavigation(content::NavigationHandle* navigation) override;
  void NavigationEntriesDeleted() override;

  void Refresh();
  void ApplyColors();
  void FadeTo(SkColor surface);
  void Run(SplitAction action, const views::View* source, int event_flags);
  [[nodiscard]] SkColor Surface() const;

  const base::WeakPtr<SplitPageHost> host_;
  raw_ptr<SplitButton> back_ = nullptr;
  raw_ptr<SplitButton> forward_ = nullptr;
  raw_ptr<SplitButton> reload_ = nullptr;
  raw_ptr<SplitButton> copy_ = nullptr;
  raw_ptr<SplitAddressButton> address_ = nullptr;
  raw_ptr<SplitButton> site_ = nullptr;
  raw_ptr<SplitButton> layout_ = nullptr;
  raw_ptr<SplitButton> remove_ = nullptr;

  KrTabId tab_ = 0;
  bool active_ = false;
  bool full_address_ = false;
  float radius_ = 0;
  int end_inset_ = 0;
  SkColor surface_ = SK_ColorWHITE;
  SkColor ink_ = SK_ColorBLACK;
  // The ink the bar shows now, which follows the page's colour.
  SkColor shown_ink_ = SK_ColorBLACK;
  uint32_t page_color_ = 0;
  SkColor from_ = SK_ColorWHITE;
  SkColor to_ = SK_ColorWHITE;
  gfx::LinearAnimation fade_{this};
  gfx::Point press_;
  bool pressed_ = false;
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_SPLIT_PAGE_BAR_H_
