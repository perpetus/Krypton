// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/library_player.h"

#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/krypton_ui/native_window.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "net/base/filename_util.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/gfx/geometry/rect_conversions.h"
#include "ui/gfx/geometry/rounded_corners_f.h"
#include "ui/views/controls/native/native_view_host.h"
#include "ui/views/controls/webview/webview.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"

namespace krypton_ui {

// A page that shows the video and nothing else: no menu, downloads, new pages
// or dropped files.
class LibraryPlayer::View final : public views::WebView {
  METADATA_HEADER(View, views::WebView)

 public:
  explicit View(Profile& profile) : views::WebView(&profile) {}

  // content::WebContentsDelegate:
  bool HandleContextMenu(content::RenderFrameHost& frame,
                         const content::ContextMenuParams& params) override {
    return true;
  }
  void CanDownload(const GURL& url,
                   const std::string& method,
                   base::OnceCallback<void(bool)> callback) override {
    std::move(callback).Run(false);
  }
  bool CanDragEnter(content::WebContents* source,
                    const content::DropData& data,
                    blink::DragOperationsMask operations) override {
    return false;
  }
};

BEGIN_METADATA(LibraryPlayer, View)
END_METADATA

std::unique_ptr<LibraryPlayer> LibraryPlayer::Create(
    views::Widget& frame,
    void* owner,
    Profile& profile,
    const base::FilePath& path) {
  std::unique_ptr<LibraryPlayer> player(new LibraryPlayer(frame, profile));
  if (!KeepAboveWindow(player->widget_.get(), owner)) {
    return nullptr;
  }
  auto* contents = player->view_->GetWebContents();
  player->Observe(contents);
  player->view_->LoadInitialURL(net::FilePathToFileURL(path),
                                views::WebView::HttpsUpgradePolicy::kNoUpgrade);
  return player;
}

LibraryPlayer::LibraryPlayer(views::Widget& frame, Profile& profile)
    : frame_(frame), widget_(std::make_unique<views::Widget>()) {
  views::Widget::InitParams params(
      views::Widget::InitParams::CLIENT_OWNS_WIDGET,
      views::Widget::InitParams::TYPE_POPUP);
  params.parent = frame.GetNativeView();
  params.activatable = views::Widget::InitParams::Activatable::kNo;
  params.opacity = views::Widget::InitParams::WindowOpacity::kTranslucent;
  params.shadow_type = views::Widget::InitParams::ShadowType::kNone;
  params.name = "KryptonLibraryPlayer";
  widget_->Init(std::move(params));
  view_ = widget_->SetContentsView(std::make_unique<View>(profile));
  frame_moves_.Observe(&frame);
}

LibraryPlayer::~LibraryPlayer() {
  Observe(nullptr);
  view_ = nullptr;
}

void LibraryPlayer::Place(const gfx::RectF& bounds, float radius) {
  if (!widget_) {
    return;
  }
  bounds_ = bounds;
  Reposition();
  view_->holder()->SetNativeViewCornerRadii(gfx::RoundedCornersF(radius));
  if (!widget_->IsVisible()) {
    // A page in a hidden window doesn't play.
    widget_->SetOpacity(0.0f);
    widget_->ShowInactive();
    widget_->StackAtTop();
  }
}

void LibraryPlayer::Reposition() {
  if (const auto origin = ReadNativeClientOrigin(&*frame_); origin && widget_) {
    widget_->SetBounds(
        gfx::ToEnclosingRect(bounds_ + origin->OffsetFromOrigin()));
  }
}

void LibraryPlayer::Reveal(bool painted) {
  if (widget_ && painted) {
    widget_->SetOpacity(1.0f);
  }
}

void LibraryPlayer::MediaStartedPlaying(const MediaPlayerInfo& info,
                                        const content::MediaPlayerId& id) {
  if (std::exchange(started_, true)) {
    return;
  }
  web_contents()->GetPrimaryMainFrame()->InsertVisualStateCallback(
      base::BindOnce(&LibraryPlayer::Reveal, weak_factory_.GetWeakPtr()));
}

void LibraryPlayer::OnWidgetBoundsChanged(views::Widget* widget,
                                          const gfx::Rect& bounds) {
  Reposition();
}

void LibraryPlayer::OnWidgetDestroying(views::Widget* widget) {
  frame_moves_.Reset();
  Observe(nullptr);
  view_ = nullptr;
  widget_.reset();
}

}  // namespace krypton_ui
