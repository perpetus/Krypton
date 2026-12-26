// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.
#include "chrome/browser/ui/krypton_ui/site_permissions.h"

#include <algorithm>
#include <utility>
#include <variant>
#include <vector>

#include "base/functional/bind.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/chrome_pages.h"
#include "chrome/browser/ui/krypton_ui/browser_adapter.h"
#include "chrome/browser/ui/krypton_ui/native_location_bar.h"
#include "chrome/browser/ui/krypton_ui/window_session.h"
#include "chrome/browser/ui/singleton_tabs.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/common/webui_url_constants.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "components/permissions/permission_request.h"
#include "components/permissions/permission_uma_constants.h"
#include "components/permissions/permission_util.h"
#include "components/permissions/request_type.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace krypton_ui {
namespace {
KrStr Borrow(const std::string& value) {
  return {value.data(), value.size()};
}
uint32_t Kind(ContentSettingsType type) {
  switch (type) {
    case ContentSettingsType::GEOLOCATION:
    case ContentSettingsType::GEOLOCATION_WITH_OPTIONS:
      return KR_PERMISSION_LOCATION;
    case ContentSettingsType::MEDIASTREAM_CAMERA:
      return KR_PERMISSION_CAMERA;
    case ContentSettingsType::MEDIASTREAM_MIC:
      return KR_PERMISSION_MICROPHONE;
    case ContentSettingsType::NOTIFICATIONS:
      return KR_PERMISSION_NOTIFICATIONS;
    case ContentSettingsType::CLIPBOARD_READ_WRITE:
      return KR_PERMISSION_CLIPBOARD;
    case ContentSettingsType::POPUPS:
      return KR_PERMISSION_POPUPS;
    case ContentSettingsType::SOUND:
      return KR_PERMISSION_SOUND;
    case ContentSettingsType::AUTOMATIC_DOWNLOADS:
      return KR_PERMISSION_AUTOMATIC_DOWNLOADS;
    case ContentSettingsType::USB_GUARD:
      return KR_PERMISSION_USB;
    case ContentSettingsType::BLUETOOTH_GUARD:
      return KR_PERMISSION_BLUETOOTH;
    case ContentSettingsType::SERIAL_GUARD:
      return KR_PERMISSION_SERIAL;
    default:
      return KR_PERMISSION_OTHER;
  }
}

class NativePermissionPrompt final : public permissions::PermissionPrompt {
 public:
  NativePermissionPrompt(base::WeakPtr<SitePermissions> owner, uint64_t request)
      : owner_(std::move(owner)), request_(request) {}
  ~NativePermissionPrompt() override {
    if (owner_) {
      owner_->DismissPrompt(request_);
    }
  }
  bool UpdateAnchor() override { return false; }
  TabSwitchingBehavior GetTabSwitchingBehavior() override {
    return kDestroyPromptButKeepRequestPending;
  }
  permissions::PermissionPromptDisposition GetPromptDisposition()
      const override {
    return permissions::PermissionPromptDisposition::ANCHORED_BUBBLE;
  }
  bool IsAskPrompt() const override { return true; }
  std::optional<gfx::Rect> GetViewBoundsInScreen() const override {
    return std::nullopt;
  }
  std::vector<permissions::ElementAnchoredBubbleVariant> GetPromptVariants()
      const override {
    return {};
  }
  std::optional<permissions::feature_params::PermissionElementPromptPosition>
  GetPromptPosition() const override {
    return std::nullopt;
  }

 private:
  base::WeakPtr<SitePermissions> owner_;
  const uint64_t request_;
};
}  // namespace

SitePermissions::SitePermissions(BrowserWindowInterface& browser,
                                 WindowSession& session)
    : browser_(browser), session_(session) {}
SitePermissions::~SitePermissions() {
  DismissPrompt(prompt_);
}
void SitePermissions::OpenSettings(std::string origin) {
  std::ignore = session_->Defer(
      base::BindOnce(&SitePermissions::ApplyOpenSettings,
                     weak_factory_.GetWeakPtr(), std::move(origin)));
}
void SitePermissions::ApplyOpenSettings(std::string origin) {
  // An interface that opened a window of its own for this closes it.
  if (const auto* api = session_->api();
      api && KR_HAS_SLOT(api, KrShellUI, dismiss_site_permissions) &&
      api->dismiss_site_permissions) {
    api->dismiss_site_permissions(api->self);
  }
  if (const GURL url(origin); url.is_valid()) {
    chrome::ShowSiteSettings(&*browser_, url);
    return;
  }
  // Unlike ShowSiteSettings, this brings the window forward: the request comes
  // from the native Settings window.
  ShowSingletonTab(&*browser_,
                   chrome::GetSettingsUrl(chrome::kContentSettingsSubPage));
}

