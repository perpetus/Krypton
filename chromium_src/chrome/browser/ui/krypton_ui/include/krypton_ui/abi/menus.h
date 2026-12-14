#ifndef KRYPTON_UI_ABI_MENUS_H_
#define KRYPTON_UI_ABI_MENUS_H_

#include "krypton_ui/abi/core/types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Menus arrive flattened: menus[0] is the root, and an item with
 * submenu >= 0 opens menus[submenu]. */
typedef enum KrMenuItemType {
  KR_MENU_ITEM_COMMAND = 0,
  KR_MENU_ITEM_CHECK = 1,
  KR_MENU_ITEM_RADIO = 2,
  KR_MENU_ITEM_SEPARATOR = 3,
  KR_MENU_ITEM_SUBMENU = 4,
  KR_MENU_ITEM_TITLE = 5,
  KR_MENU_ITEM_HEADER = 6,   /* panel header; submenu contains its actions */
  KR_MENU_ITEM_CONTROLS = 7, /* inline panel controls from submenu */
  KR_MENU_ITEM_GRID = 8,     /* four-column icon tiles from submenu */
  KR_MENU_ITEM_SECTION = 9,  /* heading with trailing actions from submenu */
  KR_MENU_ITEM_FOOTER = 10   /* footer buttons from submenu */
} KrMenuItemType;

enum KrMenuItemFlags {
  KR_MENU_ITEM_ENABLED = 1u << 0,
  KR_MENU_ITEM_CHECKED = 1u << 1,
  KR_MENU_ITEM_KEEP_OPEN = 1u << 2, /* panel command updates without dismissal */
  KR_MENU_ITEM_MORE = 1u << 3      /* listed only in the full menu */
};

/* Source component metadata is independent of the current menu renderer.
 * Preserve invisible rows and unused attributes. Source enum/color ids are
 * informational host values. Every nested pointer is borrowed only for the
 * show_menu call, just like the containing menu and its strings. */
enum KrMenuMetadataFlags {
  KR_MENU_META_VISIBLE = 1u << 0,
  KR_MENU_META_DYNAMIC = 1u << 1,
  KR_MENU_META_MAY_HAVE_MNEMONICS = 1u << 2,
  KR_MENU_META_MINOR_TEXT_IS_URL = 1u << 3,
  KR_MENU_META_MINOR_ICON_ON_RIGHT = 1u << 4,
  KR_MENU_META_FORCE_ACCELERATOR = 1u << 5,
  KR_MENU_META_ALERTED = 1u << 6,
  KR_MENU_META_NEW_FEATURE = 1u << 7,
  KR_MENU_META_BUTTON_GROUP_MEMBER = 1u << 8,
  KR_MENU_META_ACTIONABLE_SUBMENU = 1u << 9,
  KR_MENU_META_CUSTOM_FONT = 1u << 10
};

typedef struct KrKeyboardAccelerator {
  size_t struct_size;
  uint32_t key_code;
  int32_t modifiers;
  uint32_t key_state;
  int64_t time_ticks_us;
  int32_t source_device_id;
  bool interrupted_by_mouse_event;
} KrKeyboardAccelerator;

enum KrMenuFontFlags {
  KR_MENU_FONT_ANTIALIASING = 1u << 0,
  KR_MENU_FONT_SUBPIXEL_POSITIONING = 1u << 1,
  KR_MENU_FONT_AUTOHINTER = 1u << 2,
  KR_MENU_FONT_USE_BITMAPS = 1u << 3
};
typedef struct KrMenuFont {
  size_t struct_size;
  KrStr family;
  const KrStr* actual_families;
  size_t actual_family_count;
  int32_t size_pixels;
  int32_t style;
  int32_t weight;
  int32_t height;
  int32_t baseline;
  int32_t cap_height;
  uint32_t render_flags; /* KrMenuFontFlags */
  uint32_t hinting;
  uint32_t subpixel_rendering;
  float text_contrast;
  float text_gamma;
} KrMenuFont;

enum KrMenuColorRole {
  KR_MENU_COLOR_FOREGROUND = 0,
  KR_MENU_COLOR_SUBMENU_BACKGROUND = 1,
  KR_MENU_COLOR_SELECTED_BACKGROUND = 2
};
typedef struct KrMenuColor {
  size_t struct_size;
  uint32_t role; /* KrMenuColorRole */
  int32_t semantic_id;
  bool resolved; /* false retains the semantic id without inventing RGBA */
  KrColor color;
} KrMenuColor;

