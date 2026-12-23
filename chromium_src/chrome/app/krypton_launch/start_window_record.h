// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_APP_KRYPTON_LAUNCH_START_WINDOW_RECORD_H_
#define CHROME_APP_KRYPTON_LAUNCH_START_WINDOW_RECORD_H_

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/containers/span.h"

namespace krypton_launch {

// Physical pixels, right and bottom exclusive, like a Win32 RECT.
struct Bounds {
  int32_t left = 0;
  int32_t top = 0;
  int32_t right = 0;
  int32_t bottom = 0;

  [[nodiscard]] int32_t width() const { return right - left; }
  [[nodiscard]] int32_t height() const { return bottom - top; }
  bool operator==(const Bounds&) const = default;
};

// Everything the start window knows about the last browser window: where it was
// and a few colours. Never a title, an address, an icon or anything from an
// Incognito window.
struct StartWindowRecord {
  Bounds frame;    // Visible bounds of the window, in screen pixels.
  Bounds monitor;  // The monitor it was on; a change drops the record.
  Bounds work_area;
  Bounds card;  // The page area, relative to `frame`.
  int32_t card_top_radius = 0;
  int32_t card_bottom_radius = 0;
  int32_t window_radius = 0;
  uint32_t dpi = 0;
  uint32_t profile = 0;  // HashProfileDirectory() of its profile.
  bool maximized = false;
  bool reduce_motion = false;
  // 0xFFRRGGBB at the frame's corners: top left, top right, bottom left, bottom
  // right. Everything between them is interpolated.
  std::array<uint32_t, 4> frame_colors{};
  uint32_t page_color = 0;  // 0xFFRRGGBB, or 0 when the page shows the frame.

  bool operator==(const StartWindowRecord&) const = default;
};

[[nodiscard]] std::vector<uint8_t> SerializeRecord(
    const StartWindowRecord& record);
// Rejects another version, a damaged value and any number out of range.
[[nodiscard]] std::optional<StartWindowRecord> ParseRecord(
    base::span<const uint8_t> bytes);

// `name` is the profile's folder name, as --profile-directory takes it.
[[nodiscard]] uint32_t HashProfileDirectory(std::wstring_view name);

// Identifies this copy of the browser by its folder. Two copies can share the
// registry and a profile, and neither may use the other's record.
[[nodiscard]] std::wstring InstallKeyName();

// Registry access. Slow enough to keep off the UI thread.
[[nodiscard]] std::optional<StartWindowRecord> ReadRecord();
void WriteRecord(const StartWindowRecord& record);
void EraseRecord();

// Crash guard. An attempt starts before the window shows and ends after it has
// left cleanly. Finding an unfinished one means the last launch did not get
// that far: it is cleared, and this launch goes without a start window.
[[nodiscard]] bool BeginAttempt();
void EndAttempt();

}  // namespace krypton_launch

#endif  // CHROME_APP_KRYPTON_LAUNCH_START_WINDOW_RECORD_H_
