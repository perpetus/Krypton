// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_MEDIA_PICTURES_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_MEDIA_PICTURES_H_

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ref.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/ui/krypton_ui/include/krypton_ui/abi/core/types.h"
#include "chrome/browser/ui/krypton_ui/media_files.h"
#include "ui/gfx/geometry/size.h"

namespace data_decoder {
class DataDecoder;
}

namespace krypton_ui {

class DownloadIconLoader;
class NativeImages;

// Pictures of the Library's media files: small ones for the grid, a few at a
// time and only for files in view, and one large one for the preview. A file
// is read by the system's own thumbnail process or by a sandboxed decoder,
// never by the browser's process.
class MediaPictures {
 public:
  struct Picture {
    KrImageId image = 0;
    // The file's icon, because it has no picture.
    bool icon = false;
  };
  // A small picture is ready, or was let go.
  using Changed = base::RepeatingCallback<void(const base::FilePath&)>;
  // The large picture, or 0 when there is none.
  using PreviewReady =
      base::RepeatingCallback<void(const base::FilePath&, KrImageId)>;

  MediaPictures(NativeImages& images, Changed changed, PreviewReady preview);
  MediaPictures(const MediaPictures&) = delete;
  MediaPictures& operator=(const MediaPictures&) = delete;
  ~MediaPictures();

  // Loads pictures of `files`, in order and at most `pixels` long, and lets go
  // of older ones. Files that aren't here anymore are no longer waited for.
  void Show(std::vector<MediaFile> files, int pixels, float scale);
  // Loads the large picture of `file`, at most `box` in pixels.
  void ShowPreview(const MediaFile& file, gfx::Size box);
  void HidePreview();
  void Clear();

  [[nodiscard]] Picture Find(const MediaFile& file) const;

 private:
  struct Entry {
    Picture picture;
    base::Time modified;
    uint64_t used = 0;
  };
  // Ways to get a picture, tried in order.
  enum class Source { kSystem, kDecoder, kIcon };
  // One file on its way to a picture.
  struct Load {
    Load();
    Load(Load&&);
    Load& operator=(Load&&);
    ~Load();

    MediaFile file;
    gfx::Size box;
    bool preview = false;
    // Which grid or preview it's for. A later one drops the result.
    uint64_t serial = 0;
    // The next one last.
    std::vector<Source> sources;
    // The picture is the file's icon.
    bool icon = false;
  };

  void StartNext();
  [[nodiscard]] bool Current(const Load& load) const;
  // Takes the result of the source tried last, and tries the next if empty.
  void Advance(Load load, const SkBitmap& bitmap);
  void Decode(Load load, const std::string& bytes);
  void FinishThumbnail(const Load& load, KrImageId image);
  void FinishPreview(const Load& load, KrImageId image);
  void DropOld();
  [[nodiscard]] KrImageId Publish(const SkBitmap& bitmap);

  const raw_ref<NativeImages> images_;
  const Changed changed_;
  const PreviewReady preview_ready_;

  std::vector<MediaFile> wanted_;
  int pixels_ = 0;
  float scale_ = 1;
  uint64_t grid_serial_ = 1;
  std::map<base::FilePath, Entry> entries_;
  // Files of the grid that are being loaded now.
  std::vector<base::FilePath> loading_;
  uint64_t uses_ = 0;

  uint64_t preview_serial_ = 1;
  KrImageId preview_image_ = 0;

  scoped_refptr<base::SequencedTaskRunner> system_runner_;
  std::unique_ptr<data_decoder::DataDecoder> decoder_;
  std::unique_ptr<DownloadIconLoader> icons_;
  base::WeakPtrFactory<MediaPictures> weak_factory_{this};
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_MEDIA_PICTURES_H_
