// Copyright 2026 Krypton Authors
// Use of this source code is governed by the license in the LICENSE file.
#include "chrome/browser/win/krypton_update_status.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <string_view>
#include <utility>

#include "base/containers/fixed_flat_map.h"
#include "base/containers/span.h"
#include "base/files/file.h"
#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/strings/string_view_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/values.h"
#include "chrome/browser/win/krypton_update_handoff.h"
#include "chrome/browser/win/krypton_update_paths.h"

namespace krypton {
namespace {

using Stage = UpdaterStatus::Stage;

std::atomic<bool> g_update_ready{false};

constexpr auto kStages = base::MakeFixedFlatMap<std::string_view, Stage>({
    {"available", Stage::kDownloading},
    {"checking", Stage::kChecking},
    {"deferred", Stage::kWaitingForConnection},
    {"downloading", Stage::kDownloading},
    {"error", Stage::kFailed},
    {"installing", Stage::kDownloading},
    {"ready", Stage::kReady},
    {"up_to_date", Stage::kUpToDate},
    {"updated", Stage::kUpToDate},
});

std::optional<base::FilePath> StatusPath() {
  const std::optional<base::FilePath> directory = UpdateDirectory();
  if (!directory) {
    return std::nullopt;
  }
  return directory->Append(FILE_PATH_LITERAL("status.json"));
}

}  // namespace

std::optional<UpdaterStatus> ReadUpdaterStatus() {
  const std::optional<base::FilePath> path = StatusPath();
  if (!path) {
    return std::nullopt;
  }
  // The updater replaces the file while it may be open here.
  base::File file(*path, base::File::FLAG_OPEN | base::File::FLAG_READ |
                             base::File::FLAG_WIN_SHARE_DELETE);
  if (!file.IsValid()) {
    return std::nullopt;
  }
  constexpr size_t kLargestStatus = 64 * 1024;
  std::string text;
  std::array<uint8_t, 4096> bytes;
  for (;;) {
    const std::optional<size_t> size = file.ReadAtCurrentPos(bytes);
    if (!size || *size > kLargestStatus - text.size()) {
      return std::nullopt;
    }
    if (*size == 0) {
      break;
    }
    text.append(base::as_string_view(base::span(bytes).first(*size)));
  }
  const auto value = base::JSONReader::ReadDict(text, base::JSON_PARSE_RFC);
  const std::string* state = value ? value->FindString("state") : nullptr;
  if (!state) {
    return std::nullopt;
  }
  UpdaterStatus status;
  if (const auto stage = kStages.find(*state); stage != kStages.end()) {
    status.stage = stage->second;
  }
  status.progress = std::clamp(value->FindInt("progress").value_or(0), 0, 100);
  if (const std::string* message = value->FindString("message")) {
    status.message = base::UTF8ToUTF16(*message);
  }
  if (const std::string* version = value->FindString("version")) {
    status.version = base::Version(*version);
  }
  status.written = base::Time::FromSecondsSinceUnixEpoch(
      value->FindDouble("updated").value_or(0));
  return status;
}

UpdaterStatusWatcher::UpdaterStatusWatcher(Callback callback)
    : callback_(std::move(callback)) {
  const std::optional<base::FilePath> path = StatusPath();
  if (path &&
      watcher_.Watch(*path, base::FilePathWatcher::Type::kNonRecursive,
                     base::BindRepeating(&UpdaterStatusWatcher::OnChanged,
                                         base::Unretained(this)))) {
    Report();
  }
}

UpdaterStatusWatcher::~UpdaterStatusWatcher() = default;

void UpdaterStatusWatcher::OnChanged(const base::FilePath&, bool error) {
  if (!error) {
    Report();
  }
}

void UpdaterStatusWatcher::Report() {
  if (const std::optional<UpdaterStatus> status = ReadUpdaterStatus()) {
    g_update_ready.store(status->stage == Stage::kReady,
                         std::memory_order_release);
    callback_.Run(*status);
  }
}

bool IsUpdateReady() {
  return g_update_ready.load(std::memory_order_acquire) && IsUpdaterRunning();
}

}  // namespace krypton
