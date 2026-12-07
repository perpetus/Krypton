// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "third_party/blink/renderer/core/frame/krypton_top_edge_color_sampler.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <utility>

#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/time/time.h"
#include "third_party/blink/public/mojom/krypton_top_edge/top_edge_color.mojom-blink.h"
#include "third_party/blink/public/platform/interface_registry.h"
#include "third_party/blink/renderer/core/css/properties/longhands.h"
#include "third_party/blink/renderer/core/dom/document.h"
#include "third_party/blink/renderer/core/dom/element.h"
#include "third_party/blink/renderer/core/dom/events/native_event_listener.h"
#include "third_party/blink/renderer/core/event_type_names.h"
#include "third_party/blink/renderer/core/frame/dom_visual_viewport.h"
#include "third_party/blink/renderer/core/frame/local_dom_window.h"
#include "third_party/blink/renderer/core/frame/local_frame.h"
#include "third_party/blink/renderer/core/frame/local_frame_view.h"
#include "third_party/blink/renderer/core/frame/visual_viewport.h"
#include "third_party/blink/renderer/core/layout/hit_test_location.h"
#include "third_party/blink/renderer/core/layout/hit_test_result.h"
#include "third_party/blink/renderer/core/layout/layout_box.h"
#include "third_party/blink/renderer/core/layout/layout_view.h"
#include "third_party/blink/renderer/core/page/chrome_client.h"
#include "third_party/blink/renderer/core/page/page.h"
#include "third_party/blink/renderer/core/page/page_visibility_observer.h"
#include "third_party/blink/renderer/core/paint/paint_layer_scrollable_area.h"
#include "third_party/blink/renderer/core/scroll/scrollable_area.h"
#include "third_party/blink/renderer/core/style/fill_layer.h"
#include "third_party/blink/renderer/core/style/krypton_boost_colors.h"
#include "third_party/blink/renderer/core/style/style_image.h"
#include "third_party/blink/renderer/platform/geometry/layout_unit.h"
#include "third_party/blink/renderer/platform/geometry/length_functions.h"
#include "third_party/blink/renderer/platform/graphics/blend_mode.h"
#include "third_party/blink/renderer/platform/heap/garbage_collected.h"
#include "third_party/blink/renderer/platform/mojo/heap_mojo_associated_receiver.h"
#include "third_party/blink/renderer/platform/mojo/heap_mojo_associated_remote.h"
#include "third_party/blink/renderer/platform/supplementable.h"
#include "third_party/blink/renderer/platform/timer.h"
#include "third_party/blink/renderer/platform/wtf/functional.h"

