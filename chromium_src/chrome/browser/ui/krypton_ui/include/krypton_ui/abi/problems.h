#ifndef KRYPTON_UI_ABI_PROBLEMS_H_
#define KRYPTON_UI_ABI_PROBLEMS_H_

#include "krypton_ui/abi/core/types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum KrProblemFlags {
  /* The module closed this window's interface, and only a restart of the
   * browser brings it back. */
  KR_PROBLEM_INTERFACE_CLOSED = 1u << 0,
  /* The module couldn't contain the failure, and the process ends as soon as
   * the callback returns. */
  KR_PROBLEM_FATAL = 1u << 1
} KrProblemFlags;

/* A failure in the module's own code. The user may publish it,
 * so the module leaves out page titles, addresses and typed text. The host
 * adds the version, system and graphics details. */
typedef struct KrProblemReport {
  size_t struct_size;
  uint32_t flags; /* KrProblemFlags */
  uint32_t reserved;
  KrStr summary;  /* one line that says what failed */
  KrStr location; /* source file and line; identifies the problem */
  KrStr stack;    /* one "module+0xoffset" per line, innermost first */
  KrStr warnings; /* the module's recent warnings, one per line, oldest first */
} KrProblemReport;

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* KRYPTON_UI_ABI_PROBLEMS_H_ */
