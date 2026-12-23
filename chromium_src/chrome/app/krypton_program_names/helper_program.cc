// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/app/krypton_program_names/helper_program.h"

#include <windows.h>

#include <optional>

#include "base/base_paths.h"
#include "base/containers/span.h"
#include "base/no_destructor.h"
#include "base/path_service.h"
#include "base/win/scoped_handle.h"
#include "chrome/app/krypton_program_names/buildflags.h"
#include "chrome/common/chrome_constants.h"

namespace krypton_program_names {
namespace {

// Raw Win32 rather than base::File, whose checks forbid file access on the UI
// thread. This reads two directory entries, once per launch.
std::optional<FILE_ID_INFO> FileIdentity(const base::FilePath& path) {
  const base::win::ScopedHandle file(
      ::CreateFileW(path.value().c_str(), FILE_READ_ATTRIBUTES,
                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                    nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
  FILE_ID_INFO identity{};
  if (!file.is_valid() ||
      !::GetFileInformationByHandleEx(file.get(), FileIdInfo, &identity,
                                      sizeof(identity))) {
    return std::nullopt;
  }
  return identity;
}

bool IsSameFile(const base::FilePath& first, const base::FilePath& second) {
  const std::optional<FILE_ID_INFO> a = FileIdentity(first);
  const std::optional<FILE_ID_INFO> b = FileIdentity(second);
  return a && b && a->VolumeSerialNumber == b->VolumeSerialNumber &&
         base::span(a->FileId.Identifier) == base::span(b->FileId.Identifier);
}

base::FilePath FindHelperProgram() {
  base::FilePath browser;
  base::FilePath directory;
  if (!base::PathService::Get(base::FILE_EXE, &browser) ||
      !base::PathService::Get(base::DIR_MODULE, &directory)) {
    return base::FilePath();
  }
  const base::FilePath helper =
      directory.Append(chrome::kHelperProcessExecutableName);
  return IsSameFile(browser, helper) ? helper : base::FilePath();
}

}  // namespace

base::FilePath HelperProgram() {
  if constexpr (!BUILDFLAG(KRYPTON_PROGRAM_NAMES)) {
    return base::FilePath();
  }
  static const base::NoDestructor<base::FilePath> helper(FindHelperProgram());
  return *helper;
}

}  // namespace krypton_program_names