namespace blink {
namespace {

constexpr auto kSampleDelay = base::Milliseconds(100);
constexpr auto kMaxSampleDelay = base::Milliseconds(500);
constexpr int kUnchangedPassesBeforeBackoff = 3;
constexpr std::array<float, 4> kProbeFractions{0.125f, 0.375f, 0.625f, 0.875f};
constexpr size_t kMaxHitVisits = 96;
constexpr size_t kMaxQualifyingBoxes = 32;
constexpr size_t kMaxPinnedAncestors = 32;
constexpr size_t kMaxBackgroundLayers = 16;
constexpr float kProbeDepthDip = 2;
constexpr float kMinimumHeightDip = 11;
constexpr float kEdgeTolerance = 1;

struct SampleState {
  uint64_t dom;
  uint64_t style;
  uint64_t layout;
  uint64_t scroll;
  bool operator==(const SampleState&) const = default;
};

struct ProbeResult {
  uint32_t color = 0;
  bool veto = false;
  bool no_candidate = false;
};

Color ResolveBackground(const LayoutBox& box) {
  const krypton_boost::PaintScope paint;
  return box.ResolveColor(GetCSSPropertyBackgroundColor());
}

Color ResolveDocumentBackground(LocalFrameView& view) {
  const krypton_boost::PaintScope paint;
  return view.DocumentBackgroundColor();
}

bool FitsRepeatedTile(const Length& length,
                      float positioning_extent,
                      float box_extent,
                      EFillAttachment attachment) {
  if (!length.IsFixed() && (attachment != EFillAttachment::kScroll ||
                            !length.HasOnlyFixedAndPercent())) {
    return false;
  }
  const float extent = FloatValueForLength(length, positioning_extent);
  return extent > 0 && extent <= box_extent * 0.5f;
}

bool IsSmallRepeatedTile(const LayoutBox& box, const FillLayer& layer) {
  if (layer.Repeat().x != EFillRepeat::kRepeatFill ||
      layer.Repeat().y != EFillRepeat::kRepeatFill) {
    return false;
  }

  const auto border = box.PhysicalBorderBoxRect().size;
  // The viewport takes the root element's background as local layers,
  // positioned against the root element's box.
  const LayoutBox* origin_box = &box;
  auto attachment = layer.Attachment();
  if (box.IsLayoutView() && attachment == EFillAttachment::kLocal) {
    const auto* root = box.GetDocument().documentElement();
    origin_box = root ? root->GetLayoutBox() : nullptr;
    if (!origin_box) {
      return false;
    }
    attachment = EFillAttachment::kScroll;
  }
  auto positioning = origin_box->PhysicalBorderBoxRect().size;
  if (layer.Origin() == EFillBox::kPadding) {
    positioning = origin_box->PhysicalPaddingBoxRect().size;
  } else if (layer.Origin() == EFillBox::kContent) {
    positioning = origin_box->PhysicalContentBoxRect().size;
  } else if (layer.Origin() != EFillBox::kBorder) {
    return false;
  }
  const auto& size = layer.SizeLength();
  return FitsRepeatedTile(size.Width(), positioning.width.ToFloat(),
                          border.width.ToFloat(), attachment) &&
         FitsRepeatedTile(size.Height(), positioning.height.ToFloat(),
                          border.height.ToFloat(), attachment);
}

bool HasOnlyDecorativeBackgroundImages(const LayoutBox& box) {
  size_t visited = 0;
  for (const FillLayer* layer = &box.Style().BackgroundLayers(); layer;
       layer = layer->Next()) {
    if (visited++ == kMaxBackgroundLayers) {
      return false;
    }
    const auto* image = layer->GetImage();
    if (!image) {
      continue;
    }
    // Restrict the exception to URL images. Generated and compound images can
    // contain gradients, whose colors cannot be inferred from the base color.
    if (!image->IsImageResource() ||
        layer->SizeType() != EFillSizeType::kSizeLength ||
        (layer->Repeat().x == EFillRepeat::kNoRepeatFill &&
         layer->Repeat().y == EFillRepeat::kNoRepeatFill)) {
      return false;
    }
    if (layer->GetBlendMode() == BlendMode::kNormal &&
        !IsSmallRepeatedTile(box, *layer)) {
      return false;
    }
  }
  return true;
}

// Replaced content, filters and blending paint colors the sampler can't
// infer from style.
bool PaintsUnknownColors(const LayoutBox& box) {
  const auto& style = box.Style();
  return box.IsLayoutImage() || box.IsVideo() || box.IsCanvas() ||
         box.IsSVGRoot() || box.IsLayoutEmbeddedContent() ||
         style.HasFilter() || style.HasBackdropFilter() || style.HasBlendMode();
}

// A background image is known only when it decorates an opaque color.
bool HasUnknownBackground(const LayoutBox& box, const Color& background) {
  return box.Style().BackgroundLayers().AnyLayerHasImage() &&
         (!background.IsOpaque() || !HasOnlyDecorativeBackgroundImages(box));
}

bool IsPinnedAtTop(const LayoutBox& box,
                   const LayoutView& layout,
                   float viewport_top) {
  const LayoutObject* ancestor = &box;
  for (size_t depth = 0;
       ancestor && ancestor != &layout && depth < kMaxPinnedAncestors;
       ++depth, ancestor = ancestor->Parent()) {
    if (ancestor->IsFixedPositioned()) {
      return true;
    }
    const auto* sticky = DynamicTo<LayoutBox>(ancestor);
    if (!sticky || !sticky->IsStickyPositioned() ||
        !sticky->StickyConstraints().TopInset() ||
        sticky->StickyPositionOffset().top <= LayoutUnit()) {
      continue;
    }
    auto visual = sticky->PhysicalBorderBoxRect();
    if (sticky->MapToVisualRectInAncestorSpace(nullptr, visual) &&
        gfx::RectF(visual).y() <= viewport_top + kEdgeTolerance) {
      return true;
    }
  }
  return false;
}

struct ProbeState {
  const LayoutView& layout;
  const gfx::Rect& viewport;
  const gfx::PointF point;
  const float minimum_height;
  const bool scrolled;
  // The layout view's background, when it is known and opaque.
  const std::optional<Color> root;
  Color foreground = Color::kTransparent;
  std::array<const LayoutBox*, kMaxQualifyingBoxes> visited{};
  size_t visited_count = 0;
  size_t hit_visits = 0;
  bool veto = false;
  bool exhausted = false;
  // Scrolled content hides the root background at this point.
  bool covered = false;

