#ifndef KRYPTON_UI_ABI_BROWSER_TOOLS_H_
#define KRYPTON_UI_ABI_BROWSER_TOOLS_H_

#include "krypton_ui/abi/core/types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Host side. Filled by the host, read by the module. */
typedef enum KrTaskCategory {
  KR_TASK_TAB = 0,
  KR_TASK_EXTENSION = 1,
  KR_TASK_BROWSER = 2
} KrTaskCategory;
typedef struct KrBrowserTask {
  size_t struct_size;
  KrTaskId id;
  uint32_t process_id;
  uint32_t category;
  KrStr title;
  KrStr profile;
  KrImageId icon;
  uint64_t memory_bytes;
  uint64_t network_bytes_per_second;
  double cpu_percent; /* -1: unavailable; may exceed 100 on multiple cores */
  bool can_end;
} KrBrowserTask;
typedef enum KrPermissionKind {
  KR_PERMISSION_OTHER = 0,
  KR_PERMISSION_LOCATION = 1,
  KR_PERMISSION_CAMERA = 2,
  KR_PERMISSION_MICROPHONE = 3,
  KR_PERMISSION_NOTIFICATIONS = 4,
  KR_PERMISSION_CLIPBOARD = 5,
  KR_PERMISSION_POPUPS = 6,
  KR_PERMISSION_SOUND = 7,
  KR_PERMISSION_AUTOMATIC_DOWNLOADS = 8,
  KR_PERMISSION_USB = 9,
  KR_PERMISSION_BLUETOOTH = 10,
  KR_PERMISSION_SERIAL = 11
} KrPermissionKind;
typedef enum KrPermissionSetting {
  KR_PERMISSION_DEFAULT = 0,
  KR_PERMISSION_ALLOW = 1,
  KR_PERMISSION_BLOCK = 2,
  KR_PERMISSION_ASK = 3,
  KR_PERMISSION_SESSION = 4
} KrPermissionSetting;
typedef enum KrPermissionDecision {
  KR_PERMISSION_ALLOW_ONCE = 0,
  KR_PERMISSION_ALLOW_ALWAYS = 1,
  KR_PERMISSION_DENY = 2,
  KR_PERMISSION_DISMISS = 3
} KrPermissionDecision;
typedef struct KrSitePermission {
  size_t struct_size;
  KrPermissionId id;
  KrStr origin; /* canonical security origin supplied by the browser */
  KrStr label;
  KrStr description;
  uint32_t kind;
  uint32_t setting;
  uint32_t allowed_settings; /* bit (1 << KrPermissionSetting) */
  bool managed;
} KrSitePermission;
typedef struct KrPermissionRequest {
  size_t struct_size;
  uint32_t kind;
  KrStr label;
} KrPermissionRequest;
typedef struct KrPermissionPrompt {
  size_t struct_size;
  uint64_t request_id;
  KrStr origin;
  KrStr embedding_origin;
  KrStr message;
  const KrPermissionRequest* requests;
  size_t request_count;
  size_t request_size;
  KrRect anchor; /* client DIPs; use a published security/address anchor */
  bool allow_once;
  bool allow_always;
} KrPermissionPrompt;

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* KRYPTON_UI_ABI_BROWSER_TOOLS_H_ */
