#ifndef KRYPTON_UI_ABI_CONTAINERS_H_
#define KRYPTON_UI_ABI_CONTAINERS_H_

#include "krypton_ui/abi/core/types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Persisted engine icon values. Append new icons, preserving these values. */
enum KrContainerIcon {
  KR_CONTAINER_ICON_PERSONAL = 0,
  KR_CONTAINER_ICON_WORK = 1,
  KR_CONTAINER_ICON_SHOPPING = 2,
  KR_CONTAINER_ICON_SOCIAL = 3,
  KR_CONTAINER_ICON_EVENTS = 4,
  KR_CONTAINER_ICON_BANKING = 5,
  KR_CONTAINER_ICON_STAR = 6,
  KR_CONTAINER_ICON_TRAVEL = 7,
  KR_CONTAINER_ICON_SCHOOL = 8,
  KR_CONTAINER_ICON_PRIVATE = 9,
  KR_CONTAINER_ICON_MESSAGING = 10
};

typedef struct KrContainer {
  size_t struct_size;
  KrStr id;         /* nonempty engine string id, scoped to its profile */
  KrStr name;
  uint32_t icon;    /* KrContainerIcon */
  KrColor color;    /* opaque 0xAARRGGBB */
} KrContainer;

enum KrContainerCatalogFlags {
  KR_CONTAINER_CATALOG_AVAILABLE = 1u << 0
};

/* Editable containers for one profile, in display order. An available
 * catalog may be empty. Unavailable catalogs have no entries. */
typedef struct KrContainerCatalog {
  size_t struct_size;
  KrProfileId profile;
  uint32_t flags; /* KrContainerCatalogFlags */
  const KrContainer* items;
  size_t count;
  size_t item_size;
} KrContainerCatalog;

enum KrContainerEditKind {
  KR_CONTAINER_CREATE = 0,
  KR_CONTAINER_UPDATE = 1,
  KR_CONTAINER_REMOVE = 2,
  KR_CONTAINER_MOVE = 3
};

typedef struct KrContainerEdit {
  size_t struct_size;
  KrProfileId profile;
  uint32_t kind; /* KrContainerEditKind */
  KrStr id;      /* empty for create; otherwise an editable container id */
  KrStr name;    /* create/update */
  uint32_t icon; /* create/update, KrContainerIcon */
  KrColor color; /* create/update, opaque 0xAARRGGBB */
  size_t index;  /* move: zero-based final index in the editable catalog */
} KrContainerEdit;

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* KRYPTON_UI_ABI_CONTAINERS_H_ */
