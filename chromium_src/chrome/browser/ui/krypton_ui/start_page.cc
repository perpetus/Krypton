// Copyright 2027 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/start_page.h"

#include "chrome/browser/profiles/profile.h"
#include "chrome/common/webui_url_constants.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/url_constants.h"
#include "url/gurl.h"

namespace krypton_ui {

bool ShowsStartPage(content::WebContents& contents) {
  const auto* profile =
      Profile::FromBrowserContext(contents.GetBrowserContext());
  auto* entry = contents.GetController().GetVisibleEntry();
  if (!entry || !profile || !profile->IsRegularProfile()) {
    return false;
  }
  // The entry's own address. The one that the user sees is the same for a page
  // of an extension.
  const GURL& url = entry->GetURL();
  return url.SchemeIs(content::kChromeUIScheme) &&
         (url.host() == chrome::kChromeUINewTabHost ||
          url.host() == chrome::kChromeUINewTabPageHost ||
          url.host() == chrome::kChromeUINewTabPageThirdPartyHost);
}

}  // namespace krypton_ui
