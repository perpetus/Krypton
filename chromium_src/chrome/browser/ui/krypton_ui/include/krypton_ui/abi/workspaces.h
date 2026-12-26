#ifndef KRYPTON_UI_ABI_WORKSPACES_H_
#define KRYPTON_UI_ABI_WORKSPACES_H_

#include "krypton_ui/abi/core/types.h"

#ifdef __cplusplus
extern "C" {
#endif

enum KrLiveFolderKind {
  KR_LIVE_FOLDER_NONE,
  KR_LIVE_FOLDER_RSS,
  KR_LIVE_FOLDER_GITHUB_PULLS,
  KR_LIVE_FOLDER_GITHUB_ISSUES
};

/* Persistent workspace folders. Parent zero denotes a root. Order is among
 * siblings; folders are published parent-first and updated incrementally. */
typedef struct KrFolder {
  size_t struct_size;
  KrFolderId id;
  KrSpaceId space;
  KrFolderId parent;
  KrStr name;
  KrStr glyph;
  size_t order;
  bool collapsed;
  /* Optional Live Folder configuration, appended for ABI v2 compatibility. */
  uint32_t live_kind;
  KrStr live_source;
  uint32_t live_interval_minutes;
  uint32_t live_max_items;
  KrStr live_status;
} KrFolder;
enum KrFolderCommandKind {
  KR_FOLDER_CREATE,
  KR_FOLDER_RENAME,
  KR_FOLDER_COLLAPSE,
  KR_FOLDER_MOVE,
  KR_FOLDER_MOVE_TAB,
  KR_FOLDER_UNPACK,
  KR_FOLDER_DELETE,
  KR_FOLDER_NEW_TAB,
  KR_FOLDER_SET_LIVE,
  KR_FOLDER_REFRESH_LIVE,
  KR_FOLDER_RESTORE_LIVE_ITEMS
};
typedef struct KrFolderCommand {
  size_t struct_size;
  uint32_t kind;
  KrFolderId folder;
  KrFolderId parent;
  KrTabId tab;
  KrSpaceId space;
  size_t index;
  KrStr name;
  KrStr glyph;
  bool collapsed;
  /* Used by KR_FOLDER_SET_LIVE, where NONE converts to an ordinary folder, and
   * by KR_FOLDER_CREATE, where NONE creates one. A live folder created without
   * a name is named after its source. */
  uint32_t live_kind;
  KrStr live_source;
  uint32_t live_interval_minutes;
  uint32_t live_max_items;
} KrFolderCommand;

/* Every catalog has this Space. It can be moved but not removed. */
enum { KR_DEFAULT_SPACE = 1 };

typedef struct KrSpace {
  size_t struct_size;
  KrSpaceId id;
  KrStr name;
  KrStr glyph;   /* short label or emoji shown in the space switcher */
  KrColor color; /* drives the window gradient while the space is active */
} KrSpace;

/* Profiles a Space may use. Several Spaces may share one profile; cookies,
 * logins and history belong to the profile. Separately sized payload: the
 * KrSpace array layout is unchanged. */
enum {
  KR_PROFILE_CURRENT = 1u << 0 /* the profile that owns this window's Spaces */
};
typedef struct KrProfileChoice {
  size_t struct_size;
  KrProfileId id;
  KrStr name;
  uint32_t flags;
} KrProfileChoice;
typedef enum KrSpaceProfileState {
  KR_SPACE_PROFILE_READY = 0,
  KR_SPACE_PROFILE_MISSING = 1,    /* deleted or unknown; never substituted */
  KR_SPACE_PROFILE_UNAVAILABLE = 2 /* locked, ephemeral or incognito window */
} KrSpaceProfileState;
enum {
  /* Tabs or folders still belong to the Space; its profile cannot change. */
  KR_SPACE_PROFILE_IN_USE = 1u << 0
};
typedef struct KrSpaceProfile {
  size_t struct_size;
  KrSpaceId space;
  KrProfileId profile;
  uint32_t state; /* KrSpaceProfileState */
  uint32_t flags;
} KrSpaceProfile;

enum KrWorkspaceEditKind {
  KR_WORKSPACE_UPSERT = 0, /* space.id == 0 creates; host allocates the id */
  KR_WORKSPACE_REMOVE = 1
};

/* An editor draft. Workspace 0 keeps the most recently used workspace. */
typedef struct KrRoutingRule {
  size_t struct_size;
  uint64_t id, revision;
  KrStr pattern;
  KrSpaceId workspace;
  uint32_t match; /* 0 domain, 1 contains, 2 exact URL, 3 regular expression */
  bool enabled, new_tabs_only;
} KrRoutingRule;

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* KRYPTON_UI_ABI_WORKSPACES_H_ */
