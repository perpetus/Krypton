#ifndef KRYPTON_UI_ABI_SETTINGS_H_
#define KRYPTON_UI_ABI_SETTINGS_H_

#include "krypton_ui/abi/core/types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Optional host-owned appearance settings. Unknown flag bits are ignored. */
enum KrSettingsSection {
  KR_SETTINGS_GENERAL = 0,
  KR_SETTINGS_APPEARANCE = 1,
  KR_SETTINGS_PRIVACY = 2,
  KR_SETTINGS_SEARCH = 3,
  KR_SETTINGS_DOWNLOADS = 4,
  KR_SETTINGS_LANGUAGES = 5,
  KR_SETTINGS_ACCESSIBILITY = 6,
  KR_SETTINGS_ABOUT = 7,
  KR_SETTINGS_WORKSPACES = 8,
  KR_SETTINGS_CURRENT = 9, /* show_settings only: restore retained section */
  KR_SETTINGS_KEYBOARD_SHORTCUTS = 10,
  KR_SETTINGS_LINKS = 11,
  KR_SETTINGS_BROWSER_ICON = 12,
  KR_SETTINGS_CONTAINERS = 13,
  KR_SETTINGS_SYNC = 14,
  KR_SETTINGS_AI = 15
};

/* Native settings: fixed semantic capabilities, never arbitrary pref names.
 * A snapshot revision must increase. All strings are copied during the call.
 * controls/managed use KrSettingsControl bits; actions use KrSettingsAction
 * bits. Open-browser actions MUST bypass native-settings URL interception. */
enum KrSettingsControl {
  KR_SETTINGS_DEFAULT_BROWSER,
  KR_SETTINGS_STARTUP,
  KR_SETTINGS_PROFILE,
  KR_SETTINGS_DOWNLOAD_LOCATION,
  KR_SETTINGS_ASK_DOWNLOAD,
  KR_SETTINGS_VERSION,
  KR_SETTINGS_SEARCH_ENGINE,
  KR_SETTINGS_RELEASE_NOTES,
  KR_SETTINGS_ARCHIVE_INACTIVE_TABS = 8,
  KR_SETTINGS_INBOX_PREVIEWS = 9,
  KR_SETTINGS_LEGACY_INTERFACE = 10,
  KR_SETTINGS_KRYPTON_SERVICES = 11,
  KR_SETTINGS_BANGS = 12,
  KR_SETTINGS_NEW_TAB_START = 13
};
enum KrBrowserSetting {
  KR_SETTING_STARTUP,
  KR_SETTING_ASK_DOWNLOAD,
  KR_SETTING_RELEASE_NOTES = 2, /* 0 off, 1 on */
  KR_SETTING_ARCHIVE_INACTIVE_TABS = 3,
  KR_SETTING_INBOX_PREVIEWS = 4,  /* 0 off, 1 on */
  KR_SETTING_LEGACY_INTERFACE = 5, /* 0 off, 1 on; applies at the next start */
  KR_SETTING_KRYPTON_SERVICES = 6, /* 0 off, 1 on */
  KR_SETTING_BANGS = 7,            /* 0 off, 1 on */
  KR_SETTING_NEW_TAB_START = 8     /* KrNewTabStart */
};
/* What the search bar of a new tab starts with. */
enum KrNewTabStart {
  KR_NEW_TAB_SEARCH = 0,
  KR_NEW_TAB_CHAT = 1,
  KR_NEW_TAB_LAST_USED = 2
};
enum KrSettingsAction {
  KR_SETTINGS_ACTION_MAKE_DEFAULT,
  KR_SETTINGS_ACTION_CHOOSE_DOWNLOAD_FOLDER,
  KR_SETTINGS_ACTION_MANAGE_STARTUP,
  KR_SETTINGS_ACTION_IMPORT,
  KR_SETTINGS_ACTION_PERFORMANCE,
  KR_SETTINGS_ACTION_SYSTEM,
  KR_SETTINGS_ACTION_RESET,
  KR_SETTINGS_ACTION_MANAGE_PROFILE,
  KR_SETTINGS_ACTION_ADD_PROFILE,
  KR_SETTINGS_ACTION_PROFILE_PICKER,
  KR_SETTINGS_ACTION_FONTS,
  KR_SETTINGS_ACTION_CLEAR_DATA,
  KR_SETTINGS_ACTION_COOKIES,
  KR_SETTINGS_ACTION_SECURITY,
  KR_SETTINGS_ACTION_PRIVACY_SERVICES,
  KR_SETTINGS_ACTION_MANAGE_SEARCH,
  KR_SETTINGS_ACTION_MORE_DOWNLOADS,
  KR_SETTINGS_ACTION_LANGUAGES,
  KR_SETTINGS_ACTION_ACCESSIBILITY,
  KR_SETTINGS_ACTION_ABOUT_BROWSER,
  KR_SETTINGS_ACTION_CREDITS,
  KR_SETTINGS_ACTION_LICENSE,
  KR_SETTINGS_ACTION_BROWSER_SETTINGS,
  KR_SETTINGS_ACTION_LOCAL_MODELS,
  KR_SETTINGS_ACTION_RESTART /* offered only while a change needs a restart */
};
typedef struct KrSettingsSnapshot {
  uint32_t struct_size;
  uint64_t revision, controls, managed, actions;
  uint32_t startup; /* 0 new tab, 1 continue session, 2 specific pages */
  bool ask_download_location;
  KrStr profile_name, download_location, product, version, build;
  /* Optional About details, read after KR_HAS_FIELD. version stays Krypton's
   * release version. */
  KrStr base_product, base_version;     /* upstream display name and version */
  KrStr engine_product, engine_version; /* display name and version */
  KrStr platform;                       /* OS and architecture display text */
  /* Optional. Whether Krypton opens its release notes once after an update. */
  bool show_release_notes;
  /* 0 Never, 1 after 12 hours, 2 after 24 hours, 3 after 7 days, 4 after 30 days. */
  uint32_t archive_inactive_tabs;
  /* Optional. False until the user turns inbox previews on. */
  bool inbox_previews;
  /* Optional. Whether the next start loads the legacy interface module. The
   * host offers KR_SETTINGS_ACTION_RESTART while another one is running. */
  bool legacy_interface;
  /* Optional, valid with their bits in controls. Krypton services off turns
   * bangs and sync off too, and keeps what the user chose for them. */
  bool krypton_services;
  bool bangs; /* the user's choice, also while the services are off */
  /* Optional, valid with its bit in controls, which is set while the
   * assistant is on. */
  uint32_t new_tab_start; /* KrNewTabStart */
} KrSettingsSnapshot;
typedef struct KrSettingsEdit {
  uint32_t struct_size;
  uint64_t request_id;
  uint32_t setting, value;
} KrSettingsEdit;
typedef struct KrSettingsOperationResult {
  uint32_t struct_size;
  uint64_t request_id;
  KrResult result;
} KrSettingsOperationResult;

