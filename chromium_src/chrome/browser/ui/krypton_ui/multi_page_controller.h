// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_MULTI_PAGE_CONTROLLER_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_MULTI_PAGE_CONTROLLER_H_

#include <array>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "base/callback_list.h"
#include "base/containers/flat_map.h"
#include "base/feature_list.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "chrome/browser/ui/krypton_ui/multi_page_commands.h"
#include "chrome/browser/ui/krypton_ui/multi_page_features.h"
#include "chrome/browser/ui/krypton_ui/split_drag.h"
#include "chrome/browser/ui/krypton_ui/split_page_host.h"
#include "krypton_ui/abi/multi_page.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/layout/proposed_layout.h"

class BrowserWindowInterface;
class ContentsContainerView;
class ContentsWebView;
class MultiContentsView;
struct KrShellUI;
struct NavigateParams;
namespace content {
class WebContents;
class NavigationHandle;
}  // namespace content
namespace tabs {
class TabInterface;
}
namespace views {
class View;
}
namespace views {
class LabelButton;
class Button;
}  // namespace views
namespace krypton_ui {
class BrowserAdapter;
class PaneOutline;
class SplitChrome;
class SplitDivider;
class SplitMenuModel;
struct SplitMenuCommand;
class GlanceControlsView;
class GlanceBackdrop;
class GlanceGenie;

struct MultiPageVisibilityChange {
  bool handled = false;
  std::array<tabs::TabInterface*, 5> hidden{};
  size_t count = 0;
};

// Owns host tab identities and live surfaces, not layout rules. Bounded edits
// and geometry are evaluated synchronously by the optional shared ABI slots.
// Created only by an explicit feature action or valid session restoration.
class MultiPageController final : public SplitPageHost {
 public:
  explicit MultiPageController(BrowserAdapter& owner);
  ~MultiPageController() override;
  MultiPageController(const MultiPageController&) = delete;
  MultiPageController& operator=(const MultiPageController&) = delete;
  [[nodiscard]] static bool HasCompleteModule(const KrShellUI* api);
  [[nodiscard]] bool HasSnapLayouts() const;
  [[nodiscard]] bool editing_group() const { return editing_group_; }
  struct GroupInfo {
    KrSplitGroupId id;
    KrSpaceId space;
    uint64_t revision;
    KrSplitLayout layout;
    size_t count;
    size_t index;
  };
  [[nodiscard]] std::optional<GroupInfo> Describe(KrTabId tab) const;
  [[nodiscard]] bool ProtectsFromArchive(KrTabId tab) const {
    return glance_.parent == tab || glance_.child == tab || Describe(tab);
  }
  [[nodiscard]] KrResult Command(const KrMultiPageCommand& command);
  // Adds `other` to `pivot`'s group, or pairs them. A full group leaves
  // `other` an ordinary tab.
  [[nodiscard]] KrResult JoinSplit(KrTabId pivot,
                                   KrTabId other,
                                   KrSplitLayout layout);
  // The module resolved a new outline colour for the focused page.
  void OutlineChanged();
  // The user drags a tab from the module's chrome over the pages, at `point` in
  // the contents view. Returns whether the tab can join them. The module calls
  // these, so every change waits until the call has returned.
  [[nodiscard]] bool DragTab(KrTabId tab, gfx::Point point);
  // Returns whether the pages take the tab.
  [[nodiscard]] bool DropTab(KrTabId tab, gfx::Point point);
  void CancelTabDrag();
  void ThemeChanged();
  // Called only after Chromium has completed or waived its unload check.
  [[nodiscard]] bool DeferGlanceDestruction(content::WebContents* contents);
  [[nodiscard]] bool ShouldAnimateGlanceClose(
      content::WebContents* contents) const;
  [[nodiscard]] bool active() const { return active_; }
  [[nodiscard]] ContentsContainerView* ActiveContainer() const;
  [[nodiscard]] ContentsContainerView* InactiveContainer() const;
  [[nodiscard]] bool PrepareSelection(content::WebContents* contents);
  [[nodiscard]] bool BeforeSelection(tabs::TabInterface* target);
  [[nodiscard]] bool BeforeWorkspaceChange(KrSpaceId space);
  [[nodiscard]] bool BeforeTabMove(KrTabId tab, KrSpaceId space, size_t index);
  [[nodiscard]] tabs::TabInterface* PresentedTab(tabs::TabInterface* tab) const;
  [[nodiscard]] MultiPageVisibilityChange SelectionVisibility(
      tabs::TabInterface* target);
  [[nodiscard]] bool BeforeClose(content::WebContents* contents);
  void BeforeUnloadResult(content::WebContents* contents, bool proceed);
  void Removed(KrTabId id);
  void Replaced(KrTabId id);
  void Focus(content::WebContents* contents);
  // Native focus notifications can arrive inside TabStripModel mutations.
  // Coalesce them and activate only after the mutation has completed.
  void ScheduleFocus(content::WebContents* contents);
  void AppendLayout(gfx::Rect available, views::ProposedLayout& layout);
  [[nodiscard]] bool ExecuteLayoutShortcut(KrSplitLayout layout, bool unsplit);
  [[nodiscard]] bool HandleKey(unsigned int key,
                               bool control,
                               bool alt,
                               bool shift);
  uint64_t GlancePromptGeneration() const;
  void AnswerGlancePrompt(uint64_t generation, bool keep);
  void ClearGlancePrompt();
  [[nodiscard]] content::WebContents* OpenGlance(
      NavigateParams& params,
      base::OnceCallback<void(content::NavigationHandle&)> callback = {},
      bool automatic = false);
  void RestoreGroups();
  void ScheduleRestore();
  [[nodiscard]] bool MoveGroup(KrTabId tab, KrSpaceId space);
  [[nodiscard]] bool PinGroup(KrTabId tab, bool pinned);
  [[nodiscard]] bool DetachMember(KrTabId tab);
  [[nodiscard]] gfx::Rect ActiveBounds() const;

