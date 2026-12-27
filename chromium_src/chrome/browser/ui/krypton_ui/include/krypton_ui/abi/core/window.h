#ifndef KRYPTON_UI_ABI_CORE_WINDOW_H_
#define KRYPTON_UI_ABI_CORE_WINDOW_H_

#include "krypton_ui/abi/core/types.h"

#ifdef __cplusplus
extern "C" {
#endif

enum KrWindowFlags {
  KR_WINDOW_ACTIVE = 1u << 0,
  KR_WINDOW_MAXIMIZED = 1u << 1,
  KR_WINDOW_FULLSCREEN = 1u << 2,     /* browser full screen (F11) */
  KR_WINDOW_TAB_FULLSCREEN = 1u << 3, /* a page went full screen */
  KR_WINDOW_QUICK = 1u
      << 4, /* quick window: slim bar only; fixed for the window's lifetime */
  /* The host shows native rows between the top bar and the page. */
  KR_WINDOW_CONTENT_ROWS = 1u << 5,
  /* An edge of the window lies against another window or the screen's edge.
   * Its corners are square then, as when it is maximized. */
  KR_WINDOW_TILED = 1u << 6,
};

typedef struct KrWindowState {
  size_t struct_size;
  uint32_t flags;     /* KrWindowFlags */
  float scale_factor; /* physical pixels per DIP */
  KrRect client;      /* client area in DIPs, origin is always 0,0 */
} KrWindowState;

enum KrLayoutFlags {
  KR_LAYOUT_SIDEBAR_RIGHT = 1u << 0,
  KR_LAYOUT_SIDEBAR_COLLAPSED = 1u
      << 1, /* fully hidden; retained for old hosts */
  KR_LAYOUT_SIDEBAR_AUTOHIDE = 1u << 2, /* reveal on hover at the edge */
  KR_LAYOUT_TOOLBAR_SINGLE = 1u
      << 3, /* Only Sidebar; otherwise sidebar + top bar */
  KR_LAYOUT_TOOLBAR_COLLAPSED = 1u
      << 4, /* Collapsed Sidebar + top bar; wins over SINGLE */
  KR_LAYOUT_SIDEBAR_ICON_ONLY = 1u
      << 5, /* keep the sidebar's compact icon rail */
  KR_LAYOUT_COMPACT_MODE = 1u << 6,
  KR_LAYOUT_COMPACT_HIDE_SIDEBAR = 1u << 7,
  KR_LAYOUT_COMPACT_HIDE_TOOLBAR = 1u << 8,
  /* Hide targets apply with COMPACT_MODE. Without explicit targets, neither
   * bit hides the sidebar in Vertical, or top chrome in horizontal layouts.
   * Reveals overlay the page without changing its bounds. */
  /* Horizontal layouts are mutually exclusive. With none set, the existing
   * vertical-sidebar flags apply. Switching orientation may retain them. */
  KR_LAYOUT_TABS_CLASSIC = 1u << 9,
  KR_LAYOUT_TABS_COMPACT = 1u << 10,
  KR_LAYOUT_TABS_DYNAMIC = 1u << 11,
  KR_LAYOUT_CENTERED_ADDRESS = 1u << 12,
  KR_LAYOUT_MINIMAL_ADDRESS = 1u << 13,
  KR_LAYOUT_SQUARE_FRAME = 1u << 14, /* rounded frame is the default */
  KR_LAYOUT_COMPACT_TARGETS_EXPLICIT = 1u
      << 15, /* no hide targets: both pinned */
  KR_LAYOUT_WORKSPACE_SWIPE = 1u
      << 16, /* horizontal touchpad swipe on sidebar */
  /* With sleep_tab, middle-click sleeps pinned tabs and Essentials.
   * Zero preserves close on middle-click. */
  KR_LAYOUT_MIDDLE_CLICK_SLEEP = 1u << 17,
  /* Links from other apps open in the main window. Zero uses the quick window.
   */
  KR_LAYOUT_EXTERNAL_LINKS_IN_MAIN = 1u << 18,
  KR_LAYOUT_GLANCE_SHIFT_CLICK_OFF = 1u << 19,
  KR_LAYOUT_GLANCE_CROSS_SITE_OFF = 1u << 20,
  KR_LAYOUT_QUICK_WINDOW_GLOBAL_SHORTCUT_OFF = 1u << 21,
  KR_LAYOUT_NARROW_SIDEBAR_RAIL = 1u << 22,
  KR_LAYOUT_COMPACT_PAGE_BORDERS = 1u << 23,
  /* Supplies edge-to-edge geometry for the existing compact reveal flags. */
  KR_LAYOUT_FRAMELESS_MODE = 1u << 24,
  /* Selects minimal page margins, taking precedence over compact borders. */
  KR_LAYOUT_MINIMAL_MARGINS = 1u << 25,
  /* Match a docked top bar to the active page when its color is known. */
  KR_LAYOUT_SEAMLESS_TOOLBAR = 1u << 26,
  /* Vertical tab lists: a new tab goes after the existing ones. Zero opens it
   * at the top. Tabs opened from a page always stay next to that page. */
  KR_LAYOUT_NEW_TABS_AT_END = 1u << 27,
};

typedef struct KrLayoutPrefs {
  size_t struct_size;
  uint32_t flags; /* KrLayoutFlags */
  float sidebar_width;
} KrLayoutPrefs;

typedef enum KrNavCommand {
  KR_NAV_BACK = 0,
  KR_NAV_FORWARD = 1,
  KR_NAV_RELOAD = 2,
  KR_NAV_STOP = 3,
  KR_NAV_HOME = 4
} KrNavCommand;

typedef enum KrDisposition {
  KR_OPEN_CURRENT_TAB = 0,
  KR_OPEN_NEW_TAB = 1,
  KR_OPEN_NEW_BACKGROUND_TAB = 2,
  KR_OPEN_NEW_WINDOW = 3
} KrDisposition;

typedef enum KrWindowCommand {
  KR_WINDOW_MINIMIZE = 0,
  KR_WINDOW_TOGGLE_MAXIMIZE = 1,
  KR_WINDOW_CLOSE = 2
} KrWindowCommand;

/* Context of an empty-space sidebar menu. Existing tab/folder menus take
 * precedence over these zones. No new function slots or ABI version needed. */
typedef enum KrSidebarZone {
  KR_SIDEBAR_FRAME = 0,
  KR_SIDEBAR_TABS = 1,
  KR_SIDEBAR_ESSENTIALS = 2
} KrSidebarZone;

/* Anchors tell the host where native elements are, so its own popups
 * (permission prompts, extension popups, Page Info...) open from them. */
typedef enum KrAnchorKind {
  KR_ANCHOR_ELEMENT = 0, /* id: KrElement */
  KR_ANCHOR_ACTION = 1,  /* id: KrActionId */
  KR_ANCHOR_TAB = 2      /* id: KrTabId */
} KrAnchorKind;

typedef enum KrElement {
  KR_ELEMENT_ADDRESS = 1,
  KR_ELEMENT_SECURITY_CHIP = 2,
  KR_ELEMENT_BACK = 3,
  KR_ELEMENT_FORWARD = 4,
  KR_ELEMENT_RELOAD = 5,
  KR_ELEMENT_NEW_TAB = 6,
  KR_ELEMENT_APP_MENU = 7,
  KR_ELEMENT_SIDEBAR = 8,
  KR_ELEMENT_TOOLBAR = 9,
  KR_ELEMENT_SIDEBAR_TOGGLE = 10,
  KR_ELEMENT_LIBRARY = 11,
  KR_ELEMENT_CREATE = 12,
  KR_ELEMENT_WORKSPACE = 13,
  KR_ELEMENT_COMPACT_MODE = 14
} KrElement;

/* A semantic focus target uses the same identities as published anchors.
 * Focus does not activate a tab or invoke an action. */
typedef struct KrNativeFocus {
  size_t struct_size;
  uint32_t kind; /* KrAnchorKind */
  uint64_t id;
} KrNativeFocus;

typedef struct KrShellMetrics {
  size_t struct_size;
  float minimum_client_width; /* DIPs; host adds its native frame insets */
  float minimum_client_height;
} KrShellMetrics;

/* Presentation for a quick window. Strings are borrowed for the call.
 * The active Space and its full name come from set_spaces. */
typedef struct KrQuickWindowInfo {
  size_t struct_size;
  KrSpaceId space; /* active destination, also published through set_spaces */
  KrStr space_short_name; /* at most 16 graphemes, using a middle ellipsis */
  KrStr promote_shortcut; /* formatted current binding, or empty */
  KrStr close_shortcut;   /* formatted current binding, or empty */
  bool show_intro;        /* based on the profile's persistent dismissal */
  /* Optional alignment fields. An empty profile_name hides the pill. */
  KrStr profile_name;  /* localized name of the current browser profile */
  KrStr profile_glyph; /* optional Segoe Fluent glyph or emoji */
  bool address_only;   /* address field without page or caption controls */
} KrQuickWindowInfo;

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* KRYPTON_UI_ABI_CORE_WINDOW_H_ */