typedef struct KrMenuItemMetadata {
  size_t struct_size;
  int32_t source_type;
  int32_t source_command_id;
  uint64_t source_index;
  int32_t source_button_type; /* -1: ordinary row; otherwise host button type */
  uint64_t source_button_index;
  uint32_t flags; /* KrMenuMetadataFlags */
  int32_t radio_group;
  int32_t separator_type;
  uint32_t badge_type; /* 0: none, 1: new, 2: preview */
  KrStr secondary_label;
  KrStr minor_text;
  KrStr accessible_name;
  KrStr element_identifier;
  KrStr button_row_label;
  KrImageId minor_icon;
  const KrKeyboardAccelerator* keyboard_accelerator;
  const KrMenuFont* fonts; /* source fallback order; empty uses module font */
  size_t font_count;
  size_t font_size;
  const KrMenuColor* colors;
  size_t color_count;
  size_t color_size;
  /* Aggregate source font-list metrics, distinct from each font's metrics. */
  int32_t font_style;
  int32_t font_size_pixels;
  int32_t font_weight;
  int32_t font_height;
  int32_t font_baseline;
  int32_t font_cap_height;
} KrMenuItemMetadata;

typedef struct KrMenuItem {
  size_t struct_size;
  int32_t command_id;
  uint32_t type;  /* KrMenuItemType */
  uint32_t flags; /* KrMenuItemFlags */
  KrStr label;
  KrStr accelerator; /* display text only, e.g. "Ctrl+T" */
  KrImageId icon;
  int32_t submenu; /* index into the menus array, -1 for none */
  KrStr glyph;     /* UTF-8 native symbol glyph; empty uses icon. */
  /* Optional sized tail. Older ABI v2 producers end at glyph. */
  const KrMenuItemMetadata* metadata;
  /* Optional tile badge, copied during delivery. Empty hides the badge. */
  KrStr badge;
  KrColor badge_color;
  /* Optional. Stable action id for an unpinned extension tile in the
   * More tools grid. Zero for pinned tiles and unrelated menu items. */
  KrActionId reorderable_extension;
} KrMenuItem;

typedef struct KrMenu {
  size_t struct_size;
  const KrMenuItem* items;
  size_t count;
  size_t item_size; /* byte stride, normally sizeof(KrMenuItem) */
} KrMenu;

/* Source aliases for existing menu entry points. All v2 menus use the same
 * extensible item record; no growable record is embedded before another field.
 */
typedef KrMenuItem KrMenuItemWithGlyph;
typedef KrMenu KrMenuWithGlyphs;

typedef enum KrMenuKind {
  KR_MENU_APP = 0,
  KR_MENU_TAB = 1, /* target: tab id */
  KR_MENU_BACK_HISTORY = 2,
  KR_MENU_FORWARD_HISTORY = 3,
  KR_MENU_RELOAD = 4,
  KR_MENU_ACTION = 5,  /* target: action id */
  KR_MENU_SIDEBAR = 6, /* target: KrSidebarZone; zero keeps the frame menu */
  KR_MENU_SPACE = 7,   /* target: space id */
  KR_MENU_SETTINGS = 8,
  KR_MENU_THEME = 9,
  KR_MENU_CREATE = 10, /* the sidebar's "+" button: new tab, window, ... */
  KR_MENU_PAGE = 11,
  KR_MENU_WORKSPACES = 12,
  KR_MENU_LIBRARY = 13,
  KR_MENU_SITE_DATA = 14,
  KR_MENU_SIDEBAR_LAYOUT = 15,
  KR_MENU_SECURITY = 16,
  KR_MENU_DOWNLOAD = 17,             /* target: KrDownloadId */
  KR_MENU_LIBRARY_ITEM = 18,         /* target: KrLibraryItemId */
  KR_MENU_QUICK_WINDOW_SPACES = 19,  /* target: zero */
  KR_MENU_QUICK_WINDOW_PROFILES = 20 /* target: zero */
} KrMenuKind;

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* KRYPTON_UI_ABI_MENUS_H_ */
