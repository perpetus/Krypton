// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#import <AppKit/AppKit.h>

#include "base/apple/foundation_util.h"
#include "base/strings/sys_string_conversions.h"
#include "base/task/thread_pool.h"
#include "chrome/browser/ui/krypton_ui/media_files.h"

namespace krypton_ui {

bool IsHiddenFile(const base::FileEnumerator::FileInfo& info) {
  return info.GetName().value().starts_with('.');
}

bool IsStoredOnline(const base::FileEnumerator::FileInfo& info) {
  return info.stat().st_flags & SF_DATALESS;
}

std::string FileOpenerName(const base::FilePath& path,
                           const std::string& mime) {
  NSURL* app = [NSWorkspace.sharedWorkspace
      URLForApplicationToOpenURL:base::apple::FilePathToNSURL(path)];
  if (!app) {
    return {};
  }
  return base::SysNSStringToUTF8([[NSFileManager.defaultManager
      displayNameAtPath:app.path] stringByDeletingPathExtension]);
}

scoped_refptr<base::SequencedTaskRunner> CreatePictureRunner() {
  return base::ThreadPool::CreateSequencedTaskRunner(
      {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
       base::TaskShutdownBehavior::CONTINUE_ON_SHUTDOWN});
}

SkBitmap LoadSystemPicture(const base::FilePath& path, int pixels) {
  // The browser's sandboxed decoder draws the pictures, and a video keeps its
  // icon.
  return {};
}

}  // namespace krypton_ui
