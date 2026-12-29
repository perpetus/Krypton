// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_SPLIT_ICONS_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_SPLIT_ICONS_H_

namespace gfx {
struct VectorIcon;
}

namespace krypton_ui {

enum class SplitGlyph {
  kBack,
  kForward,
  kReload,
  kStop,
  kCopyLink,
  kSiteSettings,
  kLayout,
  kRemove,
  kExpand,
  kAdd,
  kRearrange,
};

// The artwork of the buttons on a split's pages. Drawn on a 20 DIP grid.
[[nodiscard]] const gfx::VectorIcon& SplitIcon(SplitGlyph glyph);

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_SPLIT_ICONS_H_
