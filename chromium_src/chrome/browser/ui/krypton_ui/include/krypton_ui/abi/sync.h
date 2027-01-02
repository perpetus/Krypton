#ifndef KRYPTON_UI_ABI_SYNC_H_
#define KRYPTON_UI_ABI_SYNC_H_

#include "krypton_ui/abi/core/types.h"
#include "krypton_ui/abi/sync_account.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Sync through a folder that the user picks, such as one that a cloud drive
 * keeps on all their devices, or over the internet: see sync_account.h.
 * Everything is encrypted on the device. The host syncs and stores; the module
 * shows the state and reports what the user asks for. Off until the user turns
 * it on. */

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
  KR_SYNC_FILES_MISSING = 9, /* some files haven't arrived in the folder yet */
  KR_SYNC_OFFLINE = 10,      /* tried again when the connection is back */
  KR_SYNC_SIGN_IN_FAILED = 11,   /* also when the user stopped it elsewhere */
  KR_SYNC_EMAIL_MISTYPED = 12,   /* not an e-mail address */
  KR_SYNC_EMAIL_EXPIRED = 13,    /* the link is too old, or was used before */
  KR_SYNC_TOO_MANY_TRIES = 14,   /* wait before the next one */
  KR_SYNC_PASSKEY_UNUSABLE = 15, /* there is none, or it can't open data */
  KR_SYNC_NOT_APPROVED = 16      /* the other device said no, or nothing */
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
   * until HIDE_RECOVERY_KEY. Sync words come with one space between two of
   * them. Never log, store or announce it. */
  KrStr recovery_key;
  const KrSyncDevice* devices; /* this device first, then by name */
  size_t device_count;
  size_t device_size; /* stride of devices */
  /* Null when this browser syncs through folders only. */
  const KrSyncAccount* account;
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
  KR_SYNC_OPEN_FOLDER = 11,

  /* Signing in, while sync is off. Each replaces the one before. */
  KR_SYNC_SIGN_IN_PASSKEY = 12,
  KR_SYNC_SIGN_IN_GOOGLE = 13,
  KR_SYNC_SIGN_IN_EMAIL = 14, /* text: the address; again for another link */
  /* Back to KR_SYNC_SIGNED_OUT. Nothing was synced yet. */
  KR_SYNC_CANCEL_SIGN_IN = 15,

  /* Turning sync on over the internet. items: what to sync. Without an account,
   * the sync words are the only way to the data. */
  KR_SYNC_CREATE_ONLINE = 16,
  KR_SYNC_JOIN_WITH_WORDS = 17,   /* text: the sync words */
  KR_SYNC_JOIN_WITH_PASSKEY = 18, /* signed in, the account has data */
  KR_SYNC_ASK_DEVICE = 19,        /* signed in, the account has data */
  /* From DEVICE_ASKED back to SIGNED_IN. */
  KR_SYNC_STOP_ASKING = 20,

  KR_SYNC_ADD_PASSKEY = 21,    /* sync is on: one that opens the data */
  KR_SYNC_APPROVE_DEVICE = 22, /* text: the request's id, and number */
  KR_SYNC_DENY_DEVICE = 23,    /* text: the request's id */
  /* Signed in or on: deletes the account and the data on the server for good.
   * All devices keep what they have. Then sync is off and signed out. */
  KR_SYNC_DELETE_ONLINE = 24
} KrSyncCommand;

typedef struct KrSyncAction {
  size_t struct_size;
  uint32_t command; /* KrSyncCommand */
  uint32_t items;   /* KrSyncItems: CREATE, JOIN and SET_ITEMS */
  KrStr text;       /* see the command; never log it */
  uint32_t number;  /* APPROVE_DEVICE: the one the user picked */
  uint32_t reserved;
} KrSyncAction;

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* KRYPTON_UI_ABI_SYNC_H_ */
