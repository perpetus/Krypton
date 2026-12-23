// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_APP_KRYPTON_LAUNCH_START_WINDOW_PAINTER_H_
#define CHROME_APP_KRYPTON_LAUNCH_START_WINDOW_PAINTER_H_

#include <cstdint>

#include "base/containers/span.h"

namespace krypton_launch {

struct StartWindowRecord;

// Draws the start window on the CPU, so it needs no graphics device. Pixels are
// premultiplied 0xAARRGGBB, top row first, and arrive cleared to zero.

// The window without its page: frame colours, rounded corners and neutral
// shapes where the sidebar or the bars go. `pixels` covers `record.frame`. The
// area under the page stays transparent, so the two parts can fade separately.
void PaintFrame(const StartWindowRecord& record, base::span<uint32_t> pixels);

// The page. `pixels` covers `record.card`.
void PaintCard(const StartWindowRecord& record, base::span<uint32_t> pixels);

}  // namespace krypton_launch

#endif  // CHROME_APP_KRYPTON_LAUNCH_START_WINDOW_PAINTER_H_
