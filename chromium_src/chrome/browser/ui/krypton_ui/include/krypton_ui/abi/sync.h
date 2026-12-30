#ifndef KRYPTON_UI_ABI_SYNC_H_
#define KRYPTON_UI_ABI_SYNC_H_

#include "krypton_ui/abi/core/types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Sync through a folder that the user picks, such as one that a cloud drive
 * keeps on all their devices. Everything in it is encrypted on the device. The
 * host syncs and stores; the module shows the state and reports what the user
 * asks for. Off until the user turns it on. */

typedef enum KrSyncStatus {
  KR_SYNC_OFF = 0,
  KR_SYNC_SETTING_UP = 1, /* creating or joining, until it works or fails */
  KR_SYNC_ON = 2,
  KR_SYNC_STOPPED = 3 /* set up, but needs the user: see problem */
} KrSyncStatus;

enum KrSyncFlags {
  /* This profile can sync. Otherwise the module offers no way to turn it on. */
  KR_SYNC_AVAILABLE = 1u << 0,
  /* Krypton services are off. The setup is kept, and nothing runs. */
  KR_SYNC_SERVICES_OFF = 1u << 1,
  KR_SYNC_BUSY = 1u << 2,
  /* The chosen folder already holds synced data: offer JOIN, not CREATE. */
  KR_SYNC_FOLDER_HAS_DATA = 1u << 3,
  /* Nobody has saved a recovery key: offer to make one. */
  KR_SYNC_NO_RECOVERY_KEY = 1u << 4
};

typedef enum KrSyncProblem {
  KR_SYNC_NO_PROBLEM = 0,
  KR_SYNC_FOLDER_MISSING = 1, /* tried again when it comes back */
  KR_SYNC_FOLDER_DENIED = 2,  /* no permission, or the drive is full */
  KR_SYNC_KEY_MISTYPED = 3,   /* not a recovery key: a typing mistake */
  KR_SYNC_KEY_WRONG = 4,      /* a key of other data, or a replaced one */
  KR_SYNC_REMOVED = 5,        /* another device removed this one */
  KR_SYNC_DAMAGED = 6,        /* the data in the folder can't be trusted */
  KR_SYNC_TOO_NEW = 7,        /* written by a newer version of Krypton */
  KR_SYNC_FAILED = 8,
  KR_SYNC_FILES_MISSING = 9 /* some files haven't arrived in the folder yet */
} KrSyncProblem;

enum KrSyncItems {
  KR_SYNC_SETTINGS = 1u << 0,
  KR_SYNC_SPACES = 1u << 1,
  KR_SYNC_ESSENTIALS = 1u << 2
};

enum KrSyncDeviceFlags { KR_SYNC_THIS_DEVICE = 1u << 0 };

typedef struct KrSyncDevice {
  size_t struct_size;
  KrStr id; /* opaque; names the device in KR_SYNC_REMOVE_DEVICE */
  KrStr name;
  uint32_t flags; /* KrSyncDeviceFlags */
  uint32_t reserved;
} KrSyncDevice;

/* All strings and rows are borrowed for the call. */
typedef struct KrSyncState {
  size_t struct_size;
  uint32_t status;      /* KrSyncStatus */
  uint32_t flags;       /* KrSyncFlags */
  uint32_t problem;     /* KrSyncProblem */
  uint32_t items;       /* KrSyncItems that sync, or will once it is on */
  KrStr folder;         /* the chosen folder, for display; empty before that */
  int64_t synced_at_ms; /* Unix time of the last complete sync; 0 for none */
  /* Only while the user has to save it: after CREATE and NEW_RECOVERY_KEY,
   * until HIDE_RECOVERY_KEY. Never log, store or announce it. */
  KrStr recovery_key;
  const KrSyncDevice* devices; /* this device first, then by name */
  size_t device_count;
  size_t device_size; /* stride of devices */
} KrSyncState;

typedef enum KrSyncCommand {
  KR_SYNC_CHOOSE_FOLDER = 0, /* the host shows the system's folder picker */
  KR_SYNC_CREATE = 1,        /* items: what to sync */
  KR_SYNC_JOIN = 2,          /* items, and text: the recovery key */
  KR_SYNC_NOW = 3,
  /* This device stops syncing. Its data and the folder stay as they are. */
  KR_SYNC_TURN_OFF = 4,
  KR_SYNC_SET_ITEMS = 5,
  KR_SYNC_REMOVE_DEVICE = 6, /* text: the device's id */
  /* The old key works until HIDE_RECOVERY_KEY says that the new one is saved.
   */
  KR_SYNC_NEW_RECOVERY_KEY = 7,
  KR_SYNC_COPY_RECOVERY_KEY = 8,  /* kept out of the clipboard history */
  KR_SYNC_SAVE_RECOVERY_KEY = 9,  /* the host asks where to save the file */
  KR_SYNC_HIDE_RECOVERY_KEY = 10, /* the user has saved it */
  KR_SYNC_OPEN_FOLDER = 11
} KrSyncCommand;

typedef struct KrSyncAction {
  size_t struct_size;
  uint32_t command; /* KrSyncCommand */
  uint32_t items;   /* KrSyncItems: CREATE, JOIN and SET_ITEMS */
  KrStr text;       /* JOIN and REMOVE_DEVICE; never log it */
} KrSyncAction;

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* KRYPTON_UI_ABI_SYNC_H_ */
