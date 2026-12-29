// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include <gio/gio.h>

#include "base/task/thread_pool.h"
#include "chrome/browser/ui/krypton_ui/media_files.h"

namespace krypton_ui {

bool IsHiddenFile(const base::FileEnumerator::FileInfo& info) {
  return info.GetName().value().starts_with('.');
}

bool IsStoredOnline(const base::FileEnumerator::FileInfo& info) {
  return false;
}

std::string FileOpenerName(const base::FilePath& path,
                           const std::string& mime) {
  GAppInfo* app = mime.empty() ? nullptr
                               : g_app_info_get_default_for_type(
                                     mime.c_str(), /*must_support_uris=*/FALSE);
  if (!app) {
    return {};
  }
  const char* name = g_app_info_get_name(app);
  std::string result = name ? name : "";
  g_object_unref(app);
  return result;
}

scoped_refptr<base::SequencedTaskRunner> CreatePictureRunner() {
  return base::ThreadPool::CreateSequencedTaskRunner(
      {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
       base::TaskShutdownBehavior::CONTINUE_ON_SHUTDOWN});
}

SkBitmap LoadSystemPicture(const base::FilePath& path, int pixels) {
  // Only the file manager makes these here. The browser's sandboxed decoder
  // draws the pictures, and a video keeps its icon.
  return {};
}

}  // namespace krypton_ui
