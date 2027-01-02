#ifndef KRYPTON_UI_ABI_THEME_H_
#define KRYPTON_UI_ABI_THEME_H_

#include "krypton_ui/abi/core/types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct KrTheme {
  size_t struct_size;
  bool dark;
  bool incognito;
  bool high_contrast;
  KrColor accent;
} KrTheme;

enum KrThemeScheme {
  KR_THEME_SYSTEM = 0,
  KR_THEME_LIGHT = 1,
  KR_THEME_DARK = 2
};
enum KrThemeHarmony {
  KR_THEME_FLOATING = 0,
  KR_THEME_COMPLEMENTARY = 1,
  KR_THEME_SINGLE_ANALOGOUS = 2,
  KR_THEME_SPLIT_COMPLEMENTARY = 3,
  KR_THEME_ANALOGOUS = 4,
  KR_THEME_TRIADIC = 5
};
enum KrThemeColorMode {
  KR_THEME_POSITION = 0,
  KR_THEME_LIGHTNESS = 1,
  KR_THEME_GRAYSCALE = 2
};
enum KrWorkspaceThemeFlags { KR_THEME_CUSTOMIZED = 1u << 0 };
typedef struct KrThemePoint {
  float x, y; /* normalized canvas coordinates, independent of display scale */
  KrColor color;
} KrThemePoint;
typedef struct KrWorkspaceTheme {
  size_t struct_size;
  KrSpaceId space; /* zero means the current/default workspace */
  uint32_t flags;
  uint32_t scheme;
  uint32_t harmony;
  uint32_t mode;
  uint32_t point_count; /* 0..3; points[0] is the primary color */
  float opacity;
  float texture;   /* 0..1, quantized to sixteenths by the editor */
  float lightness; /* 0..100 */
  KrThemePoint points[3];
} KrWorkspaceTheme;

enum KrColorScheme {
  KR_COLOR_SYSTEM = 0,
  KR_COLOR_LIGHT = 1,
  KR_COLOR_DARK = 2
};
enum KrMenuMaterial {
  KR_MENU_MATERIAL_DEFAULT = 0,
  KR_MENU_MATERIAL_SOLID = 1,
  KR_MENU_MATERIAL_MICA = 2,
  KR_MENU_MATERIAL_ACRYLIC = 3,
  KR_MENU_MATERIAL_ACRYLIC_THIN = 4
};
enum KrGlassMode {
  KR_GLASS_OFF = 0,
  KR_GLASS_PERFORMANCE = 1,
  KR_GLASS_QUALITY = 2
};
enum KrWindowMaterial {
  KR_WINDOW_MATERIAL_SOLID = 0,
  KR_WINDOW_MATERIAL_MICA = 1,
  KR_WINDOW_MATERIAL_MICA_ALT = 2,
  KR_WINDOW_MATERIAL_ACRYLIC = 3
};
/* Persistent values. Never renumber or reuse a value. */
enum KrBrowserIcon {
  KR_BROWSER_ICON_DEFAULT = 0,
  KR_BROWSER_ICON_CLASSIC_BLUE = 1,
  KR_BROWSER_ICON_BLACK_GOLD = 2,
  KR_BROWSER_ICON_IRIDESCENT_PEARL = 3,
  KR_BROWSER_ICON_NEON_PURPLE = 4,
  KR_BROWSER_ICON_EMERALD_TEAL = 5,
  KR_BROWSER_ICON_RUBY_RED = 6,
  KR_BROWSER_ICON_SUNSET_ORANGE = 7,
  KR_BROWSER_ICON_ROSE_PINK = 8,
  KR_BROWSER_ICON_ICY_CHROME = 9,
  KR_BROWSER_ICON_COSMIC_GALAXY = 10
};
enum KrAppearanceFlags {
  KR_APPEARANCE_HIDE_HOVER_IMAGES = 1u << 0,
  KR_APPEARANCE_HIDE_HOVER_MEMORY = 1u << 1,
  /* Zero preserves the existing always-floating address editor. */
  KR_APPEARANCE_ATTACHED_SEARCH_BAR = 1u << 2,
  KR_APPEARANCE_SEARCH_BAR_FLOATING_ON_TYPE = 1u << 3,
  KR_APPEARANCE_SEARCH_BAR_MENU_BACKDROP = 1u << 4,
  /* New tab buttons open a New Tab Page; zero opens the search bar. */
  KR_APPEARANCE_NEW_TAB_PAGE = 1u << 5,
  KR_APPEARANCE_SWITCHER_AWAKE_ONLY = 1u << 6,
  KR_APPEARANCE_FULL_COLOR_SLEEPING_TABS = 1u << 7,
  KR_APPEARANCE_HIDE_SHADOWS = 1u << 8,
  KR_APPEARANCE_NEW_TAB_AGENT_CHAT = 1u << 9,
  /* Set by the host while AI is enabled. */
  KR_APPEARANCE_AGENT_CHAT_AVAILABLE = 1u << 10,
  KR_APPEARANCE_HIDE_ADDRESS_GLOW = 1u << 11,
  /* Set by the host when this installation supports custom app icons. */
  KR_APPEARANCE_BROWSER_ICON_AVAILABLE = 1u << 12,
  /* Render shortcut labels as symbols; zero uses Windows text. */
  KR_APPEARANCE_SHORTCUT_SYMBOLS = 1u << 13,
  /* Bits 14 to 18 are choices of the interface that the host only keeps. */
  /* A New Tab Page is the browser's standard one; zero shows Krypton's own. */
  KR_APPEARANCE_STANDARD_NEW_TAB_PAGE = 1u << 19
};
/* Chrome icon set. Records without icon_pack mean FLUENT. */
enum KrIconPack {
  KR_ICON_PACK_FLUENT = 0, /* Fluent System Icons */
  KR_ICON_PACK_LUCIDE = 1,
  KR_ICON_PACK_PHOSPHOR = 2,
  KR_ICON_PACK_TABLER = 3,
  KR_ICON_PACK_RADIX = 4
};