std::unique_ptr<permissions::PermissionPrompt> SitePermissions::CreatePrompt(
    content::WebContents* contents,
    permissions::PermissionPrompt::Delegate* delegate) {
  const auto* api = session_->api();
  if (!api || !delegate || delegate->Requests().empty() ||
      browser_->GetTabStripModel()->GetActiveWebContents() != contents ||
      delegate->ShouldCurrentRequestUseQuietUI() ||
      std::ranges::any_of(delegate->Requests(), [](const auto& request) {
        return request->IsEmbeddedPermissionElementInitiated();
      })) {
    return nullptr;
  }
  const auto& pending = delegate->Requests();
  if (pending.size() == 1 &&
      pending.front()->request_type() ==
          permissions::RequestType::kGeolocation &&
      delegate->GetGeolocationPromptType().has_value()) {
    return nullptr;
  }
  std::vector<std::string> labels;
  std::vector<KrPermissionRequest> requests;
  labels.reserve(delegate->Requests().size());
  requests.reserve(delegate->Requests().size());
  bool once = true;
  for (const auto& request : delegate->Requests()) {
    labels.push_back(base::UTF16ToUTF8(request->GetMessageTextFragment()));
    requests.push_back({sizeof(KrPermissionRequest),
                        Kind(request->GetContentSettingsType()),
                        Borrow(labels.back())});
    once &= permissions::PermissionUtil::DoesSupportTemporaryGrants(
        request->GetContentSettingsType());
  }
  DismissPrompt(prompt_);
  const auto request = ++next_prompt_;
  const auto origin =
      url::Origin::Create(delegate->GetRequestingOrigin()).Serialize();
  const auto embedding =
      url::Origin::Create(delegate->GetEmbeddingOrigin()).Serialize();
  KrRect anchor{};
  if (auto* view = BrowserView::GetBrowserViewForBrowser(&*browser_);
      view && view->krypton_ui()) {
    auto bounds = view->krypton_ui()->location_bar().Bounds();
    if (bounds.IsEmpty()) {
      bounds = views::View::ConvertRectFromScreen(
          view, contents->GetContainerBounds());
      bounds.set_height(0);
    }
    anchor = {static_cast<float>(bounds.x()), static_cast<float>(bounds.y()),
              static_cast<float>(bounds.width()),
              static_cast<float>(bounds.height())};
  }
  const KrPermissionPrompt value{sizeof(value),
                                 request,
                                 Borrow(origin),
                                 Borrow(embedding),
                                 {},
                                 requests.data(),
                                 requests.size(),
                                 sizeof(KrPermissionRequest),
                                 anchor,
                                 once,
                                 true};
  prompt_ = request;
  prompt_allow_once_ = once;
  prompt_delegate_ = delegate->GetWeakPtr();
  prompt_contents_ = contents->GetWeakPtr();
  if (api->show_permission_prompt(api->self, &value) != KR_OK) {
    DismissPrompt(request);
    return nullptr;
  }
  delegate->SetPromptShown();
  return std::make_unique<NativePermissionPrompt>(weak_factory_.GetWeakPtr(),
                                                  request);
}
void SitePermissions::DismissPrompt(uint64_t request) {
  if (!request || request != prompt_) {
    return;
  }
  prompt_ = 0;
  prompt_delegate_.reset();
  prompt_contents_.reset();
  if (const auto* api = session_->api()) {
    api->dismiss_permission_prompt(api->self, request);
  }
}
void SitePermissions::Respond(uint64_t request, uint32_t decision) {
  if (request == prompt_ && decision <= KR_PERMISSION_DISMISS) {
    std::ignore = session_->Defer(
        base::BindOnce(&SitePermissions::ApplyResponse,
                       weak_factory_.GetWeakPtr(), request, decision));
  }
}
void SitePermissions::ApplyResponse(uint64_t request, uint32_t decision) {
  if (request != prompt_ || !prompt_delegate_ || !prompt_contents_ ||
      browser_->GetTabStripModel()->GetActiveWebContents() !=
          prompt_contents_.get()) {
    return;
  }
  if (decision == KR_PERMISSION_ALLOW_ONCE && !prompt_allow_once_) {
    return;
  }
  auto delegate = prompt_delegate_;
  DismissPrompt(request);
  if (!delegate) {
    return;
  }
  delegate->SetDecisionTime();
  switch (decision) {
    case KR_PERMISSION_ALLOW_ONCE:
      delegate->AcceptThisTime(std::monostate{});
      break;
    case KR_PERMISSION_ALLOW_ALWAYS:
      delegate->Accept(std::monostate{});
      break;
    case KR_PERMISSION_DENY:
      delegate->Deny(std::monostate{});
      break;
    case KR_PERMISSION_DISMISS:
      delegate->Dismiss(std::monostate{});
      break;
  }
}
std::unique_ptr<permissions::PermissionPrompt> CreatePermissionPrompt(
    content::WebContents* contents,
    permissions::PermissionPrompt::Delegate* delegate) {
  auto* tab = tabs::TabInterface::MaybeGetFromContents(contents);
  auto* view = tab ? BrowserView::GetBrowserViewForBrowser(
                         tab->GetBrowserWindowInterface())
                   : nullptr;
  auto* adapter = view ? view->krypton_ui() : nullptr;
  return adapter && adapter->site_permissions()
             ? adapter->site_permissions()->CreatePrompt(contents, delegate)
             : nullptr;
}
}  // namespace krypton_ui
