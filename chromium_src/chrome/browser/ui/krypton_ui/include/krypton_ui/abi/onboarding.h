#ifndef KRYPTON_UI_ABI_ONBOARDING_H_
#define KRYPTON_UI_ABI_ONBOARDING_H_

#include "krypton_ui/abi/core/types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Native first-run onboarding. The module owns the moments and their motion;
 * the host owns every saved choice and confirms it through the usual updates
 * (set_layout_prefs, set_workspace_theme, privacy upserts). Import sources are
 * published while onboarding is visible. Shared search/default-browser services
 * may also publish while settings is visible. Records are copied. */
typedef enum KrOnboardingStep {
  KR_ONBOARDING_STEP_IGNITION = 0,
  KR_ONBOARDING_STEP_SHAPE = 1,
  KR_ONBOARDING_STEP_COLOR = 2,
  KR_ONBOARDING_STEP_IMPORT = 3,
  KR_ONBOARDING_STEP_SEARCH = 4,
  KR_ONBOARDING_STEP_PRIVACY = 5,
  KR_ONBOARDING_STEP_DEFAULT_BROWSER = 6,
  KR_ONBOARDING_STEP_READY = 7,
  KR_ONBOARDING_STEP_SYNC = 8 /* optional; shown after IMPORT */
} KrOnboardingStep;
enum KrOnboardingFlags {
  KR_ONBOARDING_FIRST_RUN = 1u << 0 /* first window of a new profile */
};
typedef struct KrOnboardingRequest {
  size_t struct_size;
  uint32_t flags; /* KrOnboardingFlags */
  uint32_t step;  /* KrOnboardingStep to start at; unavailable steps skip */
} KrOnboardingRequest;
enum KrImportItems {
  KR_IMPORT_BOOKMARKS = 1u << 0,
  KR_IMPORT_HISTORY = 1u << 1,
  KR_IMPORT_PASSWORDS = 1u << 2,
  KR_IMPORT_SEARCH_ENGINES = 1u << 3,
  KR_IMPORT_AUTOFILL = 1u << 4,
  KR_IMPORT_EXTENSIONS = 1u << 5
};
typedef struct KrImportSource {
  size_t struct_size;
  KrImportSourceId id;
  uint32_t items; /* KrImportItems this source can provide */
  uint32_t order;
  KrStr name;
  KrImageId icon; /* 0: none */
} KrImportSource;
typedef enum KrImportState {
  KR_IMPORT_IDLE = 0,
  KR_IMPORT_RUNNING = 1,
  KR_IMPORT_SUCCEEDED = 2,
  KR_IMPORT_FAILED = 3
} KrImportState;
typedef struct KrImportProgress {
  size_t struct_size;
  KrImportSourceId source;
  uint32_t state; /* KrImportState */
  float fraction; /* 0..1; negative when unknown */
} KrImportProgress;
enum KrDefaultBrowserFlags {
  KR_DEFAULT_BROWSER_IS_DEFAULT = 1u << 0,
  KR_DEFAULT_BROWSER_CAN_SET = 1u << 1,
  KR_DEFAULT_BROWSER_MANAGED = 1u << 2, /* policy decides */
  KR_DEFAULT_BROWSER_PENDING = 1u << 3  /* Windows is asking the user */
};
typedef struct KrDefaultBrowserState {
  size_t struct_size;
  uint32_t flags; /* KrDefaultBrowserFlags */
} KrDefaultBrowserState;
enum KrSearchEngineFlags {
  KR_SEARCH_ENGINE_DEFAULT = 1u << 0,
  KR_SEARCH_ENGINE_MANAGED = 1u << 1 /* policy sets the default */
};
typedef struct KrSearchEngine {
  size_t struct_size;
  KrSearchEngineId id;
  uint32_t flags; /* KrSearchEngineFlags */
  uint32_t order;
  KrStr name;
  KrStr keyword;
  KrImageId icon; /* 0: none */
  /* Listed in the address field's own menu: built in or added by the user, and
   * not merely noticed on a visited site. */
  bool in_address_menu;
} KrSearchEngine;
typedef enum KrOnboardingOutcome {
  KR_ONBOARDING_COMPLETED = 0,
  KR_ONBOARDING_SKIPPED = 1,
  KR_ONBOARDING_CLOSED = 2 /* the window closed while it was showing */
} KrOnboardingOutcome;
typedef struct KrOnboardingResult {
  size_t struct_size;
  uint32_t outcome;   /* KrOnboardingOutcome */
  uint32_t last_step; /* KrOnboardingStep */
} KrOnboardingResult;

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* KRYPTON_UI_ABI_ONBOARDING_H_ */
