// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_LIBRARY_PLAYER_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_LIBRARY_PLAYER_H_

#include <memory>

#include "base/files/file_path.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "content/public/browser/web_contents_observer.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/views/widget/widget_observer.h"

class Profile;

namespace views {
class Widget;
}

namespace krypton_ui {

// Plays one of the user's own videos over the Library's preview, with the
// controls that the browser gives a video file. It never takes the keyboard,
// and stays invisible until the video runs, so that the still picture beneath
// it doesn't flash.
class LibraryPlayer final : public content::WebContentsObserver,
                            public views::WidgetObserver {
 public:
  // The video is a window of `frame`, right above `owner`. Null where no
  // window can be put above another.
  static std::unique_ptr<LibraryPlayer> Create(views::Widget& frame,
                                               void* owner,
                                               Profile& profile,
                                               const base::FilePath& path);
  LibraryPlayer(const LibraryPlayer&) = delete;
  LibraryPlayer& operator=(const LibraryPlayer&) = delete;
  ~LibraryPlayer() override;

  // `bounds` is in the frame's client DIPs.
  void Place(const gfx::RectF& bounds, float radius);

 private:
  class View;

  LibraryPlayer(views::Widget& frame, Profile& profile);

  void Reposition();
  void Reveal(bool painted);

  // content::WebContentsObserver:
  void MediaStartedPlaying(const MediaPlayerInfo& info,
                           const content::MediaPlayerId& id) override;

  // views::WidgetObserver:
  void OnWidgetBoundsChanged(views::Widget* widget,
                             const gfx::Rect& bounds) override;
  void OnWidgetDestroying(views::Widget* widget) override;

  const raw_ref<views::Widget> frame_;
  std::unique_ptr<views::Widget> widget_;
  raw_ptr<View> view_ = nullptr;
  gfx::RectF bounds_;
  bool started_ = false;
  base::ScopedObservation<views::Widget, views::WidgetObserver> frame_moves_{
      this};
  base::WeakPtrFactory<LibraryPlayer> weak_factory_{this};
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_LIBRARY_PLAYER_H_
