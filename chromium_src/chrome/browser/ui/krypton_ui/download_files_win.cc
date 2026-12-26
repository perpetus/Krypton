// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include <shobjidl.h>
#include <windows.h>

#include <commctrl.h>
#include <commoncontrols.h>
#include <shellapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstring>
#include <tuple>
#include <utility>

#include "base/functional/bind.h"
#include "base/task/thread_pool.h"
#include "base/win/scoped_gdi_object.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/icon_manager.h"
#include "chrome/browser/ui/krypton_ui/download_files.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/gfx/image/image_skia_rep.h"
#include "ui/gfx/win/icon_util.h"

namespace krypton_ui {
namespace {

scoped_refptr<base::SingleThreadTaskRunner> CreateShellRunner() {
  return base::ThreadPool::CreateCOMSTATaskRunner(
      {base::MayBlock(), base::TaskPriority::USER_VISIBLE});
}

bool IsDownloadFile(const base::FilePath& path) {
  const DWORD attributes = ::GetFileAttributesW(path.value().c_str());
  return attributes != INVALID_FILE_ATTRIBUTES &&
         !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

SkBitmap CachedFileIcon(const base::FilePath& path, int pixels) {
  if (!IsDownloadFile(path)) {
    return {};
  }
  Microsoft::WRL::ComPtr<IShellItemImageFactory> factory;
  if (FAILED(::SHCreateItemFromParsingName(path.value().c_str(), nullptr,
                                           IID_PPV_ARGS(&factory)))) {
    return {};
  }
  // Extract embedded content only in the icon reader utility. The shell
  // factory can supply an existing cache entry without extracting the icon.
  HBITMAP handle = nullptr;
  if (FAILED(factory->GetImage(
          {pixels, pixels}, SIIGBF_ICONONLY | SIIGBF_INCACHEONLY, &handle))) {
    return {};
  }
  base::win::ScopedGDIObject<HBITMAP> owned(handle);
  DIBSECTION dib{};
  constexpr int kDibSize = sizeof(DIBSECTION);
  if (::GetObjectW(handle, kDibSize, &dib) != kDibSize ||
      dib.dsBm.bmBitsPixel != 32 || !dib.dsBm.bmBits ||
      dib.dsBm.bmWidth != pixels || dib.dsBm.bmHeight != pixels ||
      dib.dsBm.bmWidthBytes < pixels * 4) {
    return {};
  }
  SkBitmap bitmap;
  if (!bitmap.tryAllocPixels(SkImageInfo::MakeN32Premul(pixels, pixels))) {
    return {};
  }
  const auto* source = static_cast<const uint8_t*>(dib.dsBm.bmBits);
  for (int y = 0; y < pixels; ++y) {
    const int row = dib.dsBmih.biHeight < 0 ? y : pixels - 1 - y;
    std::memcpy(bitmap.getAddr32(0, y), source + row * dib.dsBm.bmWidthBytes,
                bitmap.rowBytes());
  }
  return bitmap;
}

gfx::Image LoadDownloadIcon(const base::FilePath& path, int pixels) {
  if (auto cached = CachedFileIcon(path, pixels); !cached.drawsNothing()) {
    return ResizeDownloadIcon(cached, pixels);
  }
  SHFILEINFOW lookup{};
  if (!::SHGetFileInfoW(path.BaseName().value().c_str(), FILE_ATTRIBUTE_NORMAL,
                        &lookup, sizeof(lookup),
                        SHGFI_SYSICONINDEX | SHGFI_USEFILEATTRIBUTES)) {
    return {};
  }
  for (const int size : {SHIL_JUMBO, SHIL_EXTRALARGE}) {
    Microsoft::WRL::ComPtr<IImageList> images;
    HICON handle = nullptr;
    if (SUCCEEDED(::SHGetImageList(size, IID_PPV_ARGS(&images))) &&
        SUCCEEDED(images->GetIcon(lookup.iIcon, ILD_TRANSPARENT, &handle))) {
      base::win::ScopedGDIObject<HICON> owned(handle);
      const auto bitmap = IconUtil::CreateSkBitmapFromHICON(owned.get());
      // The jumbo list can contain a small icon padded to the full canvas.
      // Try the extra-large list before shrinking that padding into the row.
      if (size == SHIL_JUMBO && !bitmap.drawsNothing()) {
        int left = bitmap.width();
        int right = -1;
        for (int y = 0; y < bitmap.height(); ++y) {
          for (int x = 0; x < bitmap.width(); ++x) {
            if (SkColorGetA(bitmap.getColor(x, y))) {
              left = std::min(left, x);
              right = std::max(right, x);
            }
          }
        }
        if ((right - left + 1) * 2 < bitmap.width()) {
          continue;
        }
      }
      if (auto result = ResizeDownloadIcon(bitmap, pixels); !result.IsEmpty()) {
        return result;
      }
    }
  }
  return {};
}

void RecycleDownloadFile(const base::FilePath& path) {
  if (!IsDownloadFile(path)) {
    return;
  }
  Microsoft::WRL::ComPtr<IFileOperation> operation;
  Microsoft::WRL::ComPtr<IShellItem> item;
  if (FAILED(::CoCreateInstance(CLSID_FileOperation, nullptr,
                                CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&operation))) ||
      FAILED(::SHCreateItemFromParsingName(path.value().c_str(), nullptr,
                                           IID_PPV_ARGS(&item))) ||
      FAILED(operation->SetOperationFlags(FOFX_RECYCLEONDELETE | FOF_ALLOWUNDO |
                                          FOF_SILENT | FOF_NOERRORUI |
                                          FOFX_EARLYFAILURE)) ||
      FAILED(operation->DeleteItem(item.Get(), nullptr))) {
    return;
  }
  std::ignore = operation->PerformOperations();
}

}  // namespace

bool HasOwnDownloadIcon(const base::FilePath& extension) {
  const auto& name = extension.value();
  return name == L".exe" || name == L".dll" || name == L".ico" ||
         name == L".lnk";
}

void DownloadIconLoader::Load(const base::FilePath& path,
                              bool own_icon,
                              int pixels,
                              float scale,
                              Loaded done) {
  if (!own_icon || path.MatchesExtension(L".lnk")) {
    LoadFromShell(path, pixels, std::move(done));
    return;
  }
  // Icons inside a downloaded file are only read in a sandboxed process.
  g_browser_process->icon_manager()->LoadIcon(
      path, IconLoader::LARGE, scale,
      base::BindOnce(
          [](base::WeakPtr<DownloadIconLoader> loader,
             const base::FilePath& path, int pixels, float scale, Loaded done,
             gfx::Image image) {
            if (!loader) {
              return;
            }
            if (!image.IsEmpty()) {
              const auto& bitmap =
                  image.AsImageSkia().GetRepresentation(scale).GetBitmap();
              if (bitmap.width() >= pixels && bitmap.height() >= pixels) {
                // Already large enough. Retain its native resolution.
                std::move(done).Run(gfx::Image(
                    gfx::ImageSkia(gfx::ImageSkiaRep(bitmap, 1.0f))));
                return;
              }
            }
            loader->LoadFromShell(path, pixels, std::move(done));
          },
          weak_factory_.GetWeakPtr(), path, pixels, scale, std::move(done)),
      &tasks_);
}

void DownloadIconLoader::LoadFromShell(const base::FilePath& path,
                                       int pixels,
                                       Loaded done) {
  if (!shell_runner_) {
    shell_runner_ = CreateShellRunner();
  }
  shell_runner_->PostTaskAndReplyWithResult(
      FROM_HERE, base::BindOnce(&LoadDownloadIcon, path, pixels),
      std::move(done));
}

void RecycleDownload(const base::FilePath& path, base::OnceClosure done) {
  CreateShellRunner()->PostTaskAndReply(
      FROM_HERE, base::BindOnce(&RecycleDownloadFile, path), std::move(done));
}

}  // namespace krypton_ui
