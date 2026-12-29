// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/dialog_style.h"

#include "base/feature_list.h"
#include "base/numerics/safe_conversions.h"
#include "krypton_ui/abi/dialogs.h"
#include "ui/base/ui_base_features.h"
#include "ui/color/color_id.h"
#include "ui/color/color_mixer.h"
#include "ui/color/color_provider.h"
#include "ui/color/color_provider_key.h"
#include "ui/color/color_provider_manager.h"
#include "ui/color/color_recipe.h"
#include "ui/color/color_transform.h"
#include "ui/native_theme/native_theme.h"

namespace krypton_ui {
namespace {

constexpr SkAlpha kDisabledText = 0x5C;
constexpr SkAlpha kDisabledFill = 0x30;

struct Styles {
  DialogStyle light;
  DialogStyle dark;
  int dialog_radius = 8;
  int control_radius = 4;
};

Styles& CurrentStyles() {
  static Styles styles{
      .light = {.dark = false,
                .background = SkColorSetRGB(0xF3, 0xF3, 0xF3),
                .text = SkColorSetRGB(0x1A, 0x1A, 0x1A),
                .secondary_text = SkColorSetRGB(0x5D, 0x5D, 0x5D),
                .border = SkColorSetRGB(0xD6, 0xD6, 0xD6),
                .separator = SkColorSetRGB(0xE5, 0xE5, 0xE5),
                .button = SkColorSetRGB(0xFB, 0xFB, 0xFB),
                .button_hover = SkColorSetRGB(0xF6, 0xF6, 0xF6),
                .button_border = SkColorSetRGB(0xD9, 0xD9, 0xD9),
                .field = SkColorSetRGB(0xFB, 0xFB, 0xFB),
                .field_border = SkColorSetRGB(0x8A, 0x8A, 0x8A),
                .accent = SkColorSetRGB(0x00, 0x5F, 0xB8),
                .accent_text = SK_ColorWHITE,
                .link = SkColorSetRGB(0x00, 0x3E, 0x92)},
      .dark = {.dark = true,
               .background = SkColorSetRGB(0x20, 0x20, 0x20),
               .text = SK_ColorWHITE,
               .secondary_text = SkColorSetRGB(0xCF, 0xCF, 0xCF),
               .border = SkColorSetRGB(0x3A, 0x3A, 0x3A),
               .separator = SkColorSetRGB(0x33, 0x33, 0x33),
               .button = SkColorSetRGB(0x2D, 0x2D, 0x2D),
               .button_hover = SkColorSetRGB(0x32, 0x32, 0x32),
               .button_border = SkColorSetRGB(0x35, 0x35, 0x35),
               .field = SkColorSetRGB(0x2D, 0x2D, 0x2D),
               .field_border = SkColorSetRGB(0x9A, 0x9A, 0x9A),
               .accent = SkColorSetRGB(0x60, 0xCD, 0xFF),
               .accent_text = SK_ColorBLACK,
               .link = SkColorSetRGB(0x99, 0xEB, 0xFF)}};
  return styles;
}

}  // namespace

// static
DialogStyle DialogStyle::From(const KrDialogStyle& style) {
  // KrColor and SkColor are both 0xAARRGGBB.
  return {.dark = (style.flags & KR_DIALOG_STYLE_DARK) != 0,
          .background = style.background,
          .text = style.text,
          .secondary_text = style.secondary_text,
          .border = style.border,
          .separator = style.separator,
          .button = style.button,
          .button_hover = style.button_hover,
          .button_border = style.button_border,
          .field = style.field,
          .field_border = style.field_border,
          .accent = style.accent,
          .accent_text = style.accent_text,
          .link = style.link,
          .dialog_radius = base::ClampRound(style.dialog_radius),
          .control_radius = base::ClampRound(style.button_radius)};
}

void UseDialogStyle(const DialogStyle& style) {
  auto& styles = CurrentStyles();
  styles.dialog_radius = style.dialog_radius;
  styles.control_radius = style.control_radius;
  auto& current = style.dark ? styles.dark : styles.light;
  if (current == style) {
    return;
  }
  current = style;
  // As Chromium does when the system's accent color changes.
  if (base::FeatureList::IsEnabled(features::kThemeChangeOptimization)) {
    ui::NativeTheme::GetInstanceForNativeUi()->IncrementSystemColorVersion();
  } else {
    ui::ColorProviderManager::Get().ResetColorProviderCache();
  }
}

DialogStyle CurrentDialogStyle(bool dark) {
  const auto& styles = CurrentStyles();
  auto style = dark ? styles.dark : styles.light;
  style.dialog_radius = styles.dialog_radius;
  style.control_radius = styles.control_radius;
  return style;
}

void AddDialogStyleMixer(ui::ColorProvider* provider,
                         const ui::ColorProviderKey& key) {
  if (key.contrast_mode == ui::ColorProviderKey::ContrastMode::kHigh ||
      key.forced_colors != ui::ColorProviderKey::ForcedColors::kNone) {
    return;
  }
  const auto& styles = CurrentStyles();
  const auto& style = key.color_mode == ui::ColorProviderKey::ColorMode::kDark
                          ? styles.dark
                          : styles.light;
  const auto faded = [&](SkColor color, SkAlpha alpha) {
    return ui::AlphaBlend({color}, {style.background}, alpha);
  };
  // Controls and dialogs only. Menus, icons and the colors that others are
  // derived from also reach the interface and the browser's pages.
  auto& mixer = provider->AddMixer();
  mixer[ui::kColorBubbleBackground] = {style.background};
  mixer[ui::kColorBubbleBorder] = {style.border};
  mixer[ui::kColorBubbleFooterBackground] = {style.background};
  mixer[ui::kColorBubbleFooterBorder] = {style.separator};
  mixer[ui::kColorDialogBackground] = {style.background};
  mixer[ui::kColorDialogForeground] = {style.text};
  mixer[ui::kColorLabelForeground] = {style.text};
  mixer[ui::kColorLabelForegroundSecondary] = {style.secondary_text};

  mixer[ui::kColorButtonBackground] = {style.button};
  mixer[ui::kColorButtonBackgroundPressed] = {style.button_hover};
  mixer[ui::kColorButtonBorder] = {style.button_border};
  mixer[ui::kColorButtonBorderDisabled] = {style.button_border};
  mixer[ui::kColorButtonForeground] = {style.text};
  mixer[ui::kColorButtonForegroundDisabled] = faded(style.text, kDisabledText);
  mixer[ui::kColorButtonBackgroundProminent] = {style.accent};
  mixer[ui::kColorButtonBackgroundProminentFocused] = {style.accent};
  mixer[ui::kColorButtonBackgroundProminentDisabled] =
      faded(style.text, kDisabledFill);
  mixer[ui::kColorButtonForegroundProminent] = {style.accent_text};
  mixer[ui::kColorButtonBackgroundTonal] = {style.button};
  mixer[ui::kColorButtonBackgroundTonalFocused] = {style.button};
  mixer[ui::kColorButtonBackgroundTonalDisabled] = {style.button};
  mixer[ui::kColorButtonForegroundTonal] = {style.text};

  mixer[ui::kColorCheckboxContainer] = {style.accent};
  mixer[ui::kColorCheckboxCheck] = {style.accent_text};
  mixer[ui::kColorCheckboxOutline] = {style.field_border};
  mixer[ui::kColorCheckboxForegroundChecked] = {style.accent};
  mixer[ui::kColorCheckboxForegroundUnchecked] = {style.field_border};
  mixer[ui::kColorRadioButtonForegroundChecked] = {style.accent};
  mixer[ui::kColorRadioButtonForegroundUnchecked] = {style.field_border};

  mixer[ui::kColorComboboxBackground] = {style.field};
  mixer[ui::kColorComboboxContainerOutline] = {style.field_border};
  mixer[ui::kColorTextfieldBackground] = {style.field};
  mixer[ui::kColorTextfieldForeground] = {style.text};
  mixer[ui::kColorTextfieldForegroundLabel] = {style.secondary_text};
  mixer[ui::kColorTextfieldForegroundPlaceholder] = {style.secondary_text};
  mixer[ui::kColorTextfieldForegroundIcon] = {style.secondary_text};
  mixer[ui::kColorTextfieldOutline] = {style.field_border};
  mixer[ui::kColorFocusableBorderFocused] = {style.accent};

  for (const auto id :
       {ui::kColorLinkForeground, ui::kColorLinkForegroundDefault,
        ui::kColorLinkForegroundOnBubbleFooter, ui::kColorLinkForegroundPressed,
        ui::kColorLinkForegroundPressedDefault,
        ui::kColorLinkForegroundPressedOnBubbleFooter}) {
    mixer[id] = {style.link};
  }
}

int DialogRadius() {
  return CurrentStyles().dialog_radius;
}

int DialogControlRadius() {
  return CurrentStyles().control_radius;
}

}  // namespace krypton_ui