/* Catalog ids are stable within each kind for the life of the host. */
enum KrLocalModelKind { KR_LOCAL_MODEL_TRANSLATION, KR_LOCAL_MODEL_VOICE };
enum KrLocalModelCommand {
  KR_LOCAL_MODEL_DOWNLOAD,
  KR_LOCAL_MODEL_REMOVE,
  KR_LOCAL_MODEL_SELECT
};
enum KrLocalModelFlags {
  KR_LOCAL_MODEL_INSTALLED = 1u << 0,
  KR_LOCAL_MODEL_ACTIVE = 1u << 1,
  KR_LOCAL_MODEL_CAN_DOWNLOAD = 1u << 2,
  KR_LOCAL_MODEL_CAN_REMOVE = 1u << 3,
  KR_LOCAL_MODEL_CAN_SELECT = 1u << 4,
  KR_LOCAL_MODEL_SHOW_FIRST_USE = 1u << 5,
  /* The host's detected default for this kind, such as the voice pack for the
     system language. A picker preselects it when nothing is active/chosen. */
  KR_LOCAL_MODEL_SUGGESTED = 1u << 6
};
typedef struct KrLocalModel {
  uint32_t id, kind, flags;
  int32_t progress; /* -1 when no download is running */
  uint64_t download_bytes;
  KrStr name, error;
} KrLocalModel;
typedef struct KrLocalModelsSnapshot {
  size_t struct_size;
  const KrLocalModel* rows;
  size_t count, row_size;
  bool checking;
} KrLocalModelsSnapshot;
enum KrVoiceModelSize {
  KR_VOICE_MODEL_TINY = 1,
  KR_VOICE_MODEL_SMALL = 2,
  KR_VOICE_MODEL_MEDIUM = 3
};
typedef struct KrLocalModelWithVoiceVariant {
  KrLocalModel model;
  /* The language of either kind of pack. Only voice rows have a family. */
  KrStr language_tag, language_name, model_family;
  uint32_t voice_size; /* KrVoiceModelSize for voice rows, zero otherwise. */
} KrLocalModelWithVoiceVariant;
typedef struct KrLocalModelsSnapshotV2 {
  size_t struct_size;
  const KrLocalModelWithVoiceVariant* rows;
  size_t count, row_size;
  bool checking;
} KrLocalModelsSnapshotV2;

enum KrShortcutModifiers {
  KR_SHORTCUT_CTRL = 1u << 0,
  KR_SHORTCUT_ALT = 1u << 1,
  KR_SHORTCUT_SHIFT = 1u << 2,
  KR_SHORTCUT_META = 1u << 3
};

typedef struct KrShortcutChord {
  uint32_t key;       /* Windows virtual-key code */
  uint32_t modifiers; /* KrShortcutModifiers */
} KrShortcutChord;

typedef struct KrShortcutCommand {
  size_t struct_size;
  uint32_t id; /* Stable, nonzero for the same command across snapshots. */
  KrStr group; /* Localized. Order groups and commands in display order. */
  KrStr label; /* Localized. */
  /* Human-readable bindings in the same format as menu accelerators.
   * Empty current_binding means unassigned. */
  const KrStr* default_bindings;
  size_t default_binding_count;
  KrStr current_binding;
} KrShortcutCommand;

typedef enum KrShortcutEditStatus {
  KR_SHORTCUT_EDIT_OK = 0,
  KR_SHORTCUT_EDIT_CONFLICT = 1,
  KR_SHORTCUT_EDIT_REJECTED = 2
} KrShortcutEditStatus;

typedef struct KrShortcutEditResult {
  uint32_t status;         /* KrShortcutEditStatus */
  uint32_t conflicting_id; /* Display name comes from the snapshot. */
} KrShortcutEditResult;

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* KRYPTON_UI_ABI_SETTINGS_H_ */
