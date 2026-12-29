// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_DIALOG_STYLE_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_DIALOG_STYLE_H_

#include "third_party/skia/include/core/SkColor.h"

struct KrDialogStyle;

namespace ui {
class ColorProvider;
struct ColorProviderKey;
}  // namespace ui

namespace krypton_ui {

// The look of the dialogs that Chromium draws, so that they fit beside the ones
// the interface draws. Colors are opaque and radii in DIPs.
struct DialogStyle {
  static DialogStyle From(const KrDialogStyle& style);

  bool dark = false;
  SkColor background;
  SkColor text;
  SkColor secondary_text;
  SkColor border;
  SkColor separator;
  SkColor button;
  SkColor button_hover;
  SkColor button_border;
  SkColor field;
  SkColor field_border;
  SkColor accent;
  SkColor accent_text;
  SkColor link;
  int dialog_radius = 8;
  int control_radius = 4;

  friend bool operator==(const DialogStyle&, const DialogStyle&) = default;
};

// Gives the next dialogs this look. Cheap when it's the current one already;
// otherwise Chromium has to work out its colors again, so call it only for a
// dialog that is about to open. Until the first call, dialogs look like the
// system's.
void UseDialogStyle(const DialogStyle& style);
// The look that the dialogs of a light or dark window have now.
[[nodiscard]] DialogStyle CurrentDialogStyle(bool dark);

// Chromium's side: its color pipeline and layout ask for the current look. A
// high contrast theme keeps its own colors.
void AddDialogStyleMixer(ui::ColorProvider* provider,
                         const ui::ColorProviderKey& key);
int DialogRadius();
int DialogControlRadius();

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_DIALOG_STYLE_H_