  // Scrolled content no longer sets the color, but it can still hide the root
  // background. Leave the color unknown then, rather than report a root color
  // the page doesn't show.
  ListBasedHitTestBehavior VisitScrolledContent(const LayoutBox& box) {
    Color background = ResolveBackground(box);
    if (PaintsUnknownColors(box) || HasUnknownBackground(box, background)) {
      veto = true;
      return kStopHitTesting;
    }
    if (box.BackgroundTransfersToView()) {
      return kContinueHitTesting;
    }
    background.SetAlpha(background.Alpha() * box.Style().Opacity());
    if (background.IsFullyTransparent() ||
        (root && root->Blend(background).Rgb() == root->Rgb())) {
      return kContinueHitTesting;
    }
    covered = true;
    return kStopHitTesting;
  }

  ListBasedHitTestBehavior Visit(const Node& node) {
    if (veto || exhausted || foreground.IsOpaque()) {
      return kStopHitTesting;
    }
    if (hit_visits++ == kMaxHitVisits) {
      exhausted = true;
      return kStopHitTesting;
    }

    const auto* box = DynamicTo<LayoutBox>(node.GetLayoutObject());
    if (!box || box == &layout) {
      return kContinueHitTesting;
    }
    const auto visited_end = visited.begin() + visited_count;
    if (std::find(visited.begin(), visited_end, box) != visited_end) {
      return kContinueHitTesting;
    }

    auto visual = box->PhysicalBorderBoxRect();
    if (!box->MapToVisualRectInAncestorSpace(nullptr, visual)) {
      return kContinueHitTesting;
    }
    gfx::RectF bounds(visual);
    bounds.Intersect(gfx::RectF(viewport));
    if (!bounds.Contains(point) || bounds.y() > viewport.y() + kEdgeTolerance ||
        bounds.width() * 3 < viewport.width() ||
        bounds.height() < minimum_height ||
        (bounds.x() > viewport.x() + kEdgeTolerance &&
         bounds.right() < viewport.right() - kEdgeTolerance)) {
      return kContinueHitTesting;
    }
    if (scrolled && !IsPinnedAtTop(*box, layout, viewport.y())) {
      return VisitScrolledContent(*box);
    }
    if (visited_count == visited.size()) {
      exhausted = true;
      return kStopHitTesting;
    }
    visited[visited_count++] = box;

    Color background = ResolveBackground(*box);
    if (PaintsUnknownColors(*box) || HasUnknownBackground(*box, background)) {
      veto = true;
      return kStopHitTesting;
    }
    if (box->BackgroundTransfersToView()) {
      return kContinueHitTesting;
    }

    background.SetAlpha(background.Alpha() * box->Style().Opacity());
    foreground = background.Blend(foreground);
    return foreground.IsOpaque() ? kStopHitTesting : kContinueHitTesting;
  }
};

ProbeResult Probe(LocalFrameView& view,
                  const gfx::Rect& viewport,
                  float probe_depth,
                  float minimum_height,
                  float fraction,
                  bool scrolled,
                  const std::optional<Color>& root,
                  bool root_unknown) {
  auto* layout = view.GetLayoutView();
  ProbeState state{*layout,
                   viewport,
                   gfx::PointF(viewport.x() + fraction * viewport.width(),
                               viewport.y() + probe_depth),
                   minimum_height,
                   scrolled,
                   root};

  // The uncached hit test calls the visitor synchronously. The request and
  // result are destroyed before the stack state they reference.
  const HitTestRequest request(
      HitTestRequest::kReadOnly | HitTestRequest::kAvoidCache |
          HitTestRequest::kIgnorePointerEventsNone |
          HitTestRequest::kListBased | HitTestRequest::kPenetratingList |
          HitTestRequest::kIgnoreZeroOpacityObjects,
      nullptr,
      base::BindRepeating([](ProbeState* state, const Node& node,
                             const PhysicalRect*, const gfx::QuadF*,
                             const cc::Region*) { return state->Visit(node); },
                          base::Unretained(&state)));
  const HitTestLocation location(state.point);
  HitTestResult result(request, location);
  layout->HitTestNoLifecycleUpdate(location, result);

  if (state.veto) {
    return {.veto = true};
  }
  if (state.exhausted || state.covered) {
    return {};
  }
  if (scrolled && state.visited_count == 0) {
    return {.no_candidate = true};
  }
  if (!state.foreground.IsOpaque()) {
    if (root_unknown) {
      return {.veto = true};
    }
    const Color background =
        scrolled ? ResolveBackground(*layout) : ResolveDocumentBackground(view);
    state.foreground = background.Blend(state.foreground);
  }
  return {.color = state.foreground.IsOpaque() ? state.foreground.Rgb() : 0};
}

uint32_t Sample(LocalFrameView& view) {
  auto* scrollable = view.LayoutViewport();
  if (!scrollable || !view.GetLayoutView()) {
    return 0;
  }
  auto& frame = view.GetFrame();
  auto& page = *frame.GetPage();
  const auto& visual = page.GetVisualViewport();
  const auto& chrome = page.GetChromeClient();
  const auto scrollbars = view.GetLayoutView()->ComputeScrollbars();
  const auto content_size =
      scrollable->VisibleContentRect(kExcludeScrollbars).size();
  gfx::Rect viewport(gfx::Point(scrollbars.left.ToInt(), 0), content_size);
  viewport.Intersect(view.ViewportToFrame(gfx::Rect(visual.Size())));
  const float minimum_height =
      chrome.WindowToViewportScalar(&frame, kMinimumHeightDip) / visual.Scale();
  const float probe_depth =
      chrome.WindowToViewportScalar(&frame, kProbeDepthDip) / visual.Scale();
  if (viewport.width() < 8 || viewport.height() < minimum_height) {
    return 0;
  }

  // The layout view holds the propagated document background. Leave it
  // unknown when translucent instead of blending it over the base color.
  const Color root_background = ResolveBackground(*view.GetLayoutView());
  const bool root_unknown =
      HasUnknownBackground(*view.GetLayoutView(), root_background);
  std::optional<Color> root;
  if (!root_unknown && root_background.IsOpaque()) {
    root = root_background;
  }

  std::array<uint32_t, kProbeFractions.size()> colors{};
  // The layout viewport tracks page scrolling independently of pinch zoom.
  const bool scrolled = scrollable->GetScrollOffset().y() > 0;
  bool only_root = scrolled;
  for (size_t i = 0; i < colors.size(); ++i) {
    const auto result = Probe(view, viewport, probe_depth, minimum_height,
                              kProbeFractions[i], scrolled, root, root_unknown);
    if (result.veto) {
      return 0;
    }
    colors[i] = result.color;
    only_root &= result.no_candidate;
  }
  if (only_root) {
    return root ? root->Rgb() : 0;
  }

  size_t best_count = 1;
  uint32_t best = 0;
  bool tied = false;
  for (uint32_t color : colors) {
    if (!color) {
      continue;
    }
    const size_t count = std::count(colors.begin(), colors.end(), color);
    if (count > best_count) {
      best = color;
      best_count = count;
      tied = false;
    } else if (count == best_count && color != best) {
      tied = true;
    }
  }
  return tied ? 0 : best;
}

class ScrollListener final : public NativeEventListener {
 public:
  explicit ScrollListener(base::RepeatingClosure notify)
      : notify_(std::move(notify)) {}

