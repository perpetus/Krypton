// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_PAGE_CAPTURE_KEYS_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_PAGE_CAPTURE_KEYS_H_

#include <memory>

#include "base/functional/callback_forward.h"
#include "ui/gfx/native_ui_types.h"

namespace ui {
class KeyEvent;
}

namespace krypton_ui {

// Offers the page's key presses to a page capture first. The capture's overlay
// never takes keyboard focus, so the page keeps its own.
class PageCaptureKeys {
 public:
  // Returns whether the capture used the key, which the page then never gets.
  using Handler = base::RepeatingCallback<bool(const ui::KeyEvent&)>;

  static std::unique_ptr<PageCaptureKeys> Create(gfx::NativeView page,
                                                 Handler handler);
  virtual ~PageCaptureKeys() = default;
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_PAGE_CAPTURE_KEYS_H_
