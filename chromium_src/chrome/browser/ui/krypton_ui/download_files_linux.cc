// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include <gio/gio.h>

#include <utility>

#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/task/thread_pool.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/icon_manager.h"
#include "chrome/browser/ui/krypton_ui/download_files.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/gfx/image/image_skia_rep.h"

namespace krypton_ui {
namespace {

void MoveToTrash(const base::FilePath& path) {
  GFile* file = g_file_new_for_path(path.value().c_str());
  GError* error = nullptr;
  if (!g_file_trash(file, /*cancellable=*/nullptr, &error)) {
    LOG(WARNING) << "Could not move a download to the trash: error "
                 << (error ? error->code : 0);
    g_clear_error(&error);
  }
  g_object_unref(file);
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
  g_browser_process->icon_manager()->LoadIcon(
      path, IconLoader::LARGE, scale,
      base::BindOnce(
          [](int pixels, float scale, Loaded done, gfx::Image image) {
            std::move(done).Run(
                image.IsEmpty()
                    ? gfx::Image()
                    : ResizeDownloadIcon(image.AsImageSkia()
                                             .GetRepresentation(scale)
                                             .GetBitmap(),
                                         pixels));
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
