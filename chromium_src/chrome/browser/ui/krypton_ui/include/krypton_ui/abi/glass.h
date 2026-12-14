#ifndef KRYPTON_UI_ABI_GLASS_H_
#define KRYPTON_UI_ABI_GLASS_H_

#include "krypton_ui/abi/core/types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Live glass: BGRA8 premultiplied NT shared D3D11 texture, no CPU pixels.
 * Handles are borrowed during registration and duplicated by the module.
 * Producer signals ready; consumer signals release after its final GPU read.
 * Every accepted frame, including a superseded frame, signals release exactly
 * once. Resource ids cannot be reused until dropped. Source excludes all UI
 * islands. Bounds are host client DIPs and map the whole texture. */
enum KrGlassResourceKind { KR_GLASS_D3D11_BGRA8 = 1 };
typedef struct KrGlassBackdropResource {
  size_t struct_size;
  uint64_t id;
  uint32_t kind, width, height;
  uintptr_t texture, ready_fence, release_fence;
  uint64_t adapter_luid;
  KrRect bounds;
} KrGlassBackdropResource;
typedef struct KrGlassBackdropFrame {
  size_t struct_size;
  uint64_t resource_id, revision, ready_value, release_value;
} KrGlassBackdropFrame;
/* Empty regions stops production. A new geometry revision invalidates earlier
 * frames. Copy regions during the callback. Frames arrive on the UI thread;
 * registration/submission never wait for GPU work. */
typedef struct KrGlassBackdropRequest {
  size_t struct_size;
  uint64_t revision;
  const KrRect* regions;
  size_t region_count;
  float scale, sampling_margin;
  uint64_t adapter_luid;
} KrGlassBackdropRequest;

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* KRYPTON_UI_ABI_GLASS_H_ */
