#ifndef KRYPTON_UI_ABI_MULTI_PAGE_H_
#define KRYPTON_UI_ABI_MULTI_PAGE_H_

#include "krypton_ui/abi/core/types.h"
#include "krypton_ui/abi/tabs.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Optional multi-page protocol. Capability bits describe implemented behavior,
 * not user preferences. Hosts must also check every required module slot.
 * Neither feature is exposed until both sides advertise COMPLETE support. */
typedef enum KrMultiPageCapability {
  KR_MULTI_PAGE_PROTOCOL = 1u << 0,
  KR_MULTI_PAGE_LAYOUT = 1u << 1,
  KR_MULTI_PAGE_REDUCERS = 1u << 2,
  KR_MULTI_PAGE_SPLITS = 1u << 3,
  KR_MULTI_PAGE_GLANCE = 1u << 4,
  KR_MULTI_PAGE_COMPLETE = (1u << 5) - 1,
  /* Additional snap topologies and show_split_chooser_for_layout. COMPLETE
   * deliberately keeps its original meaning for older ABI-v2 peers. */
  KR_MULTI_PAGE_SNAP_LAYOUTS = 1u << 5,
  /* KR_SPLIT_PLACE, and with it KR_SPLIT_CUSTOM and a group's topology. */
  KR_MULTI_PAGE_PLACEMENT = 1u << 6
} KrMultiPageCapability;
typedef enum KrSplitLayout {
  KR_SPLIT_COLUMNS = 0,
  KR_SPLIT_ROWS = 1,
  KR_SPLIT_GRID = 2,
  KR_SPLIT_WIDE_LEFT = 3,
  KR_SPLIT_WIDE_RIGHT = 4,
  KR_SPLIT_WIDE_CENTER = 5,
  KR_SPLIT_MAIN_LEFT = 6,
  KR_SPLIT_MAIN_RIGHT = 7,
  KR_SPLIT_MAIN_TOP = 8,
  KR_SPLIT_MAIN_BOTTOM = 9,
  /* An arrangement that a PLACE edit made and no other layout describes. It
   * can't be chosen; the group's topology holds it. */
  KR_SPLIT_CUSTOM = 10
} KrSplitLayout;
typedef struct KrSplitMember {
  size_t struct_size;
  KrTabId tab;
} KrSplitMember;
typedef struct KrSplitWeight {
  size_t struct_size;
  float value;
} KrSplitWeight;
typedef struct KrSplitGroup {
  size_t struct_size;
  KrSplitGroupId id;
  KrSpaceId space;
  uint64_t revision;
  KrSplitLayout layout;
  KrTabId active_tab;
  KrSplitMember* members;
  size_t member_count;
  size_t member_size;
  KrSplitWeight* weights; /* three normalized binary-tree divider weights */
  size_t weight_count;
  size_t weight_size;
  /* Appended. How a CUSTOM layout divides its area, and 0 for the others. Only
   * the module can read it; the host keeps it with the group. */
  uint32_t topology;
  uint32_t reserved;
} KrSplitGroup;
typedef enum KrSplitEditKind {
  KR_SPLIT_ACTIVATE = 0,
  KR_SPLIT_SET_LAYOUT = 1,
  KR_SPLIT_INSERT = 2,
  KR_SPLIT_DETACH = 3,
  KR_SPLIT_MOVE = 4,
  KR_SPLIT_RESIZE = 5,
  KR_SPLIT_UNSPLIT = 6,
  KR_SPLIT_SET_WORKSPACE = 7,
  /* Puts tab on a side of target, or of the whole split when target is 0. A tab
   * from outside the group joins it. */
  KR_SPLIT_PLACE = 8
} KrSplitEditKind;
typedef enum KrSplitSide {
  KR_SPLIT_SIDE_START = 0, /* left, or right in right-to-left windows */
  KR_SPLIT_SIDE_END = 1,
  KR_SPLIT_SIDE_TOP = 2,
  KR_SPLIT_SIDE_BOTTOM = 3,
  /* The place of target itself, which takes the place of tab. Only for tabs of
   * the same group. */
  KR_SPLIT_SIDE_CENTER = 4
} KrSplitSide;
typedef struct KrSplitEdit {
  size_t struct_size;
  KrSplitEditKind kind;
  uint64_t revision;
  KrTabId tab;
  KrSpaceId space;
  size_t index;
  KrSplitLayout layout;
  float weight;
  /* Appended, for PLACE. */
  uint32_t side; /* KrSplitSide */
  KrTabId target;
} KrSplitEdit;
typedef struct KrSplitCreateRequest {
  size_t struct_size;
  KrSplitGroupId id;
  KrSpaceId space;
  const KrSplitMember* members;
  size_t member_count;
  size_t member_size;
  KrTabId active_tab;
  KrSplitLayout layout;
} KrSplitCreateRequest;
typedef struct KrSplitCopyMember {
  size_t struct_size;
  KrTabId source;
  bool copy;
} KrSplitCopyMember;
typedef struct KrSplitCopyRequest {
  size_t struct_size;
  const KrTab* tabs;
  size_t count;
  size_t tab_size;
  KrSpaceId space;
} KrSplitCopyRequest;
typedef struct KrSplitCopyPlan {
  size_t struct_size;
  KrSplitCopyMember* members;
  size_t count;
  size_t member_size;
  bool pinned;
} KrSplitCopyPlan;
typedef struct KrPaneBounds {
  size_t struct_size;
  KrTabId tab;
  KrRect bounds;
  KrRect controls; /* optional browser-owned pane menu, within bounds */
} KrPaneBounds;
typedef struct KrDividerBounds {
  size_t struct_size;
  KrRect bounds;
  KrRect available;
  uint32_t index;
  bool horizontal; /* false: column divider, true: row divider */
} KrDividerBounds;
typedef struct KrSplitGeometry {
  size_t struct_size;
  KrPaneBounds* panes;
  size_t pane_count;
  size_t pane_size;
  KrDividerBounds* dividers;
  size_t divider_count;
  size_t divider_size;
} KrSplitGeometry;
typedef struct KrSplitLayoutRequest {
  size_t struct_size;
  const KrSplitGroup* group;
  KrRect page; /* synchronous client DIPs, independent of XAML rendering */
  float divider_width;
  bool right_to_left;
} KrSplitLayoutRequest;
typedef enum KrGlancePhase {
  KR_GLANCE_CLOSED = 0,
  KR_GLANCE_OPEN = 1,
  KR_GLANCE_CLOSING = 2
} KrGlancePhase;
typedef struct KrGlanceState {
  size_t struct_size;
  KrTabId parent;
  KrTabId child;
  uint64_t generation;
  KrGlancePhase phase;
  KrTabId departure;
  /* Optional presentation data, published with set_glance. The bounds are
   * the current Glance page in client DIPs, as returned by layout_glance_card.
   */
  bool prompt_due;
  KrRect prompt_bounds;
} KrGlanceState;
typedef enum KrGlanceEditKind {
  KR_GLANCE_CREATE = 0,
  KR_GLANCE_REUSE = 1,
  KR_GLANCE_REQUEST_CLOSE = 2,
  KR_GLANCE_CANCEL_CLOSE = 3,
  KR_GLANCE_DID_CLOSE = 4,
  KR_GLANCE_EXPAND = 5,
  KR_GLANCE_SPLIT = 6
} KrGlanceEditKind;
typedef struct KrGlanceEdit {
  size_t struct_size;
  KrGlanceEditKind kind;
  KrTabId parent;
  KrTabId child;
  uint64_t generation;
  KrTabId departure;
  size_t parent_members;
} KrGlanceEdit;
typedef struct KrMultiPageMetrics {
  size_t struct_size;
  float divider_width;
  float glance_inset;
  float glance_toolbar_height;
  uint32_t motion_ms;
  float outline_width; /* appended; KrWindowBackdrop.pane_outline's stroke */
  /* Appended Glance metrics; DIPs, scales and finite motion. */
  float glance_button_size;
  float glance_button_gap;
  float glance_controls_padding;
  float glance_icon_size;
  uint32_t glance_motion_ms;
  uint32_t glance_controls_ms;
  float glance_controls_offset;
  float glance_parent_scale;
  float glance_parent_opacity;
  float glance_shadow_blur;
  float glance_shadow_offset;
  float glance_button_shadow_blur;
  float glance_hover_scale;
  float glance_press_scale;
  float glance_disabled_opacity;
  bool glance_controls_on_left;
  uint32_t glance_button_motion_ms;
  float glance_close_speed;
  /* Appended compositor-only genie-lamp keyframes. */
  float glance_genie_source_scale_x;
  float glance_genie_source_scale_y;
  float glance_genie_neck_scale_x;
  float glance_genie_neck_scale_y;
  float glance_genie_bend_degrees;
  float glance_genie_travel;
  float glance_genie_first_fraction;
  float glance_genie_second_fraction;
  float glance_genie_settle_scale;
  float glance_genie_source_opacity;
} KrMultiPageMetrics;
typedef struct KrGlanceGeometry {
  size_t struct_size;
  KrRect frame;
  KrRect toolbar;
  KrRect page;
} KrGlanceGeometry;
typedef enum KrMultiPageCommandKind {
  KR_MULTI_PAGE_NEW_SPLIT = 0,
  KR_MULTI_PAGE_EDIT_SPLIT = 1,
  KR_MULTI_PAGE_CLOSE_GLANCE = 2,
  KR_MULTI_PAGE_EXPAND_GLANCE = 3,
  KR_MULTI_PAGE_SPLIT_GLANCE = 4,
  KR_MULTI_PAGE_OPEN_GLANCE = 5,
  KR_MULTI_PAGE_CHOOSE_SPLIT_LAYOUT = 6,
  KR_MULTI_PAGE_SET_SPLIT_LAYOUT = 7
} KrMultiPageCommandKind;
typedef struct KrMultiPageCommand {
  size_t struct_size;
  KrMultiPageCommandKind kind;
  KrTabId tab;
  KrSplitGroupId group;
  uint64_t revision;
  const KrSplitEdit* edit;
  const KrSplitMember* members;
  size_t member_count;
  size_t member_size;
  KrSplitLayout layout;
  KrStr
      url; /* context-menu HTTP(S) links; never infer intent from a download */
} KrMultiPageCommand;

typedef enum KrTabPageDragPhase {
  KR_TAB_PAGE_DRAG_MOVE = 0,
  KR_TAB_PAGE_DRAG_DROP = 1,
  KR_TAB_PAGE_DRAG_CANCEL = 2 /* also when the pointer leaves the page */
} KrTabPageDragPhase;
/* A tab that the user drags from the module's own chrome over the page. */
typedef struct KrTabPageDrag {
  size_t struct_size;
  KrTabId tab;
  uint32_t phase; /* KrTabPageDragPhase */
  float x;        /* the pointer, in client DIPs */
  float y;
} KrTabPageDrag;

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* KRYPTON_UI_ABI_MULTI_PAGE_H_ */
