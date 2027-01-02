// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/sync/sync_text.h"

#include <algorithm>

#include "base/strings/string_util.h"

namespace krypton_ui {

bool IsSyncLabel(std::string_view text, size_t max_bytes) {
  return text.size() <= max_bytes && base::IsStringUTF8(text) &&
         std::ranges::none_of(text, base::IsAsciiControl<char>);
}

}  // namespace krypton_ui
