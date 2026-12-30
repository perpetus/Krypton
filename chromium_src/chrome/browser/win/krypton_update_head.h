// Copyright 2026 Krypton Authors
// Use of this source code is governed by the license in the LICENSE file.
#ifndef CHROME_BROWSER_WIN_KRYPTON_UPDATE_HEAD_H_
#define CHROME_BROWSER_WIN_KRYPTON_UPDATE_HEAD_H_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

#include "base/time/time.h"
#include "base/version.h"
#include "build/build_config.h"

namespace krypton {

// The processor this build updates, as the release files name it.
#if defined(ARCH_CPU_ARM64)
inline constexpr char kUpdateProcessor[] = "arm64";
#else
inline constexpr char kUpdateProcessor[] = "x64";
#endif

// The head is the small signed file that names a channel's newest version. No
// valid head is larger than this.
inline constexpr size_t kUpdateHeadMaxBytes = 2048;

struct UpdateHead {
  // Grows with every publication, also when the version stays the same.
  int64_t sequence = 0;
  int64_t issued_seconds = 0;
  int64_t expires_seconds = 0;
  base::Version version;
};

// Checks the envelope's shape and its signature before reading its text.
// Returns nothing unless the whole file is authentic and for this processor's
// channel. Whether it is still valid by the clock is IsFresh()'s question.
std::optional<UpdateHead> ParseUpdateHead(std::string_view envelope);

bool IsFresh(const UpdateHead& head, base::Time now);

// True when both envelopes sign the same content. Signing the same content
// twice gives two different signatures, so those aren't compared.
bool SameSignedContent(std::string_view envelope, std::string_view other);

}  // namespace krypton

#endif  // CHROME_BROWSER_WIN_KRYPTON_UPDATE_HEAD_H_
