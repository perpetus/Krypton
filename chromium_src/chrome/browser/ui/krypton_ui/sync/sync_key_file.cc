// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/sync/sync_key_file.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/containers/span.h"
#include "base/environment.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/strings/cstring_view.h"

namespace krypton_ui {
namespace {

// What the sync module calls its folder in the one that the user picked.
constexpr base::FilePath::StringViewType kDataName =
    FILE_PATH_LITERAL("Krypton Sync");

// Where the user's cloud drives are, if the system says so. An account for work
// has a drive of its own.
constexpr base::cstring_view kCloudDrives[] = {"OneDrive", "OneDriveConsumer",
                                               "OneDriveCommercial"};

// A link can give a folder a second name.
base::FilePath RealPath(const base::FilePath& path) {
  base::FilePath real;
  return base::NormalizeFilePath(path, &real) ? real : path;
}

// Whether `path` is `folder` or somewhere in it.
bool IsIn(const base::FilePath& folder, const base::FilePath& path) {
  const std::vector<base::FilePath::StringType> outer = folder.GetComponents();
  const std::vector<base::FilePath::StringType> inner = path.GetComponents();
  return !outer.empty() && outer.size() <= inner.size() &&
         std::ranges::equal(outer, base::span(inner).first(outer.size()),
                            &base::FilePath::CompareEqualIgnoreCase);
}

bool IsBesideData(const base::FilePath& place, const base::FilePath& data) {
  const base::FilePath picked =
      data.BaseName().value() == kDataName ? data.DirName() : data;
  if (IsIn(picked, place)) {
    return true;
  }
  const std::unique_ptr<base::Environment> environment =
      base::Environment::Create();
  return std::ranges::any_of(kCloudDrives, [&](base::cstring_view name) {
    const std::optional<std::string> value = environment->GetVar(name);
    if (!value || value->empty()) {
      return false;
    }
    const base::FilePath drive =
        RealPath(base::FilePath::FromUTF8Unsafe(*value));
    return IsIn(drive, data) && IsIn(drive, place);
  });
}

}  // namespace

SyncKeyFile SaveSyncKey(const base::FilePath& path,
                        const base::FilePath& data,
                        const crypto::SecureString& text) {
  if (IsBesideData(RealPath(path.DirName()), RealPath(data))) {
    return SyncKeyFile::kBesideData;
  }
  return base::WriteFile(path, text) ? SyncKeyFile::kSaved
                                     : SyncKeyFile::kFailed;
}

}  // namespace krypton_ui