  // SplitPageHost:
  void SelectSplitPage(KrTabId tab) override;
  void RunSplitAction(KrTabId tab,
                      SplitAction action,
                      const gfx::Rect& anchor,
                      int event_flags) override;
  void EditSplitAddress(KrTabId tab, const gfx::Rect& bar) override;
  std::optional<uint64_t> ResizeSplit(size_t index,
                                      float weight,
                                      bool complete,
                                      KrSplitGroupId group,
                                      uint64_t revision) override;
  void MoveSplitWindow(const gfx::Point& point) override;
  [[nodiscard]] bool BeginSplitDrag(KrTabId tab,
                                    const gfx::Point& point) override;
  void UpdateSplitDrag(const gfx::Point& point) override;
  void EndSplitDrag(bool drop) override;

 private:
  struct Group {
    KrSplitGroupId id = 0;
    KrSpaceId space = 0;
    uint64_t revision = 1;
    KrSplitLayout layout = KR_SPLIT_COLUMNS;
    size_t count = 0;
    KrTabId selected = 0;
    std::array<KrSplitMember, 4> members{};
    std::array<KrSplitWeight, 3> weights{};
    // How a layout that the user arranged divides its area.
    uint32_t topology = 0;
    Group();
    [[nodiscard]] KrSplitGroup Record();
    void Adopt(const KrSplitGroup& record);
  };

  // A page that the user moves within its split, or a tab from the module's
  // chrome that can join the pages.
  struct PageDrag {
    KrTabId tab = 0;
    bool joins = false;
    // The split that the drag began on, or the page that a tab joins.
    KrSplitGroupId group = 0;
    uint64_t revision = 0;
    KrTabId page = 0;
    // The pages' places when the drag began.
    std::vector<SplitSlot> slots;
    gfx::Rect area;
    gfx::Point point;
    std::optional<SplitPlace> place;
    // Whether the page that follows the pointer shows.
    bool shown = false;
    // Whether this controller lays out a single page for the drag.
    bool staged = false;
  };

