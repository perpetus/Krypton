// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/media_files.h"

#include <algorithm>
#include <map>
#include <optional>
#include <string_view>
#include <utility>

#include "base/base_paths.h"
#include "base/containers/fixed_flat_set.h"
#include "base/containers/queue.h"
#include "base/path_service.h"
#include "base/strings/string_util.h"
#include "chrome/common/chrome_paths.h"
#include "net/base/mime_util.h"
#include "third_party/blink/public/common/mime_util/mime_util.h"

namespace krypton_ui {
namespace {

// Folders below each of the user's, levels below it, and files in all.
constexpr size_t kMaxFolders = 60;
constexpr int kMaxDepth = 2;
constexpr size_t kMaxFiles = 300;

constexpr auto kPictures = base::MakeFixedFlatSet<std::string_view>(
    {"arw",  "avif", "bmp", "cr2", "cr3",  "dng", "gif",  "heic",
     "heif", "icns", "ico", "jpe", "jpeg", "jpg", "jxl",  "nef",
     "orf",  "png",  "raf", "rw2", "svg",  "tif", "tiff", "webp"});
constexpr auto kVideos = base::MakeFixedFlatSet<std::string_view>(
    {"3g2", "3gp", "avi", "flv", "m2ts", "m4v", "mkv", "mov", "mp4", "mpe",
     "mpeg", "mpg", "mts", "ogv", "webm", "wmv"});

std::string ExtensionOf(const base::FilePath& path) {
  const std::string extension =
      base::ToLowerASCII(base::FilePath(path.FinalExtension()).AsUTF8Unsafe());
  return extension.empty() ? extension : extension.substr(1);
}

std::vector<base::FilePath> MediaFolders(const base::FilePath& downloads) {
  std::vector<base::FilePath> folders;
  const auto add = [&folders](const base::FilePath& folder) {
    if (folder.IsAbsolute() && !std::ranges::contains(folders, folder)) {
      folders.push_back(folder);
    }
  };
  add(downloads);
  for (const int key :
       {chrome::DIR_USER_DOCUMENTS, chrome::DIR_USER_PICTURES}) {
    if (base::FilePath folder; base::PathService::Get(key, &folder)) {
      add(folder);
    }
  }
  return folders;
}

void AddFilesIn(const base::FilePath& root, std::vector<MediaFile>& found) {
  struct Folder {
    base::FilePath path;
    int depth;
  };
  base::queue<Folder> folders;
  folders.push({root, 0});
  for (size_t visited = 0; !folders.empty() && visited < kMaxFolders;
       ++visited) {
    const Folder folder = std::move(folders.front());
    folders.pop();
    base::FileEnumerator entries(
        folder.path, /*recursive=*/false,
        base::FileEnumerator::FILES | base::FileEnumerator::DIRECTORIES);
    for (auto path = entries.Next(); !path.empty(); path = entries.Next()) {
      const auto info = entries.GetInfo();
      if (IsHiddenFile(info)) {
        continue;
      }
      if (info.IsDirectory()) {
        if (folder.depth < kMaxDepth) {
          folders.push({path, folder.depth + 1});
        }
        continue;
      }
      const std::string extension = ExtensionOf(path);
      const bool video = kVideos.contains(extension);
      if ((!video && !kPictures.contains(extension)) || !info.GetSize()) {
        continue;
      }
      MediaFile file;
      file.path = std::move(path);
      file.root = root;
      file.modified = info.GetLastModifiedTime();
      file.video = video;
      file.online = IsStoredOnline(info);
      found.push_back(std::move(file));
    }
  }
}

}  // namespace

std::vector<MediaFile> FindMediaFiles(const base::FilePath& downloads) {
  std::vector<MediaFile> found;
  for (const auto& folder : MediaFolders(downloads)) {
    AddFilesIn(folder, found);
  }
  // A folder can lie inside another one that was looked through.
  std::ranges::stable_sort(found, {}, &MediaFile::path);
  const auto repeated = std::ranges::unique(found, {}, &MediaFile::path);
  found.erase(repeated.begin(), repeated.end());
  std::ranges::stable_sort(found, std::ranges::greater(), &MediaFile::modified);
  if (found.size() > kMaxFiles) {
    found.erase(found.begin() + kMaxFiles, found.end());
  }

  std::map<std::string, std::string> openers;
  for (auto& file : found) {
    std::ignore = net::GetWellKnownMimeTypeFromFile(file.path, &file.mime);
    file.plays = file.video && !file.online && !file.mime.empty() &&
                 blink::IsSupportedMimeType(file.mime);
    const auto [opener, added] = openers.try_emplace(ExtensionOf(file.path));
    if (added) {
      opener->second = FileOpenerName(file.path, file.mime);
    }
    file.opener = opener->second;
  }
  return found;
}

}  // namespace krypton_ui
