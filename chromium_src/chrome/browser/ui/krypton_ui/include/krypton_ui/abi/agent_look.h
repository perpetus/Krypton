#ifndef KRYPTON_UI_ABI_AGENT_LOOK_H_
#define KRYPTON_UI_ABI_AGENT_LOOK_H_

#include "krypton_ui/abi/core/types.h"

#ifdef __cplusplus
extern "C" {
#endif

enum KrAgentLookFlags { KR_AGENT_LOOK_DARK = 1u << 0 };

/* The colors of the chat around its transcript, which the host draws. They are
 * opaque. */
typedef struct KrAgentLook {
  size_t struct_size;
  uint32_t flags; /* KrAgentLookFlags */
  KrColor background;
  KrColor border; /* of cards */
  KrColor text;
  KrColor accent;
  KrColor accent_text;
} KrAgentLook;

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* KRYPTON_UI_ABI_AGENT_LOOK_H_ */