  struct PendingDeparture {
    KrTabId parent = 0;
    base::WeakPtr<content::WebContents> source;
    std::unique_ptr<NavigateParams> params;
    base::OnceCallback<void(content::NavigationHandle&)> callback;
    base::OnceClosure action;
    bool automatic = false;
  };
  [[nodiscard]] Group* GroupFor(KrTabId tab);
  [[nodiscard]] KrResult CreateGroup(std::span<const KrTabId> tabs,
                                     KrSplitLayout layout,
                                     KrTabId active);
  [[nodiscard]] KrResult EditGroup(KrSplitGroupId id,
                                   const KrSplitEdit& edit,
                                   bool persist = true);
  void Publish(Group& group);
  // Tells the module only that the shares of the pages changed.
  void PublishRecord(Group& group);
  void Persist(Group& group);
  void Dissolve(KrSplitGroupId id);
  void RequestCloseGlance(KrTabId departure = 0, bool close_parent = false);
  bool DeferDeparture(base::OnceClosure action);
  void PromoteGlance(bool split);
  void PublishGlance();
  void BindVisible(tabs::TabInterface* selected);
  void EnsureChrome();
  SplitChrome& EnsureSplitChrome();
  // The container that shows `tab` as one of the pages.
  [[nodiscard]] std::optional<size_t> SlotFor(KrTabId tab) const;
  // Parts that glide from where they are to where the next layout puts them.
  [[nodiscard]] std::vector<views::View*> MovingParts() const;
  [[nodiscard]] bool IsPageFullscreen() const;
  // Lets a saved tab stay where it is: returns a copy of it for a split.
  [[nodiscard]] tabs::TabInterface* CopyAsRegularTab(tabs::TabInterface& tab);

  // multi_page_drag.cc:
  // The edit that puts `tab` at `place` in `group`.
  [[nodiscard]] KrSplitEdit PlaceEdit(const Group& group,
                                      KrTabId tab,
                                      SplitPlace place) const;
  // What the pages of the drag would look like with `place`.
  [[nodiscard]] std::optional<Group> Preview(SplitPlace place) const;
  // The places of the pages that are on screen, in the contents view.
  [[nodiscard]] std::vector<SplitSlot> VisibleSlots() const;
  // The drag of `tab` over the pages as they are now, if it can join them.
  [[nodiscard]] std::optional<PageDrag> JoinDrag(KrTabId tab) const;
  void ScheduleTabDrag();
  void UpdateTabDrag();
  void JoinAt(KrTabId tab, SplitPlace place);
  void SetDragPlace(std::optional<SplitPlace> place);
  // Forgets the drag. ClearDrag also puts the pages back.
  void ResetDrag();
  void ClearDrag();
  // Forgets a drag that began over other pages than those of `page`.
  void DropStaleDrag(KrTabId page);

