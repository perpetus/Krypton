// Copyright 2026 Krypton Authors
// Use of this source code is governed by the license in the LICENSE file.
#include "chrome/browser/win/krypton_update_handoff.h"

#include <windows.h>

#include <optional>

#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/path_service.h"
#include "base/process/launch.h"
#include "base/process/process.h"
#include "base/time/time.h"
#include "base/win/scoped_handle.h"
#include "chrome/browser/win/krypton_update_paths.h"
#include "chrome/browser/win/krypton_update_signature.h"
#include "chrome/common/chrome_paths.h"

namespace krypton {
namespace {

// The updater creates this event for as long as it works on an update.
constexpr wchar_t kRelaunchEvent[] = L"Local\\KryptonSignedUpdateRelaunch";
constexpr size_t kLargestUpdater = 16 * 1024 * 1024;
// The updater only checks the file and starts its worker.
constexpr base::TimeDelta kHandoffTime = base::Seconds(30);

// The version file on disk, for the updater to read.
class HandoffFile {
 public:
  explicit HandoffFile(const std::string& envelope) {
    base::FilePath user_data;
    if (!base::PathService::Get(chrome::DIR_USER_DATA, &user_data)) {
      return;
    }
    directory_ = user_data.Append(FILE_PATH_LITERAL("Update Handoff"));
    if (!base::CreateDirectory(directory_) ||
        !base::CreateTemporaryFileInDir(directory_, &path_) ||
        !base::WriteFile(path_, envelope)) {
      path_.clear();
    }
  }
  HandoffFile(const HandoffFile&) = delete;
  HandoffFile& operator=(const HandoffFile&) = delete;
  // The folder holds nothing else, so files a crash left behind go too.
  ~HandoffFile() {
    if (!directory_.empty() && !keep_) {
      base::DeletePathRecursively(directory_);
    }
  }

  const base::FilePath& path() const { return path_; }
  // An updater that is still running may still have to read the file.
  void Keep() { keep_ = true; }

 private:
  base::FilePath directory_;
  base::FilePath path_;
  bool keep_ = false;
};

// The installed updater, once its signature is checked. Nobody can replace the
// program while this object exists.
class VerifiedUpdater {
 public:
  VerifiedUpdater() {
    const std::optional<base::FilePath> path = UpdaterProgram();
    if (!path || !UpdateDirectory()) {
      return;
    }
    lock_.Set(CreateFileW(path->value().c_str(), GENERIC_READ, FILE_SHARE_READ,
                          nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL,
                          nullptr));
    std::string program, signature;
    if (lock_.is_valid() &&
        base::ReadFileToStringWithMaxSize(*path, &program, kLargestUpdater) &&
        base::ReadFileToStringWithMaxSize(
            path->AddExtension(FILE_PATH_LITERAL(".sig")), &signature, 64) &&
        VerifyReleaseSignature({program}, signature)) {
      path_ = *path;
    }
  }

  bool valid() const { return !path_.empty(); }
  const base::FilePath& path() const { return path_; }

  base::Process Launch(const base::CommandLine& command) const {
    base::LaunchOptions options;
    options.start_hidden = true;
    options.current_directory = path_.DirName();
    return base::LaunchProcess(command, options);
  }

  bool LaunchToLook(bool automatic) const {
    base::CommandLine command(path_);
    command.AppendSwitch(automatic ? "browser-start" : "update-silent");
    return Launch(command).IsValid();
  }

 private:
  base::win::ScopedHandle lock_;
  base::FilePath path_;
};

}  // namespace

HandoffResult HandOffUpdate(const std::string& envelope, bool automatic) {
  const VerifiedUpdater updater;
  if (!updater.valid()) {
    return HandoffResult::kFailed;
  }

  HandoffFile file(envelope);
  if (file.path().empty()) {
    return HandoffResult::kFailed;
  }
  base::CommandLine command(updater.path());
  command.AppendArg("--channel-head-v1");
  command.AppendArgPath(file.path());
  if (automatic) {
    command.AppendArg("--browser-start");
  }
  const base::Process process = updater.Launch(command);
  int exit_code = -1;
  if (!process.IsValid()) {
    return HandoffResult::kFailed;
  }
  if (!process.WaitForExitWithTimeout(kHandoffTime, &exit_code)) {
    file.Keep();
    return HandoffResult::kFailed;
  }
  switch (exit_code) {
    case ERROR_SUCCESS:
      return HandoffResult::kAccepted;
    case ERROR_INVALID_DATA:
      return HandoffResult::kRejected;
    case ERROR_SHARING_VIOLATION:
      return HandoffResult::kBusy;
    case ERROR_INVALID_PARAMETER:
      // An updater from before version files, or a folder it can't read them
      // from.
      return updater.LaunchToLook(automatic) ? HandoffResult::kAccepted
                                             : HandoffResult::kFailed;
    default:
      return HandoffResult::kFailed;
  }
}

bool LetUpdaterLook(bool automatic) {
  const VerifiedUpdater updater;
  return updater.valid() && updater.LaunchToLook(automatic);
}

bool IsUpdaterRunning() {
  const base::win::ScopedHandle event(
      OpenEventW(SYNCHRONIZE, FALSE, kRelaunchEvent));
  return event.is_valid();
}

bool RequestRelaunchAfterUpdate() {
  const base::win::ScopedHandle event(
      OpenEventW(EVENT_MODIFY_STATE, FALSE, kRelaunchEvent));
  return event.is_valid() && SetEvent(event.get());
}

}  // namespace krypton
