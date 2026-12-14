#ifndef KRYPTON_UI_ABI_BOOST_H_
#define KRYPTON_UI_ABI_BOOST_H_

#include "krypton_ui/abi/core/types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Persistent user styling. Strings are borrowed only during the call. Colors
 * with alpha 0 inherit the site's appearance. compiled_css is UI-generated. */
typedef struct KrBoost {
  size_t struct_size;
  uint64_t id, revision;
  KrTabId tab;
  uint32_t serial;
  KrStr name, pattern, css, compiled_css, zapped, focused;
  KrColor background, foreground, accent;
  uint32_t font, size, letter_case, appearance, match;
  bool enabled;
  /* Optional tail: normalized color controls; presence follows struct_size. */
  float contrast, brightness, saturation;
  float palette_hue, palette_distance, secondary_rotation;
  bool invert_colors, color_enabled, auto_theme, palette_set;
} KrBoost;
typedef enum KrBoostEdit {
  KR_BOOST_PREVIEW = 0,
  KR_BOOST_COMMIT = 1,
  KR_BOOST_CANCEL = 2,
  KR_BOOST_REMOVE = 3,
  KR_BOOST_ZAP = 4,
  KR_BOOST_FOCUS = 5,
  KR_BOOST_SHARE = 6
} KrBoostEdit;

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* KRYPTON_UI_ABI_BOOST_H_ */
