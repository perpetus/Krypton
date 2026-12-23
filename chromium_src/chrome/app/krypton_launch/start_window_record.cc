// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/app/krypton_launch/start_window_record.h"

#include <windows.h>

#include <algorithm>
#include <cstring>

#include "base/base_paths.h"
#include "base/files/file_path.h"
#include "base/path_service.h"
#include "base/strings/string_util.h"
#include "base/strings/stringprintf.h"
#include "base/strings/utf_string_conversions.h"
#include "base/win/registry.h"
#include "chrome/install_static/install_util.h"

namespace krypton_launch {
namespace {

// Raise this when the layout of StoredRecord changes. Older values are ignored
// and replaced by the next save.
constexpr uint32_t kVersion = 1;

constexpr wchar_t kLayoutValue[] = L"Layout";
constexpr wchar_t kAttemptValue[] = L"Attempt";

enum StoredFlags : uint32_t {
  kMaximized = 1u << 0,
  kReduceMotion = 1u << 1,
  kKnownFlags = kMaximized | kReduceMotion,
};

// The registry value. 32-bit fields only, so it has no padding.
struct StoredRecord {
  uint32_t version;
  uint32_t size;
  Bounds frame;
  Bounds monitor;
  Bounds work_area;
  Bounds card;
  int32_t card_top_radius;
  int32_t card_bottom_radius;
  int32_t window_radius;
  uint32_t dpi;
  uint32_t profile;
  uint32_t flags;
  std::array<uint32_t, 4> frame_colors;
  uint32_t page_color;
  uint32_t checksum;  // Of every byte before it.
};
static_assert(sizeof(StoredRecord) == 120);

template <typename Hash>
Hash Fnv1a(base::span<const uint8_t> bytes, Hash hash, Hash prime) {
  for (const uint8_t byte : bytes) {
    hash = (hash ^ byte) * prime;
  }
  return hash;
}

uint32_t Hash32(base::span<const uint8_t> bytes) {
  return Fnv1a<uint32_t>(bytes, 0x811c9dc5u, 0x01000193u);
}

uint32_t Checksum(const StoredRecord& stored) {
  return Hash32(
      base::byte_span_from_ref(stored).first(offsetof(StoredRecord, checksum)));
}

// Far beyond any desktop, and far below anything that could overflow.
constexpr int32_t kMaxCoordinate = 1 << 16;
constexpr int32_t kMaxSize = 1 << 14;
constexpr int32_t kMinFrameSize = 200;
constexpr int32_t kMinCardSize = 64;
constexpr int32_t kMaxRadius = 256;

bool ValidScreenBounds(const Bounds& bounds) {
  for (const int32_t value :
       {bounds.left, bounds.top, bounds.right, bounds.bottom}) {
    if (value < -kMaxCoordinate || value > kMaxCoordinate) {
      return false;
    }
  }
  return bounds.width() > 0 && bounds.height() > 0 &&
         bounds.width() <= kMaxSize && bounds.height() <= kMaxSize;
}

bool ValidRadius(int32_t radius) {
  return radius >= 0 && radius <= kMaxRadius;
}

bool Opaque(uint32_t color) {
  return (color >> 24) == 0xFF;
}

bool Valid(const StoredRecord& stored) {
  if (!ValidScreenBounds(stored.frame) || !ValidScreenBounds(stored.monitor) ||
      !ValidScreenBounds(stored.work_area) ||
      stored.frame.width() < kMinFrameSize ||
      stored.frame.height() < kMinFrameSize) {
    return false;
  }
  const Bounds& card = stored.card;
  if (card.left < 0 || card.top < 0 || card.right > stored.frame.width() ||
      card.bottom > stored.frame.height() || card.width() < kMinCardSize ||
      card.height() < kMinCardSize) {
    return false;
  }
  return ValidRadius(stored.card_top_radius) &&
         ValidRadius(stored.card_bottom_radius) &&
         ValidRadius(stored.window_radius) &&
         stored.dpi >= USER_DEFAULT_SCREEN_DPI &&
         stored.dpi <= 10 * USER_DEFAULT_SCREEN_DPI &&
         !(stored.flags & ~kKnownFlags) &&
         std::ranges::all_of(stored.frame_colors, Opaque) &&
         (!stored.page_color || Opaque(stored.page_color));
}

std::wstring KeyPath() {
  // Uninstalling deletes this StartWindow key with every copy's values.
  return install_static::GetRegistryPath()
      .append(L"\\StartWindow\\")
      .append(InstallKeyName());
}

base::win::RegKey OpenKey(REGSAM access) {
  return base::win::RegKey(HKEY_CURRENT_USER, KeyPath().c_str(), access);
}

}  // namespace

std::vector<uint8_t> SerializeRecord(const StartWindowRecord& record) {
  StoredRecord stored{
      .version = kVersion,
      .size = sizeof(StoredRecord),
      .frame = record.frame,
      .monitor = record.monitor,
      .work_area = record.work_area,
      .card = record.card,
      .card_top_radius = record.card_top_radius,
      .card_bottom_radius = record.card_bottom_radius,
      .window_radius = record.window_radius,
      .dpi = record.dpi,
      .profile = record.profile,
      .flags = (record.maximized ? kMaximized : 0u) |
               (record.reduce_motion ? kReduceMotion : 0u),
      .frame_colors = record.frame_colors,
      .page_color = record.page_color,
      .checksum = 0,
  };
  stored.checksum = Checksum(stored);
  const auto bytes = base::byte_span_from_ref(stored);
  return std::vector<uint8_t>(bytes.begin(), bytes.end());
}

std::optional<StartWindowRecord> ParseRecord(base::span<const uint8_t> bytes) {
  StoredRecord stored;
  if (bytes.size() != sizeof(stored)) {
    return std::nullopt;
  }
  std::memcpy(&stored, bytes.data(), sizeof(stored));
  if (stored.version != kVersion || stored.size != sizeof(stored) ||
      stored.checksum != Checksum(stored) || !Valid(stored)) {
    return std::nullopt;
  }
  return StartWindowRecord{
      .frame = stored.frame,
      .monitor = stored.monitor,
      .work_area = stored.work_area,
      .card = stored.card,
      .card_top_radius = stored.card_top_radius,
      .card_bottom_radius = stored.card_bottom_radius,
      .window_radius = stored.window_radius,
      .dpi = stored.dpi,
      .profile = stored.profile,
      .maximized = (stored.flags & kMaximized) != 0,
      .reduce_motion = (stored.flags & kReduceMotion) != 0,
      .frame_colors = stored.frame_colors,
      .page_color = stored.page_color,
  };
}

uint32_t HashProfileDirectory(std::wstring_view name) {
  // Folder names are case-insensitive on Windows.
  return Hash32(base::as_byte_span(base::ToLowerASCII(base::WideToUTF8(name))));
}

std::wstring InstallKeyName() {
  base::FilePath directory;
  if (!base::PathService::Get(base::DIR_EXE, &directory)) {
    return L"Unknown";
  }
  const std::string path = base::ToLowerASCII(
      base::WideToUTF8(directory.StripTrailingSeparators().value()));
  return base::ASCIIToWide(base::StringPrintf(
      "%016llx",
      Fnv1a<unsigned long long>(base::as_byte_span(path), 0xcbf29ce484222325ull,
                                0x00000100000001b3ull)));
}

std::optional<StartWindowRecord> ReadRecord() {
  const auto key = OpenKey(KEY_QUERY_VALUE);
  // One byte more than a record, so a longer value fails the size check.
  std::array<uint8_t, sizeof(StoredRecord) + 1> bytes;
  DWORD size = bytes.size();
  DWORD type = REG_NONE;
  if (!key.Valid() ||
      key.ReadValue(kLayoutValue, bytes.data(), &size, &type) !=
          ERROR_SUCCESS ||
      type != REG_BINARY || size > bytes.size()) {
    return std::nullopt;
  }
  return ParseRecord(base::span(bytes).first(size));
}

void WriteRecord(const StartWindowRecord& record) {
  const auto bytes = SerializeRecord(record);
  // Never store what the launcher would refuse.
  if (!ParseRecord(bytes)) {
    return;
  }
  base::win::RegKey key;
  if (key.Create(HKEY_CURRENT_USER, KeyPath().c_str(), KEY_SET_VALUE) ==
      ERROR_SUCCESS) {
    key.WriteValue(kLayoutValue, bytes.data(), static_cast<DWORD>(bytes.size()),
                   REG_BINARY);
  }
}

void EraseRecord() {
  if (auto key = OpenKey(KEY_SET_VALUE); key.Valid()) {
    key.DeleteValue(kLayoutValue);
  }
}

bool BeginAttempt() {
  auto key = OpenKey(KEY_QUERY_VALUE | KEY_SET_VALUE);
  if (!key.Valid()) {
    return false;
  }
  if (key.HasValue(kAttemptValue)) {
    key.DeleteValue(kAttemptValue);
    return false;
  }
  return key.WriteValue(kAttemptValue, DWORD{1}) == ERROR_SUCCESS;
}

void EndAttempt() {
  if (auto key = OpenKey(KEY_SET_VALUE); key.Valid()) {
    key.DeleteValue(kAttemptValue);
  }
}

}  // namespace krypton_launch
