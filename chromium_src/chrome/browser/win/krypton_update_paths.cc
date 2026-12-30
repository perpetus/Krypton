// Copyright 2026 Krypton Authors
// Use of this source code is governed by the license in the LICENSE file.
#include "chrome/browser/win/krypton_update_paths.h"

#include "base/base_paths.h"
#include "base/files/file_util.h"
#include "base/path_service.h"

namespace krypton {

std::optional<base::FilePath> UpdateDirectory() {
  base::FilePath program;
  if (!base::PathService::Get(base::DIR_EXE, &program) ||
      !base::FilePath::CompareEqualIgnoreCase(
          program.BaseName().value(), FILE_PATH_LITERAL("Application"))) {
    return std::nullopt;
  }
  return program.DirName().Append(FILE_PATH_LITERAL("Update"));
}

std::optional<base::FilePath> UpdaterProgram() {
  base::FilePath version;
  if (!base::PathService::Get(base::DIR_MODULE, &version)) {
    return std::nullopt;
  }
  return version.Append(FILE_PATH_LITERAL("Installer"))
      .Append(FILE_PATH_LITERAL("KryptonUpdater.exe"));
}

bool CanUpdateItself() {
  const std::optional<base::FilePath> updater = UpdaterProgram();
  return UpdateDirectory() && updater && base::PathExists(*updater);
}

}  // namespace krypton
