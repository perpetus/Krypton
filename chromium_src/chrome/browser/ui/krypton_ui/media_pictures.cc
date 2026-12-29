// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/media_pictures.h"

#include <algorithm>
#include <string>
#include <utility>

#include "base/containers/span.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/task/thread_pool.h"
#include "chrome/browser/ui/krypton_ui/download_files.h"
#include "chrome/browser/ui/krypton_ui/native_images.h"
#include "services/data_decoder/public/cpp/data_decoder.h"
#include "services/data_decoder/public/cpp/decode_image.h"
#include "skia/ext/image_operations.h"
#include "third_party/blink/public/common/mime_util/mime_util.h"
#include "ui/base/models/image_model.h"
#include "ui/gfx/image/image.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/gfx/image/image_skia_rep.h"

namespace krypton_ui {
namespace {

// Pictures being made at once.
constexpr size_t kLoads = 3;
// Pictures kept once they have scrolled out of view.
constexpr size_t kKept = 48;
// Larger files than this keep their icon.
constexpr size_t kMaxFileBytes = 64 * 1024 * 1024;
constexpr int kBytesPerPixel = 4;
// How much larger than needed the decoder may leave a picture on each side.
constexpr int kSpareScale = 2;
// The icon that stands in for a large picture, in DIPs.
constexpr int kPreviewIcon = 128;

std::string ReadPicture(const base::FilePath& path) {
  std::string bytes;
  return base::ReadFileToStringWithMaxSize(path, &bytes, kMaxFileBytes)
             ? bytes
             : std::string();
}

// `size` made to fit `box`. Never larger than it was.
gfx::Size FitInside(const gfx::Size& size, const gfx::Size& box) {
  const float fit =
      std::min({1.0f, static_cast<float>(box.width()) / size.width(),
                static_cast<float>(box.height()) / size.height()});
  return gfx::Size(std::max(1, static_cast<int>(size.width() * fit + 0.5f)),
                   std::max(1, static_cast<int>(size.height() * fit + 0.5f)));
}

SkBitmap Shrink(const SkBitmap& source, const gfx::Size& box) {
  if (source.drawsNothing()) {
    return {};
  }
  const gfx::Size size =
      FitInside(gfx::Size(source.width(), source.height()), box);
  if (size.width() == source.width() && size.height() == source.height()) {
    return source;
  }
  SkBitmap result = skia::ImageOperations::Resize(
      source, skia::ImageOperations::RESIZE_BEST, size.width(), size.height());
  result.setImmutable();
  return result;
}

SkBitmap LoadSystemPictureIn(const base::FilePath& path, const gfx::Size& box) {
  return Shrink(LoadSystemPicture(path, std::max(box.width(), box.height())),
                box);
}

}  // namespace

MediaPictures::MediaPictures(NativeImages& images,
                             Changed changed,
                             PreviewReady preview)
    : images_(images),
      changed_(std::move(changed)),
      preview_ready_(std::move(preview)) {}

MediaPictures::~MediaPictures() {
  Clear();
}

MediaPictures::Load::Load() = default;
MediaPictures::Load::Load(Load&&) = default;
MediaPictures::Load& MediaPictures::Load::operator=(Load&&) = default;
MediaPictures::Load::~Load() = default;

void MediaPictures::Show(std::vector<MediaFile> files,
                         int pixels,
                         float scale) {
  if (pixels != pixels_) {
    // The window moved to a display with another scale, or the grid changed.
    ++grid_serial_;
    loading_.clear();
    for (const auto& [path, entry] : std::exchange(entries_, {})) {
      changed_.Run(path);
      images_->Release(entry.picture.image);
    }
  }
  wanted_ = std::move(files);
  pixels_ = pixels;
  scale_ = scale;
  for (const auto& file : wanted_) {
    if (const auto entry = entries_.find(file.path); entry != entries_.end()) {
      entry->second.used = ++uses_;
    }
  }
  DropOld();
  StartNext();
}

void MediaPictures::ShowPreview(const MediaFile& file, gfx::Size box) {
  Load load;
  load.file = file;
  load.box = box;
  load.preview = true;
  load.serial = ++preview_serial_;
  load.sources = {Source::kIcon};
  if (!file.online) {
    load.sources.push_back(Source::kSystem);
    if (blink::IsSupportedImageMimeType(file.mime)) {
      load.sources.push_back(Source::kDecoder);
    }
  }
  Advance(std::move(load), {});
}

void MediaPictures::HidePreview() {
  ++preview_serial_;
  images_->Release(std::exchange(preview_image_, 0));
}

void MediaPictures::Clear() {
  HidePreview();
  ++grid_serial_;
  loading_.clear();
  wanted_.clear();
  for (const auto& [path, entry] : std::exchange(entries_, {})) {
    images_->Release(entry.picture.image);
  }
  // The sandboxed process and the thread end with these.
  decoder_.reset();
  icons_.reset();
  system_runner_.reset();
}

MediaPictures::Picture MediaPictures::Find(const MediaFile& file) const {
  const auto entry = entries_.find(file.path);
  return entry != entries_.end() && entry->second.modified == file.modified
             ? entry->second.picture
             : Picture();
}

void MediaPictures::StartNext() {
  for (const auto& file : wanted_) {
    if (loading_.size() >= kLoads) {
      return;
    }
    const auto entry = entries_.find(file.path);
    if ((entry != entries_.end() && entry->second.modified == file.modified) ||
        std::ranges::contains(loading_, file.path)) {
      continue;
    }
    loading_.push_back(file.path);
    Load load;
    load.file = file;
    load.box = gfx::Size(pixels_, pixels_);
    load.serial = grid_serial_;
    load.sources = {Source::kIcon};
    if (!file.online) {
      if (blink::IsSupportedImageMimeType(file.mime)) {
        load.sources.push_back(Source::kDecoder);
      }
      load.sources.push_back(Source::kSystem);
    }
    Advance(std::move(load), {});
  }
}

bool MediaPictures::Current(const Load& load) const {
  return load.serial == (load.preview ? preview_serial_ : grid_serial_);
}

void MediaPictures::Advance(Load load, const SkBitmap& bitmap) {
  if (!Current(load)) {
    return;
  }
  if (!bitmap.drawsNothing() || load.sources.empty()) {
    const KrImageId image = Publish(bitmap);
    if (load.preview) {
      FinishPreview(load, image);
    } else {
      FinishThumbnail(load, image);
    }
    return;
  }
  const Source source = load.sources.back();
  load.sources.pop_back();
  load.icon = source == Source::kIcon;
  const base::FilePath path = load.file.path;
  const gfx::Size box = load.box;
  switch (source) {
    case Source::kSystem:
      if (!system_runner_) {
        system_runner_ = CreatePictureRunner();
      }
      system_runner_->PostTaskAndReplyWithResult(
          FROM_HERE, base::BindOnce(&LoadSystemPictureIn, path, box),
          base::BindOnce(&MediaPictures::Advance, weak_factory_.GetWeakPtr(),
                         std::move(load)));
      return;
    case Source::kDecoder:
      base::ThreadPool::PostTaskAndReplyWithResult(
          FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
          base::BindOnce(&ReadPicture, path),
          base::BindOnce(&MediaPictures::Decode, weak_factory_.GetWeakPtr(),
                         std::move(load)));
      return;
    case Source::kIcon: {
      if (!icons_) {
        icons_ = std::make_unique<DownloadIconLoader>();
      }
      const int pixels =
          load.preview ? static_cast<int>(kPreviewIcon * scale_) : pixels_;
      icons_->Load(path, /*own_icon=*/false, pixels, scale_,
                   base::BindOnce(
                       [](base::WeakPtr<MediaPictures> pictures, Load load,
                          gfx::Image icon) {
                         if (pictures) {
                           pictures->Advance(
                               std::move(load),
                               icon.IsEmpty() ? SkBitmap() : icon.AsBitmap());
                         }
                       },
                       weak_factory_.GetWeakPtr(), std::move(load)));
      return;
    }
  }
}

void MediaPictures::Decode(Load load, const std::string& bytes) {
  if (!Current(load) || bytes.empty()) {
    Advance(std::move(load), {});
    return;
  }
  if (!decoder_) {
    decoder_ = std::make_unique<data_decoder::DataDecoder>();
  }
  // The decoder halves a picture until it takes no more memory than this,
  // which leaves enough of it to shrink to the box here.
  const gfx::Size box = load.box;
  const uint64_t bytes_allowed = static_cast<uint64_t>(box.width()) *
                                 box.height() * kBytesPerPixel * kSpareScale *
                                 kSpareScale;
  data_decoder::DecodeImage(
      decoder_.get(), base::as_byte_span(bytes),
      data_decoder::mojom::ImageCodec::kDefault, /*shrink_to_fit=*/true,
      std::min(bytes_allowed, data_decoder::kDefaultMaxSizeInBytes), box,
      base::BindOnce(
          [](base::WeakPtr<MediaPictures> pictures, Load load, gfx::Size box,
             const SkBitmap& bitmap) {
            if (!pictures || !pictures->Current(load)) {
              return;
            }
            base::ThreadPool::PostTaskAndReplyWithResult(
                FROM_HERE, {base::TaskPriority::USER_VISIBLE},
                base::BindOnce(&Shrink, bitmap, box),
                base::BindOnce(&MediaPictures::Advance, std::move(pictures),
                               std::move(load)));
          },
          weak_factory_.GetWeakPtr(), std::move(load), box));
}

void MediaPictures::FinishThumbnail(const Load& load, KrImageId image) {
  std::erase(loading_, load.file.path);
  auto& entry = entries_[load.file.path];
  const KrImageId previous =
      std::exchange(entry,
                    Entry{{image, load.icon}, load.file.modified, ++uses_})
          .picture.image;
  changed_.Run(load.file.path);
  images_->Release(previous);
  DropOld();
  StartNext();
}

void MediaPictures::FinishPreview(const Load& load, KrImageId image) {
  const KrImageId previous = std::exchange(preview_image_, image);
  preview_ready_.Run(load.file.path, image);
  images_->Release(previous);
}

void MediaPictures::DropOld() {
  while (entries_.size() > wanted_.size() + kKept) {
    const auto oldest = std::ranges::min_element(
        entries_, {}, [](const auto& item) { return item.second.used; });
    const auto [path, entry] = *oldest;
    entries_.erase(oldest);
    changed_.Run(path);
    images_->Release(entry.picture.image);
  }
}

KrImageId MediaPictures::Publish(const SkBitmap& bitmap) {
  if (bitmap.drawsNothing()) {
    return 0;
  }
  return images_
      ->Acquire(ui::ImageModel::FromImageSkia(
                    gfx::ImageSkia(gfx::ImageSkiaRep(bitmap, 1.0f))),
                /*colors=*/nullptr, /*scale=*/1.0f)
      .value_or(0);
}

}  // namespace krypton_ui
