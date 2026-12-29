// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_SPLIT_MOTION_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_SPLIT_MOTION_H_

#include <vector>

#include "ui/gfx/geometry/rect_f.h"
#include "ui/views/view_tracker.h"

namespace krypton_ui {

// Whether a split's controls and pages may move instead of jump.
[[nodiscard]] bool SplitMotionAllowed(views::View& view);

// Lets the parts of a split glide from where they were to where a new layout
// put them. Only their layers move; every page is resized once.
class SplitMotion {
 public:
  SplitMotion();
  ~SplitMotion();
  SplitMotion(const SplitMotion&) = delete;
  SplitMotion& operator=(const SplitMotion&) = delete;

  // Call before the layout. Parts without a layer or a place don't move.
  void Capture(const std::vector<views::View*>& parts);
  // Call after it.
  void Play();

 private:
  struct Part;
  std::vector<Part> parts_;
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_SPLIT_MOTION_H_
