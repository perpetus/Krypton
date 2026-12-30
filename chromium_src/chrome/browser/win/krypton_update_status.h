// Copyright 2026 Krypton Authors
// Use of this source code is governed by the license in the LICENSE file.
#ifndef CHROME_BROWSER_WIN_KRYPTON_UPDATE_STATUS_H_
#define CHROME_BROWSER_WIN_KRYPTON_UPDATE_STATUS_H_

#include <optional>
#include <string>

#include "base/files/file_path.h"
#include "base/files/file_path_watcher.h"
#include "base/functional/callback.h"
#include "base/time/time.h"
#include "base/version.h"

namespace krypton {

// What the updater last wrote about its work.
struct UpdaterStatus {
  enum class Stage {
    kChecking,
    kDownloading,
    // The update is there and gets installed when the browser closes.
    kReady,
    kUpToDate,
    // The updater waits for a connection that isn't metered.
    kWaitingForConnection,
    kFailed,
  };
  Stage stage = Stage::kChecking;
  int progress = 0;
  std::u16string message;
  base::Version version;
  base::Time written;
};

std::optional<UpdaterStatus> ReadUpdaterStatus();

// Runs `callback` with the current status, and again whenever it changes. Reads
// a small file, so it lives off the UI thread.
class UpdaterStatusWatcher {
 public:
  using Callback = base::RepeatingCallback<void(const UpdaterStatus&)>;
  explicit UpdaterStatusWatcher(Callback callback);
  UpdaterStatusWatcher(const UpdaterStatusWatcher&) = delete;
  UpdaterStatusWatcher& operator=(const UpdaterStatusWatcher&) = delete;
  ~UpdaterStatusWatcher();

 private:
  void OnChanged(const base::FilePath& path, bool error);
  void Report();

  const Callback callback_;
  base::FilePathWatcher watcher_;
};

// True once the updater reported a finished download in this session and still
// waits for the browser to close.
bool IsUpdateReady();

}  // namespace krypton

#endif  // CHROME_BROWSER_WIN_KRYPTON_UPDATE_STATUS_H_
