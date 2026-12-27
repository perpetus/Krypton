// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_FRAME_VIEW_LINUX_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_FRAME_VIEW_LINUX_H_

#include "base/memory/weak_ptr.h"
#include "chrome/browser/ui/krypton_ui/frame_view.h"
#include "ui/base/metadata/metadata_header_macros.h"

namespace krypton_ui {

class WindowSession;

// A Linux window draws its own shadow, outline and resize edges, in a band
// around the client area that the module fills. The band is gone while the
// window is maximized or full screen, and has no shadow while it is tiled.
class FrameViewLinux final : public FrameView {
  METADATA_HEADER(FrameViewLinux, FrameView)

 public:
  FrameViewLinux(BrowserWidget* widget,
                 BrowserView* view,
                 base::WeakPtr<WindowSession> session);
  ~FrameViewLinux() override;

  // FrameView:
  int GetTopInset(bool restored) const override;
  gfx::Insets RestoredMirroredFrameBorderInsets() const override;
  gfx::Insets GetInputInsets() const override;
  SkRRect GetRestoredClipRegion() const override;
  int GetTranslucentTopAreaHeight() const override;
  gfx::RoundedCornersF GetWindowRoundedCorners() const override;
  gfx::Rect GetBoundsForClientView() const override;
  int NonClientHitTest(const gfx::Point& point) override;
  void OnPaint(gfx::Canvas* canvas) override;

 private:
  float RestoredCornerRadius() const;
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_FRAME_VIEW_LINUX_H_
