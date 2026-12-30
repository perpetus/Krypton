// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/sync/sync_module.h"

#include "base/base_paths.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/logging.h"
#include "base/native_library.h"
#include "base/path_service.h"
#include "build/build_config.h"

#if BUILDFLAG(IS_WIN)
#include <windows.h>
#endif

namespace krypton_ui {
namespace {

// Beside the browser's own code, like the interface.
base::FilePath ModulePath() {
  const auto directory = base::PathService::CheckedGet(base::DIR_MODULE);
#if BUILDFLAG(IS_WIN)
  return directory.Append(FILE_PATH_LITERAL("krypton_sync.dll"));
#elif BUILDFLAG(IS_MAC)
  return directory.Append("Libraries").Append("libkrypton_sync.dylib");
#else
  return directory.Append("libkrypton_sync.so");
#endif
}

const KsApi* Load() {
#if BUILDFLAG(IS_WIN)
  // base::LoadNativeLibrary() retries with a wider search, which could load the
  // module's dependencies from another program's directory.
  const base::NativeLibrary library = ::LoadLibraryExW(
      ModulePath().value().c_str(), nullptr,
      LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
#else
  const base::NativeLibrary library =
      base::LoadNativeLibrary(ModulePath(), nullptr);
#endif
  if (!library) {
    PLOG(ERROR) << "Cannot load the sync module";
    return nullptr;
  }
  const auto get_api =
      reinterpret_cast<KsGetApi>(base::GetFunctionPointerFromNativeLibrary(
          library, "krypton_sync_get_api"));
  const KsApi* api = get_api ? get_api(KRYPTON_SYNC_VERSION) : nullptr;
  if (!api || api->size < sizeof(KsApi)) {
    LOG(ERROR) << "The sync module belongs to another version of Krypton";
    return nullptr;
  }
  return api;
}

}  // namespace

bool HasSyncModule() {
  return base::PathExists(ModulePath());
}

const KsApi* LoadSyncModule() {
  static const KsApi* const api = Load();
  return api;
}

}  // namespace krypton_ui
