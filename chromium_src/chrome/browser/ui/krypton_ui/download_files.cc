// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/download_files.h"

#include "skia/ext/image_operations.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/gfx/image/image_skia_rep.h"

namespace krypton_ui {

gfx::Image ResizeDownloadIcon(const SkBitmap& source, int pixels) {
  if (source.drawsNothing()) {
    return {};
  }
  const SkBitmap bitmap =
      source.width() == pixels && source.height() == pixels
          ? source
          : skia::ImageOperations::Resize(
                source, skia::ImageOperations::RESIZE_BEST, pixels, pixels);
  if (bitmap.drawsNothing()) {
    return {};
  }
  gfx::ImageSkia image(gfx::ImageSkiaRep(bitmap, 1.0f));
  image.MakeThreadSafe();
  return gfx::Image(image);
}

DownloadIconLoader::DownloadIconLoader() = default;
DownloadIconLoader::~DownloadIconLoader() = default;

void DownloadIconLoader::CancelAll() {
  tasks_.TryCancelAll();
}

}  // namespace krypton_ui
