// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_SPLIT_BUTTON_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_SPLIT_BUTTON_H_

#include <string>

#include "chrome/browser/ui/krypton_ui/split_icons.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/views/controls/button/button.h"

namespace krypton_ui {

// An icon button on a split's pages. A press never moves the keyboard focus.
class SplitButton : public views::Button {
  METADATA_HEADER(SplitButton, views::Button)

 public:
  SplitButton(PressedCallback callback,
              SplitGlyph glyph,
              const std::u16string& name);
  ~SplitButton() override;

  void SetInk(SkColor ink);
  void SetGlyph(SplitGlyph glyph, const std::u16string& name);

 protected:
  // views::Button:
  void PaintButtonContents(gfx::Canvas* canvas) override;
  void StateChanged(ButtonState old_state) override;

 private:
  SplitGlyph glyph_;
  SkColor ink_ = SK_ColorBLACK;
};

// `ink` with this share of its opacity.
[[nodiscard]] SkColor SplitInk(SkColor ink, float share);

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_SPLIT_BUTTON_H_
