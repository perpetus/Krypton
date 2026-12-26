// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/frame_view.h"

#include <utility>

#include "base/numerics/safe_conversions.h"
#include "chrome/browser/ui/krypton_ui/native_window.h"
#include "chrome/browser/ui/krypton_ui/window_session.h"
#include "chrome/browser/ui/views/frame/browser_widget.h"
#include "ui/base/hit_test.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/views/window/client_view.h"

namespace krypton_ui {

FrameView::FrameView(BrowserWidget* widget,
                     BrowserView* view,
                     base::WeakPtr<WindowSession> session)
    : BrowserFrameView(widget, view), session_(std::move(session)) {}

FrameView::~FrameView() = default;

int FrameView::GetTopInset(bool restored) const {
  return 0;
}

void FrameView::UpdateThrobber(bool running) {
  // Tab loading state is published through the module's tab/navigation ports.
}

void FrameView::UpdateMinimumSize() {
  if (!session_) {
    return;
  }
  const auto& geometry = session_->geometry();
  const gfx::Size minimum(base::ClampCeil<int>(geometry.minimum_width()),
                          base::ClampCeil<int>(geometry.minimum_height()));
  if (minimum != minimum_) {
    minimum_ = minimum;
    browser_widget()->OnSizeConstraintsChanged();
  }
}

gfx::Size FrameView::GetMinimumSize() const {
  auto minimum = minimum_;
  if (auto* client = browser_widget()->client_view()) {
    minimum.SetToMax(client->GetMinimumSize());
  }
  return GetWindowBoundsForClientBounds(gfx::Rect(minimum)).size();
}

gfx::Rect FrameView::GetBoundsForClientView() const {
  return GetLocalBounds();
}

gfx::Rect FrameView::GetWindowBoundsForClientBounds(
    const gfx::Rect& client_bounds) const {
  return WindowBoundsForClient(browser_widget(), client_bounds);
}

int FrameView::NonClientHitTest(const gfx::Point& point) {
  // The module sees the window's input first and has already handled captions
  // and resizing.
  return GetLocalBounds().Contains(point) ? HTCLIENT : HTNOWHERE;
}

BEGIN_METADATA(FrameView)
END_METADATA

}  // namespace krypton_ui
