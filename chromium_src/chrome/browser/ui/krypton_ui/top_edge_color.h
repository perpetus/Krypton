// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_TOP_EDGE_COLOR_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_TOP_EDGE_COLOR_H_

#include <cstdint>
#include <memory>

#include "base/functional/callback_forward.h"

namespace content {
class WebContents;
}

namespace krypton_ui {

bool ShouldSampleTopEdgeColor(uint32_t layout_flags);

class TopEdgeColor {
 public:
  static std::unique_ptr<TopEdgeColor> Observe(
      content::WebContents& contents,
      base::RepeatingCallback<void(uint32_t)> publish);
  static void ClearCache(content::WebContents& contents);
  virtual ~TopEdgeColor() = default;
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_TOP_EDGE_COLOR_H_
