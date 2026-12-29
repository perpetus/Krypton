#ifndef KRYPTON_UI_ABI_CORE_TYPES_H_
#define KRYPTON_UI_ABI_CORE_TYPES_H_

#include "krypton_ui/abi/core/macros.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---------------------------------------------------------------- basics -- */

typedef uint64_t KrTabId;
typedef uint64_t KrFolderId;
typedef uint64_t KrSpaceId;
/* A persistent browser profile, as identified by the host for this session. */
typedef uint64_t KrProfileId;
typedef uint64_t KrActionId;
typedef uint64_t KrImageId; /* 0 means "no image" */

typedef uint64_t KrDownloadId;
typedef uint64_t KrMediaId;
typedef uint64_t KrLibraryItemId; /* unique across sections */
typedef uint64_t KrTaskId;
typedef uint64_t KrPermissionId;
typedef uint64_t KrPrivacyFeatureId;
typedef uint64_t KrImportSourceId;
typedef uint64_t KrSearchEngineId;
typedef uint64_t KrSplitGroupId;
typedef uint64_t KrAgentProviderId;
typedef uint64_t KrAgentRecordId;
typedef uint64_t KrDialogId; /* never reused within a window */

typedef struct KrStr {
  const char* data;
  size_t size;
} KrStr;

typedef struct KrRect {
  float x;
  float y;
  float width;
  float height;
} KrRect;

/* Packed 0xAARRGGBB. */
typedef uint32_t KrColor;

typedef enum KrResult {
  KR_OK = 0,
  KR_ERR_VERSION = 1,     /* host and module disagree on the ABI */
  KR_ERR_UNSUPPORTED = 2, /* platform or OS can't run this module */
  KR_ERR_INVALID_ARGUMENT = 3,
  KR_ERR_PLATFORM = 4 /* native UI framework failed to start */
} KrResult;

typedef enum KrLogLevel {
  KR_LOG_VERBOSE = 0,
  KR_LOG_INFO = 1,
  KR_LOG_WARNING = 2,
  KR_LOG_ERROR = 3
} KrLogLevel;

/* ------------------------------------------------------------ state in -- */

/* Pixels for favicons and action icons. Sent once per id with put_image and
 * referenced by id afterwards. 32-bit BGRA, premultiplied alpha. */
typedef struct KrImage {
  size_t struct_size;
  KrImageId id;
  int32_t width;
  int32_t height;
  int32_t stride; /* bytes per row */
  const uint8_t* pixels;
} KrImage;

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* KRYPTON_UI_ABI_CORE_TYPES_H_ */
