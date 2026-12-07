// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/top_edge_color.h"

#include <utility>

#include "base/functional/callback.h"
#include "base/supports_user_data.h"
#include "components/security_interstitials/content/security_interstitial_tab_helper.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/weak_document_ptr.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/common/page_type.h"
#include "krypton_ui/abi.h"
#include "mojo/public/cpp/bindings/associated_receiver.h"
#include "mojo/public/cpp/bindings/associated_remote.h"
#include "third_party/blink/public/common/associated_interfaces/associated_interface_provider.h"
#include "third_party/blink/public/mojom/krypton_top_edge/top_edge_color.mojom.h"

namespace krypton_ui {
namespace {

constexpr char kTopEdgeColorKey[] = "krypton_ui.top_edge_color";

bool IsOpaqueColor(uint32_t color) {
  return (color >> 24) == 0xff;
}

struct CachedColor final : base::SupportsUserData::Data {
  CachedColor(content::WeakDocumentPtr document, uint32_t color)
      : document(std::move(document)), color(color) {}

  content::WeakDocumentPtr document;
  uint32_t color;
};

// An attachment owns the observer. Only the last renderer sample is carried
// by the contents so tab moves can publish it with the new attachment's ID.
class TopEdgeColorObserver final : public TopEdgeColor,
                                   public content::WebContentsObserver,
                                   public krypton::mojom::TopEdgeColorClient {
 public:
  TopEdgeColorObserver(content::WebContents& contents,
                       base::RepeatingCallback<void(uint32_t)> publish)
      : content::WebContentsObserver(&contents), publish_(std::move(publish)) {
    Refresh();
  }

 private:
  bool CanPublish() const {
    if (!web_contents() || web_contents()->IsBeingDestroyed() ||
        web_contents()->GetBrowserContext()->IsOffTheRecord() ||
        !web_contents()->GetLastCommittedURL().SchemeIs("https")) {
      return false;
    }
    const auto* entry = web_contents()->GetController().GetLastCommittedEntry();
    auto* frame = web_contents()->GetPrimaryMainFrame();
    const auto* interstitial =
        security_interstitials::SecurityInterstitialTabHelper::FromWebContents(
            web_contents());
    return entry && entry->GetPageType() != content::PAGE_TYPE_ERROR && frame &&
           frame->IsRenderFrameLive() && !frame->IsErrorDocument() &&
           (!interstitial || !interstitial->IsDisplayingInterstitial());
  }

  void Refresh() {
    if (!CanPublish()) {
      StopSampling();
      if (web_contents()) {
        ClearCache(*web_contents());
      }
      Publish(0);
      return;
    }
    auto* frame = web_contents()->GetPrimaryMainFrame();
    auto* cached = static_cast<CachedColor*>(
        web_contents()->GetUserData(kTopEdgeColorKey));
    if (cached && cached->document.AsRenderFrameHostIfValid() != frame) {
      ClearCache(*web_contents());
      cached = nullptr;
    }
    if (web_contents()->GetVisibility() != content::Visibility::VISIBLE) {
      StopSampling();
      if (cached) {
        Publish(cached->color);
      }
      return;
    }
    Publish(cached ? cached->color : 0);
    if (!sampler_.is_bound() || !sampler_.is_connected()) {
      StopSampling();
      frame->GetRemoteAssociatedInterfaces()->GetInterface(&sampler_);
      sampler_->Subscribe(receiver_.BindNewEndpointAndPassRemote());
    }
  }

  void StopSampling() {
    receiver_.reset();
    sampler_.reset();
  }

  void Publish(uint32_t color) {
    if (std::exchange(published_, color) != color) {
      publish_.Run(color);
    }
  }

  void OnColorChanged(uint32_t color) override {
    if (!CanPublish() ||
        web_contents()->GetVisibility() != content::Visibility::VISIBLE) {
      Refresh();
      return;
    }
    const uint32_t sample = IsOpaqueColor(color) ? color : 0;
    // Retain the result with its document for tab moves and visibility changes.
    web_contents()->SetUserData(
        kTopEdgeColorKey,
        std::make_unique<CachedColor>(
            web_contents()->GetPrimaryMainFrame()->GetWeakDocumentPtr(),
            sample));
    Publish(sample);
  }

  void ResetPage() {
    StopSampling();
    ClearCache(*web_contents());
    Publish(0);
  }

  void DidFinishNavigation(content::NavigationHandle* navigation) override {
    if (navigation->IsInPrimaryMainFrame() && navigation->HasCommitted() &&
        !navigation->IsSameDocument()) {
      ResetPage();
      Refresh();
    }
  }

  void OnVisibilityChanged(content::Visibility) override { Refresh(); }
  void DidChangeVisibleSecurityState() override { Refresh(); }

  void PrimaryMainFrameRenderProcessGone(base::TerminationStatus) override {
    ResetPage();
  }

  void RenderFrameCreated(content::RenderFrameHost* frame) override {
    if (frame == web_contents()->GetPrimaryMainFrame()) {
      Refresh();
    }
  }

  void WebContentsDestroyed() override { ResetPage(); }

  base::RepeatingCallback<void(uint32_t)> publish_;
  uint32_t published_ = 0;
  mojo::AssociatedRemote<krypton::mojom::TopEdgeColorSampler> sampler_;
  mojo::AssociatedReceiver<krypton::mojom::TopEdgeColorClient> receiver_{this};
};

}  // namespace

bool ShouldSampleTopEdgeColor(uint32_t flags) {
  if (!(flags & KR_LAYOUT_SEAMLESS_TOOLBAR)) {
    return false;
  }
  const bool compact = flags & KR_LAYOUT_COMPACT_MODE;
  // Dynamic takes precedence when multiple horizontal style bits are present.
  if (flags & KR_LAYOUT_TABS_DYNAMIC) {
    return false;
  }
  if (flags & (KR_LAYOUT_TABS_CLASSIC | KR_LAYOUT_TABS_COMPACT)) {
    return !compact;
  }
  const bool collapsed =
      flags & (KR_LAYOUT_TOOLBAR_COLLAPSED | KR_LAYOUT_SIDEBAR_ICON_ONLY);
  const bool single = !collapsed && (flags & KR_LAYOUT_TOOLBAR_SINGLE);
  return !single && (!compact || !(flags & KR_LAYOUT_COMPACT_HIDE_TOOLBAR));
}

std::unique_ptr<TopEdgeColor> TopEdgeColor::Observe(
    content::WebContents& contents,
    base::RepeatingCallback<void(uint32_t)> publish) {
  return std::make_unique<TopEdgeColorObserver>(contents, std::move(publish));
}

void TopEdgeColor::ClearCache(content::WebContents& contents) {
  contents.RemoveUserData(kTopEdgeColorKey);
}

}  // namespace krypton_ui
