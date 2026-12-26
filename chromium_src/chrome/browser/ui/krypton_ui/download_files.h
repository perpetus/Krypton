// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_DOWNLOAD_FILES_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_DOWNLOAD_FILES_H_

#include "base/files/file_path.h"
#include "base/functional/callback_forward.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/task/cancelable_task_tracker.h"
#include "base/task/single_thread_task_runner.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "ui/gfx/image/image.h"

// Downloaded files as the system's own file manager treats them. Each platform
// has its own download_files_<platform> file.
namespace krypton_ui {

// Whether each file of this type shows an icon of its own rather than its
// type's. `extension` is in lower case and starts with a dot.
[[nodiscard]] bool HasOwnDownloadIcon(const base::FilePath& extension);

// `source` as a square of `pixels`. Empty when there's nothing to draw.
[[nodiscard]] gfx::Image ResizeDownloadIcon(const SkBitmap& source, int pixels);

// Loads the system's icons for files. UI thread only.
class DownloadIconLoader {
 public:
  using Loaded = base::OnceCallback<void(gfx::Image)>;

  DownloadIconLoader();
  DownloadIconLoader(const DownloadIconLoader&) = delete;
  DownloadIconLoader& operator=(const DownloadIconLoader&) = delete;
  ~DownloadIconLoader();

  // Calls `done` with a square of `pixels`, which is empty if there's no icon.
  // `scale` is the display's. With `own_icon`, the file itself is read.
  void Load(const base::FilePath& path,
            bool own_icon,
            int pixels,
            float scale,
            Loaded done);
  void CancelAll();

 private:
  // Windows only: icons that the shell already has.
  void LoadFromShell(const base::FilePath& path, int pixels, Loaded done);

  base::CancelableTaskTracker tasks_;
  scoped_refptr<base::SingleThreadTaskRunner> shell_runner_;
  base::WeakPtrFactory<DownloadIconLoader> weak_factory_{this};
};

// Moves the file to the recycle bin or the trash, then calls `done`.
void RecycleDownload(const base::FilePath& path, base::OnceClosure done);

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_DOWNLOAD_FILES_H_
