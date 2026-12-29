// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_PAGE_CAPTURE_BUTTON_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_PAGE_CAPTURE_BUTTON_H_

#include <string>

#include "chrome/browser/ui/krypton_ui/dialog_style.h"
#include "chrome/browser/ui/krypton_ui/page_capture_icons.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/gfx/font_list.h"
#include "ui/views/controls/button/button.h"

namespace krypton_ui {

// The text of the capture overlay: the size of the interface's own, 14 DIPs.
[[nodiscard]] gfx::FontList CaptureFont();

// A button of the capture overlay, which looks like the interface's.
class CaptureButton final : public views::Button {
  METADATA_HEADER(CaptureButton, views::Button)

 public:
  static constexpr int kHeight = 32;

  enum class Kind {
    kSubtle,    // No fill until the pointer is over it.
    kStandard,  // Beside an accent one.
    kAccent,    // What Enter does.
  };

  CaptureButton(PressedCallback callback,
                Kind kind,
                CaptureIcon icon,
                std::u16string label,
                std::u16string tooltip,
                const DialogStyle& style);
  ~CaptureButton() override;

  // Leaves only the icon, for a page with little room.
  void SetLabelShown(bool shown);

  // views::Button:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override;
  void PaintButtonContents(gfx::Canvas* canvas) override;

 private:
  [[nodiscard]] bool has_label() const {
    return label_shown_ && !label_.empty();
  }

  const Kind kind_;
  const CaptureIcon icon_;
  const std::u16string label_;
  const DialogStyle style_;
  const gfx::FontList font_;
  // Measured once. The label never changes.
  const int label_width_;
  bool label_shown_ = true;
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_PAGE_CAPTURE_BUTTON_H_
