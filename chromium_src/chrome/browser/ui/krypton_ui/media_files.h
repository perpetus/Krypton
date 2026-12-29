// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_MEDIA_FILES_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_MEDIA_FILES_H_

#include <cstdint>
#include <string>
#include <vector>

#include "base/files/file_enumerator.h"
#include "base/files/file_path.h"
#include "base/memory/scoped_refptr.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "third_party/skia/include/core/SkBitmap.h"

// The pictures and videos in the user's own folders, for the Library. All of
// these functions read the disk, so none may run on the UI thread.
namespace krypton_ui {

struct MediaFile {
  base::FilePath path;
  // The folder it was found under, one of those looked through.
  base::FilePath root;
  base::Time modified;
  // Empty for a type that the browser doesn't know.
  std::string mime;
  // The app that opens it. May be empty.
  std::string opener;
  bool video = false;
  // The browser can play this video itself.
  bool plays = false;
  // The file's contents are only stored online, so it isn't opened to show it.
  bool online = false;

  friend bool operator==(const MediaFile&, const MediaFile&) = default;
};

// The newest pictures and videos in `downloads` and in the user's documents
// and pictures, newest first. It stops after a few levels and many folders.
[[nodiscard]] std::vector<MediaFile> FindMediaFiles(
    const base::FilePath& downloads);

// Each platform has its own media_files_<platform> file for what follows.

[[nodiscard]] bool IsHiddenFile(const base::FileEnumerator::FileInfo& info);
[[nodiscard]] bool IsStoredOnline(const base::FileEnumerator::FileInfo& info);

// The name of the app that opens `path`, or nothing.
[[nodiscard]] std::string FileOpenerName(const base::FilePath& path,
                                         const std::string& mime);

// Where LoadSystemPicture runs.
[[nodiscard]] scoped_refptr<base::SequencedTaskRunner> CreatePictureRunner();

// The system's own picture of a file, at most `pixels` on its longer side.
// Never reads the file's contents in this process. Empty when there is none.
[[nodiscard]] SkBitmap LoadSystemPicture(const base::FilePath& path,
                                         int pixels);

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_MEDIA_FILES_H_
