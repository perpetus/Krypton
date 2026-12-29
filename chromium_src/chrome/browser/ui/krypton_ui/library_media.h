// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_LIBRARY_MEDIA_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_LIBRARY_MEDIA_H_

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <vector>

#include "base/files/file_path.h"
#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "base/timer/timer.h"
#include "chrome/browser/ui/krypton_ui/include/krypton_ui/abi/core/types.h"
#include "chrome/browser/ui/krypton_ui/media_files.h"
#include "chrome/browser/ui/krypton_ui/media_pictures.h"
#include "components/prefs/pref_change_registrar.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/size.h"

struct KrLibraryMediaView;
struct KrShellUI;

class BrowserWindowInterface;
class Profile;
namespace ui {
class MenuModel;
}

namespace krypton_ui {

class LibraryPlayer;
class NativeImages;
class WindowSession;

// A copy of KrLibraryMediaView.
struct LibraryMediaView {
  LibraryMediaView();
  LibraryMediaView(LibraryMediaView&&);
  LibraryMediaView& operator=(LibraryMediaView&&);
  ~LibraryMediaView();

  // Nothing when the record doesn't make sense.
  [[nodiscard]] static std::optional<LibraryMediaView> Copy(
      const KrLibraryMediaView* view);

  std::vector<KrLibraryItemId> items;
  int item_pixels = 0;
  KrLibraryItemId preview = 0;
  gfx::Size preview_box;
  gfx::RectF player;
  float player_radius = 0;
  // A native window, which this never follows.
  uintptr_t player_owner = 0;
};

// The Library's Media section: the pictures and videos in the user's own
// folders. It looks for them only after the user turned the section on, and
// only while the section is open.
class LibraryMedia {
 public:
  LibraryMedia(BrowserWindowInterface& browser,
               WindowSession& session,
               NativeImages& images);
  LibraryMedia(const LibraryMedia&) = delete;
  LibraryMedia& operator=(const LibraryMedia&) = delete;
  ~LibraryMedia();

  void Initialize();
  void SetVisible(bool visible);
  // A picture or a video finished downloading, or was removed.
  void DownloadsChanged();
  void SetView(LibraryMediaView view);
  void SetScale(float scale);
  // `item` is 0 for the section itself.
  void Command(KrLibraryItemId item, uint32_t command);
  [[nodiscard]] std::unique_ptr<ui::MenuModel> CreateMenu(KrLibraryItemId item);

  // Ids of the Library's other sections never look like these.
  [[nodiscard]] static bool Owns(KrLibraryItemId item);

 private:
  class ItemMenu;
  class SectionMenu;
  struct Row {
    KrLibraryItemId id = 0;
    MediaFile file;
    MediaPictures::Picture picture;
    // The row after this one, or 0.
    KrLibraryItemId before = 0;
  };

  [[nodiscard]] const KrShellUI* Api() const;
  [[nodiscard]] Profile& profile() const;
  [[nodiscard]] bool Enabled() const;
  // The interface asks for the pictures it needs.
  [[nodiscard]] bool AsksForPictures() const;
  void ChoiceChanged();
  void PublishSection();
  void Scan();
  void ScanFinished(std::vector<MediaFile> files);
  void Publish(std::vector<MediaFile> files);
  void Clear();
  void ReleasePictures();
  void UpdatePictures();
  void UpdatePlayer();
  void PictureChanged(const base::FilePath& path);
  void PreviewReady(const base::FilePath& path, KrImageId image);
  [[nodiscard]] bool Send(const Row& row) const;
  [[nodiscard]] const Row* Find(KrLibraryItemId item) const;

  const raw_ref<BrowserWindowInterface> browser_;
  const raw_ref<WindowSession> session_;
  PrefChangeRegistrar prefs_;
  bool visible_ = false;
  bool scanning_ = false;
  // Something changed since the running scan began.
  bool scan_again_ = false;

  std::map<base::FilePath, Row> rows_;
  // The published rows, newest first.
  std::vector<KrLibraryItemId> order_;
  // The interface missed a row, so the next list is sent whole.
  bool resend_ = false;
  uint64_t next_id_ = 1;

  LibraryMediaView view_;
  float scale_ = 1;
  // The file and the size that the preview has now.
  KrLibraryItemId previewed_ = 0;
  gfx::Size previewed_box_;
  MediaPictures pictures_;
  // Lets the Library close with its pictures.
  base::OneShotTimer release_;
  KrLibraryItemId played_ = 0;
  std::unique_ptr<LibraryPlayer> player_;
  base::WeakPtrFactory<LibraryMedia> weak_factory_{this};
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_LIBRARY_MEDIA_H_
