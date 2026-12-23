// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.
#include "chrome/browser/ui/krypton_ui/browser_inbox.h"

#include <algorithm>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "base/feature_list.h"
#include "base/functional/bind.h"
#include "base/strings/string_number_conversions.h"
#include "brave/components/containers/content/browser/storage_partition_utils.h"
#include "brave/components/containers/core/common/features.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/krypton_ui/browser_adapter.h"
#include "chrome/browser/ui/krypton_ui/inbox_feed.h"
#include "chrome/browser/ui/krypton_ui/inbox_prefs.h"
#include "chrome/browser/ui/krypton_ui/quick_window.h"
#include "chrome/browser/ui/krypton_ui/workspace_session.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/web_contents.h"
#include "krypton_ui/abi.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"

namespace krypton_ui {
namespace {

constexpr char kProvider[] = "Gmail";
constexpr size_t kMaxArgumentBytes = 256;

KrStr Borrow(std::string_view text) {
  return {text.data(), text.size()};
}

bool SupportsInboxes(const KrShellUI* api) {
  return api && KR_HAS_SLOT(api, KrShellUI, set_inbox_preview) &&
         api->set_tab_inbox && api->set_inbox_preview;
}

std::string ContainerFor(content::WebContents* contents) {
  return base::FeatureList::IsEnabled(containers::features::kContainers)
             ? containers::GetContainerIdForWebContents(contents)
             : std::string();
}

bool HasMessage(const InboxPreviews::View& view, std::string_view id) {
  return view.feed && IsInboxMessageId(id) &&
         std::ranges::contains(view.feed->messages, id, &InboxMessage::id);
}

// Empty for a message that is not in the current result.
GURL PageFor(const InboxPreviews::View& view,
             uint32_t command,
             const std::string& argument) {
  if (command == KR_INBOX_COMMAND_COMPOSE) {
    return InboxComposeUrl(view.slot);
  }
  if (command == KR_INBOX_COMMAND_OPEN_INBOX || argument.empty()) {
    return InboxPageUrl(view.slot);
  }
  return HasMessage(view, argument) ? InboxMessageUrl(view.slot, argument)
                                    : GURL();
}

}  // namespace

std::unique_ptr<BrowserInbox> BrowserInbox::Create(BrowserAdapter& owner) {
  auto& browser = *owner.browser_;
  return browser.GetType() == BrowserWindowInterface::Type::TYPE_NORMAL &&
                 browser.GetProfile()->IsRegularProfile() &&
                 !IsQuickWindow(browser) &&
                 SupportsInboxes(owner.session_.api())
             ? std::make_unique<BrowserInbox>(owner)
             : nullptr;
}

void BrowserInbox::Bind(KrBrowser& host) {
  host.request_inbox_preview = [](void* self, uint32_t request,
                                  KrTabId tab) noexcept {
    auto& inbox = static_cast<BrowserAdapter*>(self)->inbox_;
    return inbox ? inbox->RequestPreview(request, tab) : KR_ERR_UNSUPPORTED;
  };
  host.cancel_inbox_preview = [](void* self, uint32_t request) noexcept {
    if (auto& inbox = static_cast<BrowserAdapter*>(self)->inbox_) {
      inbox->CancelPreview(request);
    }
  };
  host.run_inbox_command = [](void* self, KrTabId tab, uint32_t command,
                              KrStr argument) noexcept {
    auto& inbox = static_cast<BrowserAdapter*>(self)->inbox_;
    return inbox ? inbox->Command(tab, command, argument) : KR_ERR_UNSUPPORTED;
  };
}

BrowserInbox::BrowserInbox(BrowserAdapter& owner) : owner_(owner) {}

BrowserInbox::~BrowserInbox() {
  if (service_) {
    service_->RemoveClient(*this);
  }
}

std::optional<InboxKey> BrowserInbox::KeyFor(tabs::TabInterface& tab) const {
  auto* contents = tab.GetContents();
  if (!tab.IsPinned() && !EssentialForTab(contents)) {
    return std::nullopt;
  }
  GURL url = contents->GetVisibleURL();
  if (!IsInboxUrl(url)) {
    // The tab went to another site, but still stands for its pinned page.
    url = GURL(PinnedHomeForTab(contents));
    if (!IsInboxUrl(url)) {
      return std::nullopt;
    }
  }
  return InboxKey{ContainerFor(contents), InboxScope(url)};
}

bool BrowserInbox::Offered() const {
  return InboxPreviewsOffered(*owner_->browser_->GetProfile()->GetPrefs());
}

void BrowserInbox::TabPublished(tabs::TabInterface& tab) {
  const auto id = BrowserAdapter::Identity(tab);
  auto key = KeyFor(tab);
  const auto found = tabs_.find(id);
  if (found == tabs_.end() ? !key : key && *key == found->second.key) {
    return;
  }
  if (!key) {
    if (found->second.flags) {
      const auto* api = owner_->session_.api();
      const KrInboxTab none{sizeof(none), 0, 0};
      if (SupportsInboxes(api)) {
        std::ignore = api->set_tab_inbox(api->self, id, &none);
      }
    }
    TabRemoved(id);
    return;
  }
  if (!service_) {
    service_ = &InboxPreviews::Get(*owner_->browser_->GetProfile());
    service_->AddClient(*this);
  }
  auto& state = tabs_[id];
  state.key = std::move(*key);
  Publish(id, state);
  service_->InboxesChanged();
  if (preview_tab_ == id) {
    service_->Refresh(state.key, /*force=*/false);
    SendPreview();
  }
}

void BrowserInbox::TabRemoved(KrTabId tab) {
  if (!tabs_.erase(tab)) {
    return;
  }
  if (preview_tab_ == tab) {
    StopPreview();
  }
  service_->InboxesChanged();
}

void BrowserInbox::WindowStateChanged() {
  if (!tabs_.empty()) {
    service_->WindowVisibilityChecked(IsInboxWindowVisible());
  }
}

void BrowserInbox::OnInboxesChanged() {
  for (auto& [id, tab] : tabs_) {
    Publish(id, tab);
  }
  SendPreview();
}

bool BrowserInbox::IsInboxWindowVisible() const {
  // A window can show another profile's Space instead of this one.
  const auto* widget = owner_->FrameWidget();
  return owner_->GetLiveWindow() && owner_->presented_ && widget &&
         widget->IsVisible() && !widget->IsMinimized();
}

void BrowserInbox::CollectInboxes(std::set<InboxKey>& inboxes) const {
  for (const auto& [id, tab] : tabs_) {
    inboxes.insert(tab.key);
  }
}

void BrowserInbox::Publish(KrTabId id, Tab& tab) {
  const auto* api = owner_->session_.api();
  if (!SupportsInboxes(api)) {
    return;
  }
  KrInboxTab value{sizeof(value), 0, 0};
  if (Offered()) {
    value.flags = KR_INBOX_TAB_AVAILABLE;
    if (service_->active()) {
      value.flags |= KR_INBOX_TAB_ENABLED;
      const auto view = service_->GetView(tab.key);
      value.unread_count = view.feed ? view.feed->unread_count : 0;
    }
  }
  if (value.flags == tab.flags && value.unread_count == tab.unread) {
    return;
  }
  tab.flags = value.flags;
  tab.unread = value.unread_count;
  std::ignore = api->set_tab_inbox(api->self, id, &value);
}

KrResult BrowserInbox::RequestPreview(uint32_t request, KrTabId tab) {
  if (!request) {
    return KR_ERR_INVALID_ARGUMENT;
  }
  if (!tabs_.contains(tab) || !Offered()) {
    return KR_ERR_UNSUPPORTED;
  }
  return owner_->session_.Defer(base::BindOnce(&BrowserInbox::StartPreview,
                                               weak_factory_.GetWeakPtr(),
                                               request, tab))
             ? KR_OK
             : KR_ERR_PLATFORM;
}

void BrowserInbox::CancelPreview(uint32_t request) {
  std::ignore = owner_->session_.Defer(base::BindOnce(
      [](base::WeakPtr<BrowserInbox> self, uint32_t request) {
        if (self && self->preview_request_ == request) {
          self->StopPreview();
        }
      },
      weak_factory_.GetWeakPtr(), request));
}

void BrowserInbox::StopPreview() {
  preview_request_ = 0;
  preview_tab_ = 0;
}

void BrowserInbox::StartPreview(uint32_t request, KrTabId tab) {
  StopPreview();
  const auto found = tabs_.find(tab);
  if (found == tabs_.end() || !owner_->GetLiveWindow() ||
      !owner_->presented_) {
    return;
  }
  preview_request_ = request;
  preview_tab_ = tab;
  // Does nothing until the user has accepted the offer.
  service_->Refresh(found->second.key, /*force=*/false);
  SendPreview();
}

void BrowserInbox::SendPreview() {
  const auto* api = owner_->session_.api();
  const auto found = tabs_.find(preview_tab_);
  if (!preview_request_ || found == tabs_.end() || !SupportsInboxes(api)) {
    return;
  }
  if (!Offered()) {
    StopPreview();
    return;
  }
  const auto view = service_->GetView(found->second.key);
  std::vector<KrInboxMessage> messages;
  if (view.feed) {
    messages.reserve(view.feed->messages.size());
    for (const auto& message : view.feed->messages) {
      messages.push_back({sizeof(KrInboxMessage), Borrow(message.id),
                          Borrow(message.sender), Borrow(message.subject),
                          Borrow(message.snippet), message.time_ms});
    }
  }
  std::vector<std::string> ids;
  std::vector<KrInboxAccount> accounts;
  if (view.accounts) {
    ids.reserve(view.accounts->size());  // The records borrow these.
    for (const auto& account : *view.accounts) {
      if (!account.email.empty()) {
        ids.push_back(base::NumberToString(account.slot));
        accounts.push_back({sizeof(KrInboxAccount), Borrow(ids.back()),
                            Borrow(account.email), account.slot == view.slot});
      }
    }
  }
  const KrInboxPreview preview{
      sizeof(preview),
      preview_tab_,
      view.status,
      Borrow(kProvider),
      view.updated.is_null() ? 0 : view.updated.InMillisecondsSinceUnixEpoch(),
      messages.data(),
      messages.size(),
      sizeof(KrInboxMessage),
      accounts.data(),
      accounts.size(),
      sizeof(KrInboxAccount)};
  std::ignore = api->set_inbox_preview(api->self, preview_request_, &preview);
}

KrResult BrowserInbox::Command(KrTabId tab, uint32_t command, KrStr argument) {
  if (command > KR_INBOX_COMMAND_USE_ACCOUNT ||
      (argument.size && !argument.data) || argument.size > kMaxArgumentBytes) {
    return KR_ERR_INVALID_ARGUMENT;
  }
  const auto found = tabs_.find(tab);
  if (found == tabs_.end() || !Offered()) {
    return KR_ERR_UNSUPPORTED;
  }
  std::string text;
  if (argument.data) {
    text.assign(argument.data, argument.size);
  }
  if (command == KR_INBOX_COMMAND_OPEN_MESSAGE && !text.empty() &&
      !HasMessage(service_->GetView(found->second.key), text)) {
    return KR_ERR_INVALID_ARGUMENT;
  }
  return owner_->session_.Defer(base::BindOnce(
             &BrowserInbox::RunCommand, weak_factory_.GetWeakPtr(), tab,
             command, std::move(text)))
             ? KR_OK
             : KR_ERR_PLATFORM;
}

void BrowserInbox::RunCommand(KrTabId id,
                              uint32_t command,
                              const std::string& argument) {
  const auto found = tabs_.find(id);
  // Once turned off, only Settings can turn previews on again.
  if (found == tabs_.end() || !owner_->GetLiveWindow() || !Offered()) {
    return;
  }
  const InboxKey key = found->second.key;
  auto& prefs = *owner_->browser_->GetProfile()->GetPrefs();
  switch (command) {
    case KR_INBOX_COMMAND_ENABLE:
      SetInboxPreviewsActive(prefs, true);
      service_->Refresh(key, /*force=*/true);
      break;
    case KR_INBOX_COMMAND_DISABLE:
      SetInboxPreviewsActive(prefs, false);
      break;
    case KR_INBOX_COMMAND_REFRESH:
      service_->Refresh(key, /*force=*/true);
      break;
    case KR_INBOX_COMMAND_OPEN_INBOX:
    case KR_INBOX_COMMAND_COMPOSE:
    case KR_INBOX_COMMAND_OPEN_MESSAGE:
      if (const auto url = PageFor(service_->GetView(key), command, argument);
          url.is_valid()) {
        Open(id, url);
      }
      break;
    case KR_INBOX_COMMAND_USE_ACCOUNT:
      if (int slot = 0; base::StringToInt(argument, &slot)) {
        std::ignore = service_->UseAccount(key, slot);
      }
      break;
  }
}

void BrowserInbox::Open(KrTabId id, const GURL& url) {
  auto* tab = owner_->FindTab(id);
  if (!tab) {
    return;
  }
  const auto weak = weak_factory_.GetWeakPtr();
  const auto space = EssentialForTab(tab->GetContents())
                         ? 0
                         : WorkspaceForTab(tab->GetContents());
  // Selecting a tab shows its Space, unless it already was selected behind
  // another one.
  owner_->Activate(id);
  if (weak && space && space != owner_->active_space_ &&
      owner_->HostsSpace(space)) {
    owner_->SwitchWorkspace(space);
  }
  // Both can replace a sleeping tab's contents or close this window.
  tab = weak ? owner_->FindTab(id) : nullptr;
  if (!tab || (tab->GetContents()->GetVisibleURL() == url &&
               !tab->GetContents()->IsCrashed())) {
    return;
  }
  tab->GetContents()->GetController().LoadURLWithParams(
      content::NavigationController::LoadURLParams(url));
}

}  // namespace krypton_ui
