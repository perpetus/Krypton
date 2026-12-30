// Copyright 2026 Krypton Authors
// Use of this source code is governed by the license in the LICENSE file.
#ifndef CHROME_BROWSER_WIN_KRYPTON_UPDATE_SIGNATURE_H_
#define CHROME_BROWSER_WIN_KRYPTON_UPDATE_SIGNATURE_H_

#include <initializer_list>
#include <string_view>

namespace krypton {

// Checks a release signature (ECDSA P-256 with SHA-256, 32 bytes of r and then
// 32 bytes of s) over `parts` put together, with the release key this build
// carries. May load a system library, so call it off the UI thread.
bool VerifyReleaseSignature(std::initializer_list<std::string_view> parts,
                            std::string_view signature);

}  // namespace krypton

#endif  // CHROME_BROWSER_WIN_KRYPTON_UPDATE_SIGNATURE_H_
