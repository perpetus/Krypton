// Copyright 2026 Krypton Authors
// Use of this source code is governed by the license in the LICENSE file.
#include "chrome/browser/win/krypton_update_verdict.h"

#include <optional>
#include <utility>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/time/time.h"
#include "base/version_info/version_info.h"
#include "chrome/browser/win/krypton_update_head.h"
#include "chrome/browser/win/krypton_update_paths.h"
#include "chrome/installer/util/install_util.h"

namespace krypton {
namespace {

// The version on disk. It is newer than the running one after a setup program
// ran while the browser was open.
base::Version InstalledVersion() {
  base::Version running(version_info::GetHeliumVersionNumber());
  base::Version installed =
      InstallUtil::GetChromeVersion(!InstallUtil::IsPerUserInstall());
  return installed.IsValid() && installed > running ? installed : running;
}

// Whether `head` may follow `earlier`, a file accepted before.
bool MayFollow(const UpdateHead& head,
               const std::string& envelope,
               const std::string& earlier) {
  const std::optional<UpdateHead> floor = ParseUpdateHead(earlier);
  if (!floor) {
    return true;
  }
  if (head.sequence == floor->sequence) {
    return SameSignedContent(envelope, earlier);
  }
  return head.sequence > floor->sequence && head.version >= floor->version;
}

// The updater keeps the newest file it accepted next to its other records.
std::string UpdaterRecord() {
  std::string record;
  const std::optional<base::FilePath> directory = UpdateDirectory();
  if (!directory ||
      !base::ReadFileToStringWithMaxSize(
          directory->Append(FILE_PATH_LITERAL("channel-head-v1.bin")), &record,
          kUpdateHeadMaxBytes)) {
    return {};
  }
  return record;
}

}  // namespace

UpdateVerdict JudgeUpdateHead(const std::string& envelope,
                              const std::string& accepted) {
  std::optional<UpdateHead> head = ParseUpdateHead(envelope);
  if (!head || !IsFresh(*head, base::Time::Now())) {
    return {};
  }
  const base::Version installed = InstalledVersion();
  if (head->version < installed) {
    return {UpdateVerdict::Kind::kOlder, std::move(head->version)};
  }
  if (!MayFollow(*head, envelope, accepted) ||
      !MayFollow(*head, envelope, UpdaterRecord())) {
    return {};
  }
  return {head->version == installed ? UpdateVerdict::Kind::kCurrent
                                     : UpdateVerdict::Kind::kNewer,
          std::move(head->version)};
}

}  // namespace krypton