enum KrCornerStyle {
  KR_CORNER_STYLE_ROUNDED = 0,
  KR_CORNER_STYLE_SQUARE = 1,
  KR_CORNER_STYLE_SUBTLE = 2,
  KR_CORNER_STYLE_ROUND = 3
};

enum KrRowHeight {
  KR_ROW_HEIGHT_REGULAR = 0,
  KR_ROW_HEIGHT_COMPACT = 1,
  KR_ROW_HEIGHT_SPACIOUS = 2
};

enum KrReduceMotion {
  KR_REDUCE_MOTION_SYSTEM = 0,
  KR_REDUCE_MOTION_ALWAYS = 1,
  KR_REDUCE_MOTION_NEVER = 2
};

enum KrAnimationSpeed {
  KR_ANIMATION_SPEED_STANDARD = 0,
  KR_ANIMATION_SPEED_SLOW = 1,
  KR_ANIMATION_SPEED_QUICK = 2
};

typedef struct KrAppearancePrefs {
  size_t struct_size;
  uint32_t color_scheme;  /* KrColorScheme */
  uint32_t menu_material; /* KrMenuMaterial */
  uint32_t flags;         /* KrAppearanceFlags */
  /* Starts after the legacy record's tail padding (24 bytes on x64). */
  uint64_t icon_pack;             /* KrIconPack; optional tail */
  uint64_t glass_mode;            /* KrGlassMode; optional; absent means Off. */
  uint32_t window_material;       /* KrWindowMaterial; absent means Solid. */
  uint32_t browser_icon_reserved; /* Legacy x64 tail padding; ignored. */
  uint32_t browser_icon;          /* KrBrowserIcon; absent means Default. */
  KrStr interface_font; /* Optional UTF-8 family name; empty means Default. */
  /* Optional tail. Read each field with KR_HAS_FIELD. Absence means zero. */
  uint32_t corner_style;        /* KrCornerStyle; zero keeps default radii. */
  uint32_t row_height;           /* KrRowHeight; zero keeps regular rows. */
  uint32_t reduce_motion;        /* KrReduceMotion; zero follows the system. */
  uint32_t animation_speed;      /* KrAnimationSpeed; zero is standard. */
  uint32_t interface_font_size;  /* 11-20 DIPs; zero keeps default sizing. */
  uint32_t chrome_opacity;       /* 30-100%; zero keeps material tint. */
} KrAppearancePrefs;

