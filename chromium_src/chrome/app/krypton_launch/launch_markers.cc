// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/app/krypton_launch/launch_markers.h"

#include <windows.h>

#include <array>
#include <cstdint>
#include <string>

#include "base/strings/stringprintf.h"

namespace krypton_launch {
namespace {

// Raw Win32 rather than base::File: markers run before the thread pool exists
// and must not trip the UI thread's blocking checks. The handle stays open for
// the life of the process, so only the first marker pays for opening the file.
HANDLE MarkerFile() {
  static const HANDLE file = [] {
    std::array<wchar_t, MAX_PATH> path{};
    const DWORD length =
        ::GetEnvironmentVariableW(L"KRYPTON_LAUNCH_MARKERS", path.data(),
                                  static_cast<DWORD>(path.size()));
    if (!length || length >= path.size()) {
      return INVALID_HANDLE_VALUE;
    }
    return ::CreateFileW(path.data(), FILE_APPEND_DATA,
                         FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                         nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  }();
  return file;
}

uint64_t Ticks(const FILETIME& time) {
  return (uint64_t{time.dwHighDateTime} << 32) | time.dwLowDateTime;
}

}  // namespace

bool LaunchMarkersEnabled() {
  return MarkerFile() != INVALID_HANDLE_VALUE;
}

void MarkLaunch(const char* name) {
  if (!LaunchMarkersEnabled()) {
    return;
  }
  FILETIME now;
  FILETIME created;
  FILETIME exited;
  FILETIME kernel;
  FILETIME user;
  ::GetSystemTimePreciseAsFileTime(&now);
  if (!::GetProcessTimes(::GetCurrentProcess(), &created, &exited, &kernel,
                         &user)) {
    return;
  }
  // FILETIME counts 100 ns intervals.
  const double elapsed =
      static_cast<double>(static_cast<int64_t>(Ticks(now) - Ticks(created))) /
      10000;
  const std::string line = base::StringPrintf(
      "%lu\t%.3f\t%s\r\n", ::GetCurrentProcessId(), elapsed, name);
  DWORD written = 0;
  ::WriteFile(MarkerFile(), line.data(), static_cast<DWORD>(line.size()),
              &written, nullptr);
}

bool IsLaunchStepOff(const wchar_t* variable) {
  std::array<wchar_t, 8> value{};
  const DWORD length = ::GetEnvironmentVariableW(
      variable, value.data(), static_cast<DWORD>(value.size()));
  return length == 1 && value[0] == L'0';
}

}  // namespace krypton_launch
