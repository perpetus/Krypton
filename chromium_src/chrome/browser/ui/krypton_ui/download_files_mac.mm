// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#import <AppKit/AppKit.h>

#include <utility>

#include "base/apple/foundation_util.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/task/thread_pool.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/icon_manager.h"
#include "chrome/browser/ui/krypton_ui/download_files.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/gfx/image/image_skia_rep.h"
#include "ui/gfx/image/image_skia_util_mac.h"

namespace krypton_ui {
namespace {

void MoveToTrash(const base::FilePath& path) {
  NSError* error = nil;
  if (![NSFileManager.defaultManager
            trashItemAtURL:base::apple::FilePathToNSURL(path)
          resultingItemURL:nil
                     error:&error]) {
    LOG(WARNING) << "Could not move a download to the Trash: error "
                 << error.code;
  }
}

}  // namespace

bool HasOwnDownloadIcon(const base::FilePath& extension) {
  return false;
}

void DownloadIconLoader::Load(const base::FilePath& path,
                              bool own_icon,
                              int pixels,
                              float scale,
                              Loaded done) {
  // The image holds every size, so ask it for exactly this one.
  g_browser_process->icon_manager()->LoadIcon(
      path, IconLoader::ALL, scale,
      base::BindOnce(
          [](int pixels, float scale, Loaded done, gfx::Image image) {
            if (image.IsEmpty()) {
              std::move(done).Run(gfx::Image());
              return;
            }
            const CGFloat side = pixels / scale;
            const gfx::ImageSkia icon = gfx::ImageSkiaFromResizedNSImage(
                image.AsNSImage(), NSMakeSize(side, side));
            std::move(done).Run(ResizeDownloadIcon(
                icon.GetRepresentation(scale).GetBitmap(), pixels));
          },
          pixels, scale, std::move(done)),
      &tasks_);
}

void RecycleDownload(const base::FilePath& path, base::OnceClosure done) {
  base::ThreadPool::PostTaskAndReply(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&MoveToTrash, path), std::move(done));
}

}  // namespace krypton_ui