/* Which look the interface has. Persistent values. Never renumber or reuse a
 * value. */
enum KrInterfaceLook {
  KR_LOOK_SYSTEM = 0, /* the look of the system the browser runs on */
  KR_LOOK_WINDOWS = 1,
  KR_LOOK_MACOS = 2,
  KR_LOOK_GNOME = 3,
  KR_LOOK_PLASMA = 4,
  KR_LOOK_CUSTOM = 5 /* the theme selected in KrInterfaceTheme.themes */
};
/* The largest KrInterfaceTheme.themes, in bytes. */
#define KR_INTERFACE_THEMES_MAX_BYTES 262144u
typedef struct KrInterfaceTheme {
  size_t struct_size;
  /* KrInterfaceLook. The host stores any value up to INT32_MAX, so a newer
   * module can add looks. A module reads an unknown value as SYSTEM. */
  uint32_t look;
  uint32_t reserved; /* zero */
  /* The themes the user made and which one is selected: a UTF-8 document that
   * only the module writes and reads. The host stores it unchanged. */
  KrStr themes;
} KrInterfaceTheme;

enum KrGradientKind {
  KR_GRADIENT_LINEAR = 0,
  KR_GRADIENT_RADIAL = 1,
  KR_GRADIENT_DIAGONAL = 2 /* client top-left to bottom-right */
};
typedef struct KrGradientLayer {
  size_t struct_size;
  uint32_t kind;
  KrColor color;
  float angle;    /* degrees, clockwise from up */
  float center_x; /* radial center: client width fraction; y is zero */
  float start;    /* normalized opaque stop */
  float end;      /* normalized transparent stop */
} KrGradientLayer;
/* Layers compose in array order with source-over, in full client coordinates.
 * Linear endpoints use the line through the client center at angle, extended
 * by half the projection of the client rectangle along that line. Radial
 * radius reaches the farther bottom corner. Grain tiles in DIPs, source-over
 * after the layers, multiplied by texture. Do not retain grain.pixels. */
typedef struct KrWindowBackdrop {
  size_t struct_size;
  KrColor base;
  size_t layer_count;
  const KrGradientLayer* layers;
  size_t layer_size;
  float texture;
  KrImage grain; /* premultiplied BGRA; id zero; empty when texture is zero */
  /* Appended. Outline of the focused page in a split, resolved from the
   * workspace theme; transparent draws none. */
  KrColor pane_outline;
  /* Appended theme-resolved Glance controls and shadow ARGB colors. */
  KrColor glance_button;
  KrColor glance_button_hover;
  KrColor glance_button_icon;
  KrColor glance_shadow;
  KrColor glance_button_shadow;
  /* Appended KrWindowBackdropFlags. TRANSPARENT: paint no chrome backdrop
   * (base, layers and grain are fallbacks only); keep the frame unpainted
   * over the platform's system backdrop (Windows: DWM acrylic) and keep
   * the page opaque. Absent means zero. */
  uint32_t flags;
  uint32_t
      reserved_window_material; /* zero; preserves the legacy tail padding */
  KrColor
      window_material_tint; /* optional straight ARGB; zero means untinted */
  uint32_t reserved_window_corner; /* zero; preserves the legacy tail padding */
  /* Appended. Radius in DIPs of the window's own corners, for a host that
   * draws the window's frame itself. The module rounds its surfaces in those
   * corners alike. Both leave them square while KrWindowState says MAXIMIZED,
   * FULLSCREEN, TAB_FULLSCREEN or TILED. Zero or absent means square. */
  float window_corner_radius;
} KrWindowBackdrop;
enum KrWindowBackdropFlags {
  KR_WINDOW_BACKDROP_TRANSPARENT = 1u << 0,
  /* Apply the selected native frame material and its uniform tint. */
  KR_WINDOW_BACKDROP_NATIVE_MATERIAL = 1u << 1
};

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* KRYPTON_UI_ABI_THEME_H_ */