  void Invoke(ExecutionContext*, Event*) override { notify_.Run(); }

 private:
  base::RepeatingClosure notify_;
};

class TopEdgeColorSampler final
    : public GarbageCollected<TopEdgeColorSampler>,
      public Supplement<Document>,
      public LocalFrameView::LifecycleNotificationObserver,
      public PageVisibilityObserver,
      public krypton::mojom::blink::TopEdgeColorSampler {
 public:
  static constexpr char kSupplementName[] = "KryptonTopEdgeColorSampler";

  explicit TopEdgeColorSampler(Document& document)
      : Supplement(document),
        PageVisibilityObserver(nullptr),
        receiver_(this, document.GetExecutionContext()),
        client_(document.GetExecutionContext()),
        timer_(document.GetFrame()->GetTaskRunner(TaskType::kInternalDefault),
               this,
               &TopEdgeColorSampler::SampleAfterDelay) {}

  static void Bind(LocalFrame* frame,
                   mojo::PendingAssociatedReceiver<
                       krypton::mojom::blink::TopEdgeColorSampler> receiver) {
    if (!frame || !frame->IsOutermostMainFrame() || !frame->GetDocument() ||
        !frame->GetDocument()->IsActive() || !frame->View()) {
      return;
    }
    auto& document = *frame->GetDocument();
    if (auto* previous =
            Supplement<Document>::From<TopEdgeColorSampler>(document)) {
      previous->Stop();
    }
    auto* sampler = MakeGarbageCollected<TopEdgeColorSampler>(document);
    Supplement<Document>::ProvideTo(document, sampler);
    sampler->receiver_.Bind(std::move(receiver),
                            frame->GetTaskRunner(TaskType::kInternalDefault));
    sampler->receiver_.set_disconnect_handler(
        BindOnce(&TopEdgeColorSampler::Stop, WrapWeakPersistent(sampler)));
  }

  void Subscribe(
      mojo::PendingAssociatedRemote<krypton::mojom::blink::TopEdgeColorClient>
          client) override {
    auto* frame = GetSupplementable()->GetFrame();
    if (client_.is_bound() || !frame || !frame->View()) {
      return;
    }
    client_.Bind(std::move(client),
                 frame->GetTaskRunner(TaskType::kInternalDefault));
    client_.set_disconnect_handler(
        BindOnce(&TopEdgeColorSampler::Stop, WrapWeakPersistent(this)));
    view_ = frame->View();
    view_->RegisterForLifecycleNotifications(this);
    SetPage(frame->GetPage());
    scroll_listener_ = MakeGarbageCollected<ScrollListener>(BindRepeating(
        &TopEdgeColorSampler::OnScroll, WrapWeakPersistent(this)));
    GetSupplementable()->addEventListener(event_type_names::kScroll,
                                          scroll_listener_.Get(), true);
    if (auto* window = frame->DomWindow()) {
      visual_viewport_ = window->visualViewport();
    }
    if (visual_viewport_) {
      visual_viewport_->addEventListener(event_type_names::kScroll,
                                         scroll_listener_.Get(), false);
      visual_viewport_->addEventListener(event_type_names::kResize,
                                         scroll_listener_.Get(), false);
    }
    MaybeSchedule();
  }

  void Trace(Visitor* visitor) const override {
    Supplement<Document>::Trace(visitor);
    LifecycleNotificationObserver::Trace(visitor);
    PageVisibilityObserver::Trace(visitor);
    visitor->Trace(view_);
    visitor->Trace(scroll_listener_);
    visitor->Trace(visual_viewport_);
    visitor->Trace(receiver_);
    visitor->Trace(client_);
    visitor->Trace(timer_);
  }

 private:
  void DidFinishLayout() override { ++layout_version_; }

  void DidFinishPostLifecycleSteps(const LocalFrameView& view) override {
    if (view_ == &view) {
      MaybeSchedule();
    }
  }

  void PageVisibilityChanged() override {
    if (GetSupplementable()->IsPageVisible()) {
      sampled_state_.reset();
      interval_ = kSampleDelay;
      MaybeSchedule();
    } else {
      timer_.Stop();
    }
  }

  void WillDisposeView() override { Stop(); }

  void OnScroll() {
    ++scroll_version_;
    unchanged_passes_ = 0;
    // Replace a backoff deadline, but leave an already responsive timer
    // alone so continuous scrolling cannot postpone its trailing sample.
    if (interval_ != kSampleDelay) {
      interval_ = kSampleDelay;
      timer_.Stop();
    }
    MaybeSchedule();
  }

  void Stop() {
    timer_.Stop();
    SetPage(nullptr);
    auto* document = GetSupplementable();
    if (scroll_listener_) {
      document->removeEventListener(event_type_names::kScroll,
                                    scroll_listener_.Get(), true);
    }
    if (visual_viewport_) {
      visual_viewport_->removeEventListener(event_type_names::kScroll,
                                            scroll_listener_.Get(), false);
      visual_viewport_->removeEventListener(event_type_names::kResize,
                                            scroll_listener_.Get(), false);
      visual_viewport_.Clear();
    }
    scroll_listener_.Clear();
    if (view_) {
      view_->UnregisterFromLifecycleNotifications(this);
      view_.Clear();
    }
    client_.reset();
    receiver_.reset();
    if (Supplement<Document>::From<TopEdgeColorSampler>(*document) == this) {
      document->RemoveSupplement<TopEdgeColorSampler>();
    }
  }

  SampleState State() const {
    const auto* document = GetSupplementable();
    return {document->DomTreeVersion(), document->StyleVersion(),
            layout_version_, scroll_version_};
  }

  void MaybeSchedule() {
    const auto* document = GetSupplementable();
    if (!view_ || timer_.IsActive() || !document->IsPageVisible() ||
        sampled_state_ == State()) {
      return;
    }
    if (!sampled_state_ &&
        document->Lifecycle().GetState() != DocumentLifecycle::kPaintClean) {
      return;
    }
    timer_.StartOneShot(sampled_state_ ? interval_ : base::TimeDelta(),
                        FROM_HERE);
  }

  void SampleAfterDelay(TimerBase*) {
    const auto* document = GetSupplementable();
    if (!view_ || !client_.is_bound() || !document->IsActive() ||
        !document->IsPageVisible() || !GetPage() ||
        document->Lifecycle().GetState() != DocumentLifecycle::kPaintClean) {
      return;
    }
    const auto state = State();
    if (sampled_state_ == state) {
      return;
    }
    sampled_state_ = state;
    const uint32_t color = Sample(*view_);
    if (last_color_ != color) {
      last_color_ = color;
      unchanged_passes_ = 0;
      interval_ = kSampleDelay;
      client_->OnColorChanged(color);
    } else if (++unchanged_passes_ == kUnchangedPassesBeforeBackoff) {
      unchanged_passes_ = 0;
      interval_ = std::min(interval_ * 2, kMaxSampleDelay);
    }
  }

  Member<LocalFrameView> view_;
  Member<ScrollListener> scroll_listener_;
  Member<DOMVisualViewport> visual_viewport_;
  HeapMojoAssociatedReceiver<krypton::mojom::blink::TopEdgeColorSampler,
                             TopEdgeColorSampler>
      receiver_;
  HeapMojoAssociatedRemote<krypton::mojom::blink::TopEdgeColorClient> client_;
  HeapTaskRunnerTimer<TopEdgeColorSampler> timer_;
  uint64_t layout_version_ = 0;
  uint64_t scroll_version_ = 0;
  int unchanged_passes_ = 0;
  base::TimeDelta interval_ = kSampleDelay;
  std::optional<SampleState> sampled_state_;
  std::optional<uint32_t> last_color_;
};

}  // namespace

void RegisterKryptonTopEdgeColorSampler(LocalFrame& frame) {
  if (frame.IsOutermostMainFrame()) {
    frame.GetInterfaceRegistry()->AddAssociatedInterface(
        BindRepeating(&TopEdgeColorSampler::Bind, WrapWeakPersistent(&frame)));
  }
}

}  // namespace blink
