// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_SITE_ICONS_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_SITE_ICONS_H_

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "base/task/cancelable_task_tracker.h"
#include "ui/base/models/image_model.h"
#include "url/gurl.h"

class Profile;
class SkBitmap;
namespace favicon_base {
struct FaviconRawBitmapResult;
}
namespace net {
struct RedirectInfo;
}
namespace network {
class SimpleURLLoader;
namespace mojom {
class URLResponseHead;
}
}  // namespace network

namespace krypton_ui {

// Icons of the sites that the address field can search. They come from the
// browser's own store of visited sites. A site is asked for its icon only once
// the user has chosen to search it, so looking at a list of sites contacts none
// of them.
class SiteIcons {
 public:
  // `changed` runs when an icon arrives after Find() or Fetch() returned none.
  SiteIcons(Profile& profile, base::RepeatingClosure changed);
  ~SiteIcons();
  SiteIcons(const SiteIcons&) = delete;
  SiteIcons& operator=(const SiteIcons&) = delete;

  // The icon of the site that `url` belongs to, or an empty one until it is
  // known.
  ui::ImageModel Find(const GURL& url);
  // The same, and downloads `icon_url` if the browser has no icon of the site.
  ui::ImageModel Fetch(const GURL& url, const GURL& icon_url);
  // Forgets the icons and stops looking.
  void Clear();

 private:
  struct Site {
    Site();
    ~Site();
    ui::ImageModel icon;
    // The store has no icon of the site.
    bool missing = false;
    // Set once the user chose the site.
    GURL icon_url;
    std::unique_ptr<network::SimpleURLLoader> loader;
  };

  void LookUp(const GURL& home,
              const GURL& page,
              std::optional<GURL> next_page);
  void OnLookedUp(const GURL& home,
                  std::optional<GURL> next_page,
                  const favicon_base::FaviconRawBitmapResult& result);
  void Download(const GURL& home, Site& site);
  void OnRedirect(const GURL& home,
                  const GURL& from,
                  const net::RedirectInfo& redirect,
                  const network::mojom::URLResponseHead& head,
                  std::vector<std::string>* removed_headers);
  void OnDownloaded(const GURL& home, std::optional<std::string> body);
  void OnDecoded(const GURL& home, const SkBitmap& bitmap);

  const raw_ref<Profile> profile_;
  const base::RepeatingClosure changed_;
  // By the address of the site's home page.
  std::map<GURL, Site> sites_;
  base::CancelableTaskTracker lookups_;
  base::WeakPtrFactory<SiteIcons> weak_{this};
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_SITE_ICONS_H_
