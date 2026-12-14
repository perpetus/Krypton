#ifndef KRYPTON_UI_ABI_PRIVACY_H_
#define KRYPTON_UI_ABI_PRIVACY_H_

#include "krypton_ui/abi/core/types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum KrPrivacyFeatureGroup {
  KR_PRIVACY_GROUP_REMOTE = 0,
  KR_PRIVACY_GROUP_LOCAL_NETWORK = 1,
  KR_PRIVACY_GROUP_ON_DEVICE = 2
} KrPrivacyFeatureGroup;
typedef enum KrPrivacyRisk {
  KR_PRIVACY_RISK_NONE = 0,
  KR_PRIVACY_RISK_LOW = 1,
  KR_PRIVACY_RISK_MODERATE = 2,
  KR_PRIVACY_RISK_HIGH = 3
} KrPrivacyRisk;
enum KrPrivacyFeatureFlags {
  KR_PRIVACY_FEATURE_ENABLED = 1u << 0,
  KR_PRIVACY_FEATURE_NEEDS_RESTART = 1u << 1,
  KR_PRIVACY_FEATURE_RESTART_PENDING = 1u << 2,
  KR_PRIVACY_FEATURE_MANAGED = 1u << 3,
  KR_PRIVACY_FEATURE_ONBOARDING = 1u << 4
};
/* Owned by the host for the duration of the call; the module copies strings.
 * Ids are stable across releases. Saved choices change only on host upsert. */
typedef struct KrPrivacyFeature {
  size_t struct_size;
  KrPrivacyFeatureId id;
  uint32_t group;
  uint32_t risk;
  uint32_t flags;
  uint32_t order;
  KrStr title;
  KrStr summary;
  KrStr data_shared;
  KrStr risk_detail;
  KrStr when_off;
  KrStr manage_url;
} KrPrivacyFeature;

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* KRYPTON_UI_ABI_PRIVACY_H_ */
