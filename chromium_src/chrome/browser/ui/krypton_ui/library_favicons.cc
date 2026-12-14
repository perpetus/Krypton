// Copyright 2026 The Krypton Authors
// Use of this source code is governed by GPL-3.0 license in LICENSE.
#include "chrome/browser/ui/krypton_ui/library_favicons.h"

#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "chrome/browser/favicon/favicon_service_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/krypton_ui/native_images.h"
#include "components/favicon/core/favicon_service.h"
#include "components/favicon_base/favicon_types.h"
#include "components/keyed_service/core/service_access_type.h"
#include "ui/base/models/image_model.h"

namespace krypton_ui {

LibraryFavicons::LibraryFavicons(Profile& profile, NativeImages& images)
    : profile_(profile), images_(images) {}

LibraryFavicons::~LibraryFavicons() {
  for (const auto& [url, icon] : icons_) {
    images_->Release(icon.id);
  }
}

KrImageId LibraryFavicons::Track(KrLibraryItemId id,
                                 const GURL& page,
                                 Changed changed) {
  const auto tracked = rows_.find(id);
  if (tracked != rows_.end() && tracked->second.page == page) {
    return ImageFor(pages_.at(page));
  }
  Remove(id);
  if (!page.SchemeIsHTTPOrHTTPS() || profile_->IsOffTheRecord()) {
    return 0;
  }

  auto [entry, inserted] = pages_.try_emplace(page);
  rows_.emplace(id, Row{page, std::move(changed)});
  ++entry->second.references;
  if (inserted) {
    if (auto* service = FaviconServiceFactory::GetForProfile(
            &*profile_, ServiceAccessType::EXPLICIT_ACCESS)) {
      entry->second.request = service->GetFaviconImageForPageURL(
          page,
          base::BindOnce(&LibraryFavicons::Ready, weak_.GetWeakPtr(), page),
          &tasks_);
    }
  }
  return ImageFor(entry->second);
}

void LibraryFavicons::Remove(KrLibraryItemId id) {
  const auto row = rows_.find(id);
  if (row == rows_.end()) {
    return;
  }
  const auto page = pages_.find(row->second.page);
  rows_.erase(row);
  if (--page->second.references) {
    return;
  }
  if (page->second.request != base::CancelableTaskTracker::kBadTaskId) {
    tasks_.TryCancel(page->second.request);
  }
  const auto icon = icons_.find(page->second.icon);
  if (icon != icons_.end() && !--icon->second.references) {
    images_->Release(icon->second.id);
    icons_.erase(icon);
  }
  pages_.erase(page);
}

KrImageId LibraryFavicons::ImageFor(const Page& page) const {
  const auto icon = icons_.find(page.icon);
  return icon == icons_.end() ? 0 : icon->second.id;
}

void LibraryFavicons::Ready(const GURL& page,
                            const favicon_base::FaviconImageResult& result) {
  const auto entry = pages_.find(page);
  if (entry == pages_.end()) {
    return;
  }
  entry->second.request = base::CancelableTaskTracker::kBadTaskId;
  if (result.image.IsEmpty() || !result.icon_url.is_valid()) {
    return;
  }
  auto icon = icons_.find(result.icon_url);
  if (icon == icons_.end()) {
    auto acquired = images_->Acquire(ui::ImageModel::FromImage(result.image),
                                     nullptr, 1.0f);
    if (!acquired.has_value() || !*acquired) {
      return;
    }
    icon = icons_.emplace(result.icon_url, Icon{*acquired, 0}).first;
  }
  ++icon->second.references;
  entry->second.icon = result.icon_url;
  const auto image = icon->second.id;
  std::vector<KrLibraryItemId> affected;
  for (const auto& [id, row] : rows_) {
    if (row.page == page) {
      affected.push_back(id);
    }
  }
  for (const auto id : affected) {
    if (const auto row = rows_.find(id);
        row != rows_.end() && row->second.page == page) {
      row->second.changed.Run(id, image);
    }
  }
}

}  // namespace krypton_ui
