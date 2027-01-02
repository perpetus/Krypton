#ifndef KRYPTON_UI_ABI_SYNC_ACCOUNT_H_
#define KRYPTON_UI_ABI_SYNC_ACCOUNT_H_

#include "krypton_ui/abi/core/types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Sync over the internet instead of through a folder. The data is encrypted on
 * the device in both cases. An account only says who the user is: Google or an
 * e-mail address can't open the data. That takes the sync words, a passkey or
 * another device's approval. */

enum KrSyncMethods {
  KR_SYNC_WITH_PASSKEY = 1u << 0,
  KR_SYNC_WITH_GOOGLE = 1u << 1,
  KR_SYNC_WITH_EMAIL = 1u << 2,
  /* No account. The sync words name the data and open it. */
  KR_SYNC_WITH_WORDS = 1u << 3
};

typedef enum KrSyncSignIn {
  KR_SYNC_SIGNED_OUT = 0,
  KR_SYNC_PASSKEY_OPEN = 1, /* the system asks for the passkey */
  KR_SYNC_GOOGLE_OPEN = 2,  /* the user signs in in a tab */
  KR_SYNC_EMAIL_SENT = 3,   /* waits for the link that went to name */
  KR_SYNC_SIGNED_IN = 4,
  KR_SYNC_DEVICE_ASKED = 5 /* signed in; another device has to approve */
} KrSyncSignIn;

enum KrSyncAccountFlags {
  /* The account has synced data: offer ways to open it, not CREATE. */
  KR_SYNC_ACCOUNT_HAS_DATA = 1u << 0,
  /* One of the account's passkeys can open the data. */
  KR_SYNC_ACCOUNT_HAS_PASSKEY = 1u << 1,
  /* Another device is there to approve this one. */
  KR_SYNC_ACCOUNT_HAS_DEVICES = 1u << 2
};

/* Another device that waits for approval on this one. */
typedef struct KrSyncRequest {
  size_t struct_size;
  KrStr id; /* opaque; names the request in APPROVE and DENY */
  KrStr device;
  /* Three numbers of up to three digits, of which the other device shows one.
   * The host knows which. Picking another one counts as DENY. */
  uint32_t numbers[3];
  uint32_t reserved;
} KrSyncRequest;

typedef struct KrSyncAccount {
  size_t struct_size;
  uint32_t methods; /* KrSyncMethods that work here, in every state */
  uint32_t method;  /* the KrSyncMethods bit in use; 0 for none */
  uint32_t sign_in; /* KrSyncSignIn */
  uint32_t flags;   /* KrSyncAccountFlags */
  uint32_t number;  /* DEVICE_ASKED: what this device shows; below 1000 */
  uint32_t reserved;
  KrStr name; /* address or name of the account, for display; may be empty */
  const KrSyncRequest* request; /* may be null */
} KrSyncAccount;

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* KRYPTON_UI_ABI_SYNC_ACCOUNT_H_ */
