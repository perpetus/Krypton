/* Krypton's sync module. It keeps the browser's settings, Spaces and Essentials
 * in step with the user's other devices, through a folder that the user picks.
 * What it writes there is encrypted.
 *
 * Rules for the browser:
 * - Load the module once and never unload it.
 * - Call a session from one thread at a time. Every call may take as long as the
 *   folder does, so never call it from the UI thread.
 * - The module calls KsHost only while the browser is inside one of its
 *   functions, on the same thread. A callback must not call the module.
 * - All pointers are borrowed for the length of a call, in both directions.
 * - Text is UTF-8. A KsBytes with size 0 may have no data.
 */
#ifndef KRYPTON_SYNC_H_
#define KRYPTON_SYNC_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Goes up when something below changes its meaning or layout. */
#define KRYPTON_SYNC_VERSION 1u

typedef struct KsBytes {
  const uint8_t* data;
  size_t size;
} KsBytes;

enum KsKind { KS_SETTINGS = 0, KS_SPACES = 1, KS_ESSENTIALS = 2 };

/* The meaning of each number and value is defined in
 * spec/catalogs/browser-data.md. */
typedef struct KsField {
  uint32_t number;
  KsBytes value;
} KsField;

typedef struct KsItem {
  uint64_t id; /* the browser's own number for it */
  const KsField* fields;
  size_t field_count;
} KsItem;

typedef struct KsList {
  uint32_t kind; /* KsKind */
  /* Higher than every number that the browser has used so far. */
  uint64_t next_id;
  const KsItem* items; /* in the order that the user sees */
  size_t item_count;
} KsList;

/* What the browser has at one moment. */
typedef struct KsBrowser {
  /* Goes up with every change, in the same write as the change. */
  uint64_t revision;
  /* The number of the last KsApply that the browser took over, written together
   * with it. */
  uint64_t applied;
  /* The kinds that the user wants to sync. */
  const KsList* lists;
  size_t list_count;
} KsBrowser;

/* What the browser should have from now on. A list replaces the one that the
 * browser has. New items come with the numbers they should get. All of it
 * counts, or nothing. */
typedef struct KsApply {
  uint64_t number;
  uint64_t expects;  /* the browser's revision now, otherwise it is outdated */
  uint64_t revision; /* the browser's revision afterwards */
  const KsList* lists;
  size_t list_count;
} KsApply;

typedef struct KsRecord {
  KsBytes key;
  KsBytes value;
  /* Holds this device's private keys. The browser encrypts it with the system's
   * key store before it writes it anywhere. */
  bool is_secret;
} KsRecord;

enum KsPhase {
  KS_SETTING_UP = 0, /* it hasn't worked once yet */
  KS_ON = 1,
  KS_STOPPED = 2 /* this device can't go on. Sync has to be set up again */
};

enum KsProblem {
  KS_NO_PROBLEM = 0,
  KS_FOLDER_MISSING = 1,
  KS_FOLDER_DENIED = 2, /* no permission, or the drive is full */
  KS_KEY_MISTYPED = 3,
  KS_KEY_WRONG = 4, /* a key of other data, or one that was replaced */
  KS_REMOVED = 5,   /* another device removed this one */
  KS_DAMAGED = 6,
  KS_TOO_NEW = 7, /* written by a newer Krypton */
  KS_FAILED = 8,
  KS_FILES_MISSING = 9 /* some files haven't arrived in the folder yet */
};

typedef struct KsDevice {
  KsBytes id;
  KsBytes name; /* empty if it never said its name */
  bool is_me;
} KsDevice;

typedef struct KsReport {
  uint32_t phase;   /* KsPhase */
  uint32_t problem; /* KsProblem */
  KsBytes code;     /* for the log. It says nothing about the user's data */
  /* All that the folder holds and all that the user changed is synced. */
  bool is_current;
  /* Nobody can have saved the only recovery key. */
  bool needs_key;
  /* The new recovery key, until key_is_saved. Never write it anywhere. */
  KsBytes recovery_key;
  const KsDevice* devices; /* this device first */
  size_t device_count;
} KsReport;

typedef struct KsHost {
  void* context;
  /* Writes all puts and deletes in one transaction, and returns whether that is
   * durable now. After false, the session does nothing more. */
  bool (*save)(void* context,
               const KsRecord* puts,
               size_t put_count,
               const KsBytes* deletes,
               size_t delete_count);
  /* The browser answers later with `applied`. */
  void (*apply)(void* context, const KsApply* apply);
  void (*report)(void* context, const KsReport* report);
  /* Whether the browser is closing. The session then stops as soon as it can
   * and goes on after the next start. */
  bool (*should_stop)(void* context);
} KsHost;

typedef struct KsSetup {
  KsBytes folder; /* the path that `look` gave */
  KsBytes device_name;
  KsBytes system; /* windows, macos or linux */
  KsBrowser browser;
} KsSetup;

typedef struct KsFailure {
  uint32_t problem; /* KsProblem */
  KsBytes code;     /* stays valid */
} KsFailure;

typedef struct KsSession KsSession;

/* The functions that return a session return NULL if that fails, and say why in
 * `failure`. The functions that take one return false if the module itself is
 * broken. The session is then of no use and has to be closed. */
typedef struct KsApi {
  size_t size;
  uint32_t version;

  /* Finds the data in a folder that the user picked, or where it would go.
   * Writes nothing. Returns false if the folder can't be read. */
  bool (*look)(KsBytes folder,
               void* context,
               void (*found)(void* context, KsBytes path, bool has_data));

  /* Starts new data in the folder. */
  KsSession* (*create)(const KsHost* host,
                       const KsSetup* setup,
                       KsFailure* failure);
  /* Joins the data in the folder. */
  KsSession* (*join)(const KsHost* host,
                     const KsSetup* setup,
                     KsBytes recovery_key,
                     KsFailure* failure);
  /* Goes on with all the records that were saved. */
  KsSession* (*open)(const KsHost* host,
                     const KsSetup* setup,
                     const KsRecord* records,
                     size_t record_count,
                     KsFailure* failure);
  void (*close)(KsSession* session);

  /* Reads what the others wrote and sends what is waiting. */
  bool (*run)(KsSession* session);
  /* The user changed something, or wants to sync other kinds. */
  bool (*update)(KsSession* session, const KsBrowser* browser);
  /* Answers KsHost.apply with what the browser has now, or with NULL if it had
   * another revision than expected. */
  bool (*applied)(KsSession* session, uint64_t number, const KsBrowser* browser);
  /* Makes a new recovery key. The old one works until the new one is saved. */
  bool (*new_recovery_key)(KsSession* session);
  bool (*key_is_saved)(KsSession* session);
  /* Locks another device out of everything that is written from now on. */
  bool (*remove_device)(KsSession* session, KsBytes id);
} KsApi;

/* NULL if the module doesn't have this version. */
const KsApi* krypton_sync_get_api(uint32_t version);
typedef const KsApi* (*KsGetApi)(uint32_t version);

#ifdef __cplusplus
}
#endif

#endif /* KRYPTON_SYNC_H_ */