  // multi_page_split_actions.cc:
  void RemoveFromSplit(KrTabId tab, bool alone);
  void AddPageBeside(KrTabId tab, KrSplitSide side);
  void OpenSplitMenu(KrTabId tab, gfx::Point point);
  void RunSplitMenu(KrTabId tab, const SplitMenuCommand& command);
  // The page next to `tab` on `side`, or 0.
  [[nodiscard]] KrTabId Neighbor(KrTabId tab, KrSplitSide side) const;
  void ScheduleGlancePresentation(ContentsContainerView* parent,
                                  gfx::Size size);
  void FinishGlanceOpen(KrGlanceState expected);
  void AnimateGlanceCard(bool opening, base::OnceClosure complete = {});
  // Ends a running magic lamp in its final state and runs its completion.
  void CancelGlanceGenie();
  void FinishGlanceClose(KrGlanceState expected,
                         base::WeakPtr<content::WebContents> contents);
  void UpdateGlanceParent(ContentsContainerView* parent,
                          gfx::Size size,
                          bool animate);
  void ReleaseHidden();
  // `glide` lets the pages move to their new places instead of jump.
  void ScheduleLayout(bool glide = false);
  [[nodiscard]] ContentsContainerView* EnsureContainer(size_t index);
  [[nodiscard]] tabs::TabInterface* Tab(KrTabId id) const;
  const raw_ref<BrowserAdapter> owner_;
  const raw_ptr<MultiContentsView> view_;
  base::flat_map<KrSplitGroupId, Group> groups_;
  base::flat_map<KrTabId, KrSplitGroupId> membership_;
  std::array<raw_ptr<ContentsContainerView>, 5> containers_{};
  std::array<KrTabId, 5> bound_tabs_{};
  // The tabs that the last layout placed.
  std::array<KrTabId, 5> laid_out_tabs_{};
  std::unique_ptr<SplitChrome> split_chrome_;
  std::array<raw_ptr<SplitDivider>, 3> dividers_{};
  raw_ptr<PaneOutline> outline_ = nullptr;
  std::optional<PageDrag> drag_;
  // What the pages look like while the user drags one over a place.
  std::optional<Group> preview_;
  bool drag_scheduled_ = false;
  std::unique_ptr<SplitMenuModel> split_menu_;
  base::ScopedClosureRunner split_menu_lease_;
  std::array<gfx::Rect, 5> surface_bounds_{};
  std::array<KrPaneBounds, 4> pane_bounds_{};
  std::array<KrDividerBounds, 3> divider_bounds_{};
  bool opening_automatic_ = false;
  KrGlanceState glance_{.struct_size = sizeof(KrGlanceState)};
  KrMultiPageMetrics metrics_{.struct_size = sizeof(KrMultiPageMetrics)};
  std::optional<Group> visible_;
  size_t selected_container_ = 0;
  size_t pane_count_ = 0;
  bool active_ = false, binding_ = false, layout_scheduled_ = false;
  bool glide_ = false;
  // Whether the module can put a page on any side of another.
  bool placement_ = false;
  bool editing_group_ = false;
  bool restore_scheduled_ = false;
  bool close_parent_ = false;
  KrTabId opening_parent_ = 0;
  KrTabId pending_focus_ = 0;
  KrTabId focus_origin_ = 0;
  base::WeakPtr<content::WebContents> pending_focus_contents_;
  bool focus_scheduled_ = false;
  std::unique_ptr<PendingDeparture> pending_departure_;
  KrSplitGroupId next_group_ = 1;
  raw_ptr<views::View> glance_toolbar_ = nullptr;
  raw_ptr<GlanceControlsView> glance_controls_ = nullptr;
  raw_ptr<GlanceBackdrop> glance_backdrop_ = nullptr;
  raw_ptr<views::Button> glance_split_button_ = nullptr;
  raw_ptr<ContentsContainerView> dimmed_parent_ = nullptr;
  gfx::Size dimmed_size_;
  gfx::Point glance_origin_;
  uint64_t glance_animated_generation_ = 0;
  bool glance_close_animating_ = false;
  bool glance_close_ready_ = false;
  bool glance_presentation_scheduled_ = false;
  bool glance_fast_resize_before_ = false;
  raw_ptr<ContentsContainerView> desired_glance_parent_ = nullptr;
  gfx::Size desired_glance_parent_size_;
  std::unique_ptr<GlanceGenie> glance_genie_;
  base::WeakPtrFactory<MultiPageController> weak_factory_{this};
};

// Small guarded hooks used by Chromium patches. All have a direct no-op path
// when KryptonUI, its controller, or the feature gate is absent.
[[nodiscard]] bool AllowMultiPageSelection(tabs::TabInterface* current,
                                           tabs::TabInterface* target);
[[nodiscard]] bool AllowMultiPageClose(content::WebContents* contents);
void MultiPageBeforeUnloadResult(content::WebContents* contents, bool proceed);
[[nodiscard]] bool DeferGlanceDestruction(content::WebContents* contents);
[[nodiscard]] bool ShouldAnimateGlanceClose(content::WebContents* contents);
void ReleaseMultiPageMemberForNativeSplit(tabs::TabInterface* tab);
[[nodiscard]] MultiPageVisibilityChange MultiPageSelectionVisibility(
    tabs::TabInterface* current,
    tabs::TabInterface* target);
[[nodiscard]] bool PinMultiPageGroup(tabs::TabInterface* tab, bool pinned);
}  // namespace krypton_ui
#endif
