#ifndef KRYPTON_UI_ABI_PLUGINS_H_
#define KRYPTON_UI_ABI_PLUGINS_H_

#include "krypton_ui/abi/core/types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Plugins of the interface: folders with a plugin.json that the module reads,
 * checks and runs by itself. The browser only says where they are, and hands
 * over what the assistant wrote for the user. The module asks the user before
 * it runs any of them, and none runs in a private or guest window. */

/* A picture or another file that a plugin's plugin.json names. */
typedef struct KrPluginFile {
  size_t struct_size;
  KrStr name; /* relative, without folders above */
  const uint8_t* data;
  size_t size;
} KrPluginFile;

/* A plugin that the user asked the assistant for. Nothing of it runs or shows
 * before the user agreed. */
typedef struct KrPluginDraft {
  size_t struct_size;
  uint64_t id; /* the browser's number for it, never zero */
  KrStr manifest; /* the text of plugin.json */
  const KrPluginFile* files;
  size_t file_count;
  size_t file_size; /* sizeof(KrPluginFile) of the caller */
} KrPluginDraft;

typedef enum KrPluginDraftState {
  KR_PLUGIN_DRAFT_PROBLEMS = 0,    /* problems */
  KR_PLUGIN_DRAFT_WAITING = 1,     /* the user looks at it */
  KR_PLUGIN_DRAFT_UNAVAILABLE = 2, /* this window can't take one now */
  KR_PLUGIN_DRAFT_KEPT = 3,
  KR_PLUGIN_DRAFT_DECLINED = 4,
  KR_PLUGIN_DRAFT_REVERTED = 5 /* tried and not kept */
} KrPluginDraftState;

/* What is wrong with a draft, for whoever wrote it. */
typedef struct KrPluginProblem {
  size_t struct_size;
  KrStr place; /* such as contributes.slots[0].view.label */
  KrStr message;
  KrStr expected; /* what is allowed there; empty when nothing helps */
} KrPluginProblem;

/* PROBLEMS and UNAVAILABLE end a draft. After WAITING one more report comes,
 * with what the user decided. */
typedef struct KrPluginDraftReport {
  size_t struct_size;
  uint64_t id;
  uint32_t state; /* KrPluginDraftState */
  const KrPluginProblem* problems;
  size_t problem_count;
  size_t problem_size; /* sizeof(KrPluginProblem) of the caller */
} KrPluginDraftReport;

/* An installed plugin that the assistant wrote, for changing it. */
typedef struct KrPluginManifest {
  size_t struct_size;
  KrStr id;
  KrStr manifest;
} KrPluginManifest;

/* The strings are valid only during the call. */
typedef void (*KrPluginVisitor)(void* context, const KrPluginManifest* plugin);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* KRYPTON_UI_ABI_PLUGINS_H_ */
