// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include <windows.h>

#include <shlobj.h>
#include <shobjidl.h>
#include <thumbcache.h>
#include <wrl/client.h>

#include <iterator>

#include "base/strings/utf_string_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/win/scoped_hdc.h"
#include "base/win/shlwapi.h"
#include "chrome/browser/ui/krypton_ui/media_files.h"

namespace krypton_ui {

bool IsHiddenFile(const base::FileEnumerator::FileInfo& info) {
  return info.find_data().dwFileAttributes &
         (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM);
}

bool IsStoredOnline(const base::FileEnumerator::FileInfo& info) {
  return info.find_data().dwFileAttributes &
         (FILE_ATTRIBUTE_OFFLINE | FILE_ATTRIBUTE_RECALL_ON_OPEN |
          FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS);
}

std::string FileOpenerName(const base::FilePath& path,
                           const std::string& mime) {
  wchar_t name[256];
  DWORD length = std::size(name);
  if (::AssocQueryStringW(ASSOCF_INIT_IGNOREUNKNOWN, ASSOCSTR_FRIENDLYAPPNAME,
                          path.FinalExtension().c_str(), nullptr, name,
                          &length) != S_OK) {
    return {};
  }
  return base::WideToUTF8(name);
}

scoped_refptr<base::SequencedTaskRunner> CreatePictureRunner() {
  // The shell can take seconds for one video, so nothing else shares this
  // thread.
  return base::ThreadPool::CreateCOMSTATaskRunner(
      {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
       base::TaskShutdownBehavior::CONTINUE_ON_SHUTDOWN},
      base::SingleThreadTaskRunnerThreadMode::DEDICATED);
}

SkBitmap LoadSystemPicture(const base::FilePath& path, int pixels) {
  Microsoft::WRL::ComPtr<IShellItem> item;
  Microsoft::WRL::ComPtr<IThumbnailCache> pictures;
  Microsoft::WRL::ComPtr<ISharedBitmap> shared;
  // The shell has a process of its own for reading files. Without it there is
  // no picture, because the browser itself must not read them.
  constexpr auto kFlags = static_cast<WTS_FLAGS>(
      WTS_EXTRACT | WTS_REQUIRESURROGATE | WTS_SCALETOREQUESTEDSIZE);
  HBITMAP handle = nullptr;
  WTS_ALPHATYPE alpha = WTSAT_UNKNOWN;
  if (FAILED(::SHCreateItemFromParsingName(path.value().c_str(), nullptr,
                                           IID_PPV_ARGS(&item))) ||
      FAILED(::CoCreateInstance(__uuidof(LocalThumbnailCache), nullptr,
                                CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&pictures))) ||
      FAILED(pictures->GetThumbnail(item.Get(), pixels, kFlags, &shared,
                                    nullptr, nullptr)) ||
      !shared || FAILED(shared->GetFormat(&alpha)) ||
      FAILED(shared->GetSharedBitmap(&handle)) || !handle) {
    return {};
  }
  BITMAP size{};
  constexpr int kSize = sizeof(BITMAP);
  if (::GetObjectW(handle, kSize, &size) != kSize || size.bmWidth <= 0 ||
      size.bmHeight <= 0 || size.bmBitsPixel != 32) {
    return {};
  }
  SkBitmap bitmap;
  if (!bitmap.tryAllocPixels(SkImageInfo::MakeN32(
          size.bmWidth, size.bmHeight,
          alpha == WTSAT_ARGB ? kPremul_SkAlphaType : kOpaque_SkAlphaType))) {
    return {};
  }
  BITMAPINFO format{};
  format.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  format.bmiHeader.biWidth = size.bmWidth;
  // Rows from the top.
  format.bmiHeader.biHeight = -size.bmHeight;
  format.bmiHeader.biPlanes = 1;
  format.bmiHeader.biBitCount = 32;
  format.bmiHeader.biCompression = BI_RGB;
  base::win::ScopedCreateDC screen(::CreateCompatibleDC(nullptr));
  if (!screen.is_valid() ||
      ::GetDIBits(screen.get(), handle, 0, size.bmHeight, bitmap.getPixels(),
                  &format, DIB_RGB_COLORS) != size.bmHeight) {
    return {};
  }
  if (alpha != WTSAT_ARGB) {
    // The fourth byte isn't defined for these.
    for (int y = 0; y < bitmap.height(); ++y) {
      for (int x = 0; x < bitmap.width(); ++x) {
        *bitmap.getAddr32(x, y) |= SK_ColorBLACK;
      }
    }
  }
  bitmap.setImmutable();
  return bitmap;
}

}  // namespace krypton_ui
