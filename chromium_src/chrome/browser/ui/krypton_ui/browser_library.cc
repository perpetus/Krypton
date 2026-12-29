// Copyright 2026 The Krypton Authors
// Use of this source code is governed by GPL-3.0 license in LICENSE.
#include "base/functional/bind.h"
#include "chrome/browser/ui/krypton_ui/browser_adapter.h"
#include "chrome/browser/ui/krypton_ui/sidebar_services.h"
#include "chrome/browser/ui/krypton_ui/site_customization.h"
#include "chrome/browser/ui/krypton_ui/tab_archive.h"

namespace krypton_ui {

void BrowserAdapter::OnArchiveTabChanged() {
  if (tab_archive_) {
    tab_archive_->TabsChanged();
  }
}

void BrowserAdapter::BindLibrary(KrBrowser& host) {
  host.set_library_history_query =
      [](void* self, const KrLibraryHistoryQuery* query) noexcept {
        auto& owner = *static_cast<BrowserAdapter*>(self);
        return !owner.closed_ && owner.sidebar_
                   ? owner.sidebar_->SetHistoryQuery(query)
                   : KR_ERR_UNSUPPORTED;
      };
  host.load_more_library_history = [](void* self,
                                      uint64_t generation) noexcept {
    auto& owner = *static_cast<BrowserAdapter*>(self);
    return !owner.closed_ && owner.sidebar_
               ? owner.sidebar_->LoadMoreHistory(generation)
               : KR_ERR_UNSUPPORTED;
  };
  host.set_library_media_view = [](void* self,
                                   const KrLibraryMediaView* view) noexcept {
    auto& owner = *static_cast<BrowserAdapter*>(self);
    if (!owner.closed_ && owner.sidebar_) {
      std::ignore = owner.sidebar_->SetLibraryMediaView(view);
    }
  };
  host.set_library_item_enabled = [](void* self, uint32_t section,
                                     KrLibraryItemId id,
                                     bool enabled) noexcept {
    auto& owner = *static_cast<BrowserAdapter*>(self);
    if (owner.closed_ || !owner.site_customization_) {
      return KR_ERR_UNSUPPORTED;
    }
    return owner.session_.Defer(base::BindOnce(
               [](base::WeakPtr<BrowserAdapter> owner, uint32_t section,
                  KrLibraryItemId id, bool enabled) {
                 if (owner && owner->site_customization_) {
                   owner->site_customization_->SetLibraryItemEnabled(
                       section, id, enabled);
                 }
               },
               owner.GetWeakPtr(), section, id, enabled))
               ? KR_OK
               : KR_ERR_UNSUPPORTED;
  };
  host.move_space = [](void* self, KrSpaceId space, size_t index) noexcept {
    auto& owner = *static_cast<BrowserAdapter*>(self);
    if (owner.closed_ || !owner.workspaces_.Contains(space) ||
        index >= owner.workspaces_.spaces.size()) {
      return KR_ERR_INVALID_ARGUMENT;
    }
    return owner.session_.Defer(base::BindOnce(
               [](base::WeakPtr<BrowserAdapter> owner, KrSpaceId space,
                  size_t index) {
                 if (owner) {
                   owner->MoveLibrarySpace(space, index);
                 }
               },
               owner.GetWeakPtr(), space, index))
               ? KR_OK
               : KR_ERR_UNSUPPORTED;
  };
  host.move_space_tab = [](void* self, KrTabId id, KrSpaceId space,
                           size_t index) noexcept {
    auto& owner = *static_cast<BrowserAdapter*>(self);
    if (owner.closed_ || !owner.HostsSpace(space)) {
      return KR_ERR_INVALID_ARGUMENT;
    }
    return owner.session_.Defer(base::BindOnce(
               [](base::WeakPtr<BrowserAdapter> owner, KrTabId id,
                  KrSpaceId space, size_t index) {
                 if (owner) {
                   owner->MoveLibrarySpaceTab(id, space, index);
                 }
               },
               owner.GetWeakPtr(), id, space, index))
               ? KR_OK
               : KR_ERR_UNSUPPORTED;
  };
}

}  // namespace krypton_ui
