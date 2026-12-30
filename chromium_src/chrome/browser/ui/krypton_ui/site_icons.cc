// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/site_icons.h"

#include <algorithm>
#include <utility>

#include "base/containers/span.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/strings/strcat.h"
#include "base/time/time.h"
#include "chrome/browser/favicon/favicon_service_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "components/favicon/core/favicon_service.h"
#include "components/favicon_base/favicon_types.h"
#include "components/keyed_service/core/service_access_type.h"
#include "content/public/browser/storage_partition.h"
#include "net/base/isolation_info.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "net/url_request/redirect_info.h"
#include "services/data_decoder/public/cpp/decode_image.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "services/network/public/mojom/fetch_api.mojom.h"
#include "services/network/public/mojom/url_response_head.mojom.h"
#include "skia/ext/image_operations.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/image/image.h"
#include "ui/gfx/image/image_skia.h"
#include "url/origin.h"

namespace krypton_ui {
namespace {

// Sharp at 200% for the field's 16 DIP icon.
constexpr int kIconPixels = 32;
constexpr auto kTimeout = base::Seconds(8);
constexpr size_t kMaxDownloadBytes = 256 * 1024;
constexpr uint64_t kMaxDecodedBytes = 16 * 1024 * 1024;

constexpr net::NetworkTrafficAnnotationTag kAnnotation =
    net::DefineNetworkTrafficAnnotation("krypton_search_site_icon", R"(
      semantics {
        sender: "Krypton Address Bar"
        description:
          "Downloads the icon of a site that the user chose to search from the "
          "address bar, to show it in place of the search icon."
        trigger:
          "The user chooses a site with a shortcut such as !w, or makes a "
          "search engine that they added the default one, and the browser has "
          "no icon of the site from an earlier visit."
        data:
          "The address of the icon. No cookies and nothing the user typed."
        destination: WEBSITE
      }
      policy {
        cookies_allowed: NO
        setting:
          "Settings, Search. Turning the search shortcuts off and using a "
          "built-in search engine stops these requests."
        policy_exception_justification:
          "The user is about to search the same site."
      })");

GURL HomePage(const GURL& url) {
  return url.SchemeIsHTTPOrHTTPS() ? url.GetWithEmptyPath() : GURL();
}

}  // namespace

SiteIcons::Site::Site() = default;
SiteIcons::Site::~Site() = default;

SiteIcons::SiteIcons(Profile& profile, base::RepeatingClosure changed)
    : profile_(profile), changed_(std::move(changed)) {}

SiteIcons::~SiteIcons() = default;

ui::ImageModel SiteIcons::Find(const GURL& url) {
  const GURL home = HomePage(url);
  if (!home.is_valid()) {
    return {};
  }
  const auto [site, added] = sites_.try_emplace(home);
  if (added) {
    // Search addresses often leave out the "www." of the pages people visit.
    std::optional<GURL> next_page;
    if (!home.host().starts_with("www.") && !home.HostIsIPAddress()) {
      next_page.emplace(base::StrCat({"https://www.", home.host(), "/"}));
    }
    LookUp(home, home, std::move(next_page));
  }
  return site->second.icon;
}

ui::ImageModel SiteIcons::Fetch(const GURL& url, const GURL& icon_url) {
  auto icon = Find(url);
  if (!icon.IsEmpty() || !icon_url.SchemeIs("https")) {
    return icon;
  }
  const GURL home = HomePage(url);
  const auto found = sites_.find(home);
  if (found != sites_.end() && found->second.icon_url.is_empty()) {
    found->second.icon_url = icon_url;
    if (found->second.missing) {
      Download(home, found->second);
    }
  }
  return icon;
}

void SiteIcons::Clear() {
  lookups_.TryCancelAll();
  weak_.InvalidateWeakPtrs();
  sites_.clear();
}

void SiteIcons::LookUp(const GURL& home,
                       const GURL& page,
                       std::optional<GURL> next_page) {
  auto* favicons = FaviconServiceFactory::GetForProfile(
      &*profile_, ServiceAccessType::EXPLICIT_ACCESS);
  if (!favicons) {
    return;
  }
  favicons->GetRawFaviconForPageURL(
      page,
      {favicon_base::IconType::kFavicon, favicon_base::IconType::kTouchIcon},
      kIconPixels, /*fallback_to_host=*/true,
      base::BindOnce(&SiteIcons::OnLookedUp, weak_.GetWeakPtr(), home,
                     std::move(next_page)),
      &lookups_);
}

void SiteIcons::OnLookedUp(const GURL& home,
                           std::optional<GURL> next_page,
                           const favicon_base::FaviconRawBitmapResult& result) {
  const auto found = sites_.find(home);
  if (found == sites_.end()) {
    return;
  }
  Site& site = found->second;
  if (result.is_valid()) {
    if (const auto image = gfx::Image::CreateFrom1xPNGBytes(result.bitmap_data);
        !image.IsEmpty()) {
      site.icon = ui::ImageModel::FromImage(image);
      changed_.Run();
      return;
    }
  }
  if (next_page) {
    LookUp(home, *next_page, std::nullopt);
    return;
  }
  site.missing = true;
  if (site.icon_url.is_valid()) {
    Download(home, site);
  }
}

void SiteIcons::Download(const GURL& home, Site& site) {
  auto request = std::make_unique<network::ResourceRequest>();
  request->url = site.icon_url;
  request->credentials_mode = network::mojom::CredentialsMode::kOmit;
  // The same network state as the site's own pages, so the search that follows
  // can use the connection.
  request->trusted_params.emplace();
  request->trusted_params->isolation_info =
      net::IsolationInfo::CreateForInternalRequest(url::Origin::Create(home));
  site.loader =
      network::SimpleURLLoader::Create(std::move(request), kAnnotation);
  site.loader->SetTimeoutDuration(kTimeout);
  site.loader->SetOnRedirectCallback(
      base::BindRepeating(&SiteIcons::OnRedirect, weak_.GetWeakPtr(), home));
  site.loader->DownloadToString(
      profile_->GetDefaultStoragePartition()
          ->GetURLLoaderFactoryForBrowserProcess()
          .get(),
      base::BindOnce(&SiteIcons::OnDownloaded, weak_.GetWeakPtr(), home),
      kMaxDownloadBytes);
}

void SiteIcons::OnRedirect(const GURL& home,
                           const GURL&,
                           const net::RedirectInfo& redirect,
                           const network::mojom::URLResponseHead&,
                           std::vector<std::string>*) {
  if (const auto site = sites_.find(home);
      site != sites_.end() && !redirect.new_url.SchemeIs("https")) {
    // SimpleURLLoader permits this here.
    site->second.loader.reset();
  }
}

void SiteIcons::OnDownloaded(const GURL& home,
                             std::optional<std::string> body) {
  const auto site = sites_.find(home);
  if (site == sites_.end()) {
    return;
  }
  site->second.loader.reset();
  if (!body || body->empty()) {
    return;
  }
  data_decoder::DecodeImageIsolated(
      base::as_byte_span(*body), data_decoder::mojom::ImageCodec::kDefault,
      /*shrink_to_fit=*/true, kMaxDecodedBytes,
      gfx::Size(kIconPixels, kIconPixels),
      base::BindOnce(&SiteIcons::OnDecoded, weak_.GetWeakPtr(), home));
}

void SiteIcons::OnDecoded(const GURL& home, const SkBitmap& decoded) {
  const auto site = sites_.find(home);
  if (site == sites_.end() || decoded.drawsNothing()) {
    return;
  }
  const int longest = std::max(decoded.width(), decoded.height());
  const SkBitmap bitmap =
      longest <= kIconPixels
          ? decoded
          : skia::ImageOperations::Resize(
                decoded, skia::ImageOperations::RESIZE_LANCZOS3,
                std::max(1, decoded.width() * kIconPixels / longest),
                std::max(1, decoded.height() * kIconPixels / longest));
  site->second.icon =
      ui::ImageModel::FromImage(gfx::Image::CreateFrom1xBitmap(bitmap));
  if (auto* favicons =
          profile_->IsOffTheRecord()
              ? nullptr
              : FaviconServiceFactory::GetForProfile(
                    &*profile_, ServiceAccessType::EXPLICIT_ACCESS)) {
    // Visiting the site replaces it.
    favicons->SetOnDemandFavicons(
        home, site->second.icon_url, favicon_base::IconType::kFavicon,
        gfx::Image(gfx::ImageSkia::CreateFromBitmap(
            bitmap, longest <= kIconPixels / 2 ? 1.0f : 2.0f)),
        base::DoNothing());
  }
  changed_.Run();
}

}  // namespace krypton_ui
