#ifndef KRYPTON_UI_ABI_TABS_H_
#define KRYPTON_UI_ABI_TABS_H_

#include "krypton_ui/abi/core/types.h"

#ifdef __cplusplus
extern "C" {
#endif

enum KrTabFlags {
  KR_TAB_PINNED = 1u << 0,   /* shown in the space's pinned section */
  KR_TAB_FAVORITE = 1u << 1, /* shown in the favorites grid (all spaces) */
  KR_TAB_LOADING = 1u << 2,
  KR_TAB_AUDIBLE = 1u << 3,
  KR_TAB_MUTED = 1u << 4,
  KR_TAB_CRASHED = 1u << 5,
  KR_TAB_RECORDING = 1u << 6, /* camera or microphone in use */
  KR_TAB_CAPTURING = 1u << 7, /* screen or tab being shared */
  KR_TAB_ATTENTION = 1u << 8, /* wants attention, e.g. dialog */
  KR_TAB_SLEEPING = 1u << 9,  /* discarded or not loaded; do not wake preview */
  KR_TAB_AGENT_WORKING = 1u << 10, /* active agent task bound to this tab */
  KR_TAB_AWAY_FROM_PIN = 1u
      << 11, /* pinned tab navigated away from its pinned page */
  /* Krypton's own new tab page. The module draws it over the page area. */
  KR_TAB_START_PAGE = 1u << 12
};

typedef struct KrTab {
  size_t struct_size;
  KrTabId id;
  KrSpaceId space;
  uint32_t flags; /* KrTabFlags */
  KrStr title;
  KrStr url;
  KrImageId favicon;
  /* Optional workspace folder; zero means an ordinary tab. */
  KrFolderId folder;
} KrTab;

enum KrTabPreviewFlags {
  KR_TAB_PREVIEW_MEMORY_KNOWN = 1u << 0,
  KR_TAB_PREVIEW_SLEEPING = 1u << 1,
  KR_TAB_PREVIEW_SAMPLE = 1u << 2,
  KR_TAB_PREVIEW_MEMORY_ESTIMATED = 1u << 3,
  KR_TAB_PREVIEW_LABELS_PROVIDED = 1u << 4,
  KR_TAB_PREVIEW_NO_IMAGE = 1u << 5 /* browser intentionally hides preview */
};

/* Optional hover data. Images use put_image/drop_image. Missing memory data
 * is distinct from a measured zero. All values describe this tab, not the
 * entire browser process. The host captures/measures asynchronously. */
typedef struct KrTabPreview {
  size_t struct_size;
  KrTabId tab;
  KrImageId thumbnail;
  uint64_t memory_usage_bytes;
  uint32_t flags; /* KrTabPreviewFlags */
  /* Optional localized browser hover-card labels. When LABELS_PROVIDED is
   * set, all four fields must be present; empty labels deliberately hide
   * that text. Older hosts retain the UI's title/domain/status formatting. */
  KrStr title;
  KrStr domain;
  KrStr memory_text;
  KrStr status;
} KrTabPreview;

/* Tab commands the module carries out itself. The host sends them for keyboard
 * shortcuts; they act on the Space shown in this window. */
typedef enum KrTabCommand {
  KR_TAB_COMMAND_SEARCH = 1,
  /* Close unpinned tabs that are not in use. Never closes the active tab. */
  KR_TAB_COMMAND_CLEAN_UP = 2,
  /* Close every unpinned tab and leave one new tab when none would remain. */
  KR_TAB_COMMAND_CLOSE_ALL = 3
} KrTabCommand;

typedef enum KrSecurityLevel {
  KR_SECURITY_NONE = 0, /* internal pages, nothing to show */
  KR_SECURITY_SECURE = 1,
  KR_SECURITY_INFO = 2,    /* e.g. file:// or a downgraded connection */
  KR_SECURITY_WARNING = 3, /* not secure */
  KR_SECURITY_DANGEROUS = 4
} KrSecurityLevel;

typedef struct KrNavState {
  size_t struct_size;
  bool can_go_back;
  bool can_go_forward;
  bool is_loading;
  uint32_t security;  /* KrSecurityLevel */
  KrStr display_text; /* what the address pill shows, usually the host name */
  KrStr full_url;     /* what the address field edits */
} KrNavState;

enum KrLoadProgressFlags {
  KR_LOAD_PROGRESS_ENABLED = 1u << 0,
  KR_LOAD_PROGRESS_LOADING = 1u << 1,
  KR_LOAD_PROGRESS_SAME_DOCUMENT = 1u << 2
};
/* Active primary-frame HTTP(S) progress. Push after
 * set_active_tab/set_nav_state. navigation_id increases for each navigation;
 * progress is finite in [0,1]. */
typedef struct KrLoadProgress {
  size_t struct_size;
  KrTabId tab;
  uint64_t navigation_id;
  float progress;
  uint32_t flags;
} KrLoadProgress;

/* Anything clickable with an icon: address-bar page actions, site-setting
 * icons, extension buttons, pinned browser actions. The host decides which
 * exist; the module only draws them and reports clicks. */
typedef enum KrActionKind {
  KR_ACTION_PAGE = 0,         /* bookmark star, zoom, translate, ... */
  KR_ACTION_SITE_SETTING = 1, /* blocked popups, camera in use, ... */
  KR_ACTION_EXTENSION = 2,
  KR_ACTION_PINNED = 3,     /* pinned browser actions: history, print, ... */
  KR_ACTION_TOOLBAR = 4,    /* downloads, profile, app menu, ... */
  KR_ACTION_SITE_TOOLS = 5, /* unified site panel; stays in the address field */
  KR_ACTION_COPY_LINK = 6,  /* current-page link; stays in the address field */
  KR_ACTION_TRANSLATE = 7,  /* local page translation; left of site tools */
  KR_ACTION_DICTATION = 8,  /* local voice typing in the command editor */
  KR_ACTION_ZOOM_RESET = 9  /* current page zoom; label is the percentage */
} KrActionKind;

enum KrActionFlags {
  KR_ACTION_VISIBLE = 1u << 0,
  KR_ACTION_ENABLED = 1u << 1,
  KR_ACTION_ACTIVE = 1u << 2,    /* toggled on, e.g. page bookmarked */
  KR_ACTION_ATTENTION = 1u << 3, /* highlight, e.g. update available */
  /* Persistent pinned extension, eligible for move_extension_action.
   * Temporary toolbar popouts do not set this bit. */
  KR_ACTION_REORDERABLE_EXTENSION = 1u << 4
};

typedef struct KrAction {
  size_t struct_size;
  KrActionId id;
  uint32_t kind;  /* KrActionKind */
  uint32_t flags; /* KrActionFlags */
  KrStr label;
  KrStr tooltip;
  KrImageId icon;
  KrStr glyph; /* used when icon is 0: a symbol-font glyph or short text */
  KrStr badge; /* extension badge text, empty for none */
  KrColor badge_color;
  float progress; /* 0..1 for progress rings (downloads), <0 for none */
  /* Optional text colour for `badge`; transparent or absent draws white. The
   * module draws a non-empty `badge` over `icon`, so `icon` must not
   * include one. */
  KrColor badge_text_color;
} KrAction;

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* KRYPTON_UI_ABI_TABS_H_ */
