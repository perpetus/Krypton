#ifndef KRYPTON_UI_ABI_AGENT_PROGRAMS_H_
#define KRYPTON_UI_ABI_AGENT_PROGRAMS_H_

#include "krypton_ui/abi/core/types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The user's own agent programs. One can take a chat's task over, in its own
 * window and with its normal rights on this computer, and drive the browser
 * from there. It starts only after START, which needs a click on the card. */
enum KrAgentProgramFlags {
  /* Krypton's tools are in the program's own settings. */
  KR_AGENT_PROGRAM_HAS_TOOLS = 1u << 0,
  /* ADD_TOOLS can put them there. */
  KR_AGENT_PROGRAM_TAKES_TOOLS = 1u << 1,
  /* It connects without a question, with `access`. */
  KR_AGENT_PROGRAM_ALLOWED = 1u << 2,
  KR_AGENT_PROGRAM_CHANGING = 1u << 3, /* ADD_TOOLS or REMOVE_TOOLS runs */
  KR_AGENT_PROGRAM_CHANGE_FAILED = 1u << 4
};
typedef struct KrAgentProgram {
  size_t struct_size;
  KrAgentRecordId id;
  KrStr name;
  KrStr icon; /* a mark as in KrAgentProvider; empty for none */
  KrStr path; /* what the browser starts, in full */
  /* Appended. Only in set_agent_programs. */
  uint32_t flags;  /* KrAgentProgramFlags */
  uint32_t access; /* KrAgentProgramAccess, while ALLOWED */
  KrStr signer;    /* who signed it; empty for nobody */
} KrAgentProgram;

enum KrAgentHandOverFlags {
  /* The browser offers it by itself, and `reason` says why. */
  KR_AGENT_HAND_OVER_SUGGESTED = 1u << 0,
  KR_AGENT_HAND_OVER_STARTING = 1u << 1,
  KR_AGENT_HAND_OVER_FAILED = 1u << 2 /* the program didn't start */
};
/* The card in the shown chat. */
typedef struct KrAgentHandOver {
  size_t struct_size;
  KrAgentRecordId id;
  uint32_t flags; /* KrAgentHandOverFlags */
  uint32_t reserved;
  KrAgentRecordId program; /* the one to select first */
  KrStr reason;
  KrStr task;   /* what the program gets, word for word; the user can edit it */
  KrStr folder; /* where it works, in full */
  /* Elements are program_size bytes apart. None means that no such program is
   * installed. */
  const KrAgentProgram* programs;
  size_t program_count;
  size_t program_size;
} KrAgentHandOver;

typedef enum KrAgentProgramAccess {
  KR_AGENT_PROGRAM_READS = 0, /* the tabs of the chat */
  /* Controls the browser by itself, and asks before it sends, buys, deletes,
   * uploads or signs in. */
  KR_AGENT_PROGRAM_ACTS = 1,
  /* Controls the browser, and asks before each new site and tab too. */
  KR_AGENT_PROGRAM_ASKS = 2
} KrAgentProgramAccess;
enum KrAgentConnectionFlags {
  KR_AGENT_CONNECTION_WORKING = 1u << 0,
  KR_AGENT_CONNECTION_HANDED_OVER = 1u << 1, /* from a chat, not its own idea */
  /* It works in another window, which shows that. */
  KR_AGENT_CONNECTION_ELSEWHERE = 1u << 2
};
/* A program that uses the browser now. The window shows it with a way to stop
 * it for as long as the record exists. */
typedef struct KrAgentConnection {
  size_t struct_size;
  KrAgentRecordId id;
  uint32_t flags;  /* KrAgentConnectionFlags */
  uint32_t access; /* KrAgentProgramAccess */
  KrStr name;
  KrStr icon;
  KrStr path;
  /* Appended. What it does now, in a few words. Empty while it does nothing. */
  KrStr activity;
} KrAgentConnection;

typedef enum KrAgentProgramActionKind {
  /* The user asks for the card. The browser answers with a KrAgentHandOver.
   * `task` is what they typed, if anything. */
  KR_AGENT_PROGRAM_OFFER = 0,
  KR_AGENT_PROGRAM_START = 1,         /* id, program, access, task */
  KR_AGENT_PROGRAM_STAY = 2,          /* id; no more offers in this chat */
  KR_AGENT_PROGRAM_CHOOSE_FOLDER = 3, /* id; the browser's dialog */
  KR_AGENT_PROGRAM_DISCONNECT = 4,    /* id of a connection */
  /* The settings are on screen, so the browser looks for programs again. */
  KR_AGENT_PROGRAM_LIST = 5,
  KR_AGENT_PROGRAM_ADD_TOOLS = 6,    /* program */
  KR_AGENT_PROGRAM_REMOVE_TOOLS = 7, /* program */
  KR_AGENT_PROGRAM_FORGET = 8,       /* program; it asks again next time */
  /* access, of the program or of the connection `id` */
  KR_AGENT_PROGRAM_SET_ACCESS = 9,
  /* Copies the setup for a program that isn't in the list. */
  KR_AGENT_PROGRAM_COPY_SETUP = 10
} KrAgentProgramActionKind;
typedef struct KrAgentProgramAction {
  size_t struct_size;
  uint32_t kind;   /* KrAgentProgramActionKind */
  uint32_t access; /* KrAgentProgramAccess */
  KrAgentRecordId id;
  KrAgentRecordId program;
  KrStr task;
} KrAgentProgramAction;

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* KRYPTON_UI_ABI_AGENT_PROGRAMS_H_ */
