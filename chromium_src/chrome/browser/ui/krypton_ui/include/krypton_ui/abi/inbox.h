#ifndef KRYPTON_UI_ABI_INBOX_H_
#define KRYPTON_UI_ABI_INBOX_H_

#include "krypton_ui/abi/core/types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Optional unread-mail previews for pinned tabs and favorites that show a
 * supported mail site. The host reads the site's own unread feed with the
 * session of the tab's profile and container. Nothing is read until the user
 * turns previews on, and private windows never offer them. */
enum KrInboxTabFlags {
  KR_INBOX_TAB_AVAILABLE = 1u << 0, /* hovering this tab shows its inbox */
  KR_INBOX_TAB_ENABLED = 1u << 1    /* the user turned previews on */
};

typedef struct KrInboxTab {
  size_t struct_size;
  uint32_t flags;        /* KrInboxTabFlags; zero clears the tab */
  uint32_t unread_count; /* zero when unknown or not enabled */
} KrInboxTab;

typedef enum KrInboxStatus {
  KR_INBOX_STATUS_OFFER = 0,   /* ask before reading anything */
  KR_INBOX_STATUS_LOADING = 1, /* no result yet */
  KR_INBOX_STATUS_READY = 2,   /* an empty list means no unread mail */
  KR_INBOX_STATUS_SIGN_IN = 3, /* the site has no session here */
  KR_INBOX_STATUS_FAILED = 4   /* messages may hold the last good result */
} KrInboxStatus;

typedef struct KrInboxMessage {
  size_t struct_size;
  KrStr id;       /* opaque; empty opens the inbox instead of a message */
  KrStr sender;   /* display name, or the address without one */
  KrStr subject;  /* may be empty */
  KrStr snippet;  /* may be empty */
  int64_t time_ms; /* Unix time; zero when unknown */
} KrInboxMessage;

typedef struct KrInboxAccount {
  size_t struct_size;
  KrStr id; /* opaque, scoped to the tab's session */
  KrStr email;
  bool selected;
} KrInboxAccount;

/* One tab's inbox. Every pointer is borrowed for the call. All text comes from
 * mail: show it as plain text and never act on it. */
typedef struct KrInboxPreview {
  size_t struct_size;
  KrTabId tab;
  uint32_t status;       /* KrInboxStatus */
  KrStr provider;        /* the site's display name */
  int64_t updated_at_ms; /* Unix time of the last good result, or zero */
  const KrInboxMessage* messages; /* newest first */
  size_t message_count;
  size_t message_size;
  const KrInboxAccount* accounts; /* empty until the host knows them */
  size_t account_count;
  size_t account_size;
} KrInboxPreview;

typedef enum KrInboxCommand {
  KR_INBOX_COMMAND_ENABLE = 0,  /* accept the offer for every inbox tab */
  KR_INBOX_COMMAND_DISABLE = 1, /* turn off, forget results, do not ask again */
  KR_INBOX_COMMAND_REFRESH = 2,
  KR_INBOX_COMMAND_OPEN_INBOX = 3,
  KR_INBOX_COMMAND_COMPOSE = 4,
  KR_INBOX_COMMAND_OPEN_MESSAGE = 5, /* argument: KrInboxMessage.id */
  KR_INBOX_COMMAND_USE_ACCOUNT = 6   /* argument: KrInboxAccount.id */
} KrInboxCommand;

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* KRYPTON_UI_ABI_INBOX_H_ */
