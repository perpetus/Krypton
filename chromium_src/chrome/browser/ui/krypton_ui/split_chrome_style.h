// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_SPLIT_CHROME_STYLE_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_SPLIT_CHROME_STYLE_H_

#include "base/time/time.h"

// Sizes, in DIPs, and timings of the browser's own controls around a split's
// pages.
namespace krypton_ui::split_style {

inline constexpr int kBarHeight = 34;
inline constexpr int kBarPadding = 4;
inline constexpr int kBarGap = 4;
inline constexpr int kButtonSize = 26;
inline constexpr int kIconSize = 16;
inline constexpr int kButtonRadius = 6;
// Under this width a bar keeps only back, forward, the address and remove.
inline constexpr int kNarrowBar = 320;
inline constexpr int kAddressPadding = 8;
inline constexpr int kAddressMinimum = 96;
inline constexpr int kAddressFontSize = 12;

// The share of the ink that each part of a bar takes.
inline constexpr float kIconOpacity = 0.8f;
inline constexpr float kAddressOpacity = 0.7f;
inline constexpr float kDisabledOpacity = 0.4f;
inline constexpr float kHoverFill = 0.10f;
inline constexpr float kPressedFill = 0.18f;
// Above this relative luminance a page's colour takes dark ink.
inline constexpr float kDarkInkLuminance = 0.179f;

// The handle beside a page, and the row of buttons it opens.
inline constexpr int kHandleWidth = 16;
inline constexpr float kHandleDot = 3;
inline constexpr float kHandleDotGap = 3;
inline constexpr float kHandleOpacity = 0.4f;
// What a bar without a gap beside it leaves at its end for its handle.
inline constexpr int kHandleInBar = 12;
inline constexpr int kPillPadding = 4;
inline constexpr int kPillRadius = 10;
inline constexpr float kPillScale = 0.92f;

// The line that a divider shows under the pointer.
inline constexpr float kDividerWidth = 4;
inline constexpr float kDividerLine = 40;

inline constexpr float kDragOutline = 2;
inline constexpr float kPlaceFill = 0.12f;
inline constexpr int kGhostOffset = 16;
inline constexpr int kGhostWidth = 160;
inline constexpr int kGhostHeight = 90;
inline constexpr int kGhostRadius = 10;
inline constexpr int kGhostTitleWidth = 200;
inline constexpr int kGhostShadow = 24;
// The part of a page along each edge that takes the dragged page beside it.
inline constexpr float kDragEdge = 0.25f;
// A tab from the sidebar crosses this strip without opening a place.
inline constexpr int kDragEdgeInset = 10;

inline constexpr base::TimeDelta kColorFade = base::Milliseconds(200);
inline constexpr base::TimeDelta kButtonFade = base::Milliseconds(120);
inline constexpr base::TimeDelta kPillOpen = base::Milliseconds(120);
inline constexpr base::TimeDelta kPillClose = base::Milliseconds(100);
inline constexpr base::TimeDelta kPillLinger = base::Milliseconds(150);
inline constexpr base::TimeDelta kPageMotion = base::Milliseconds(150);

}  // namespace krypton_ui::split_style

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_SPLIT_CHROME_STYLE_H_
