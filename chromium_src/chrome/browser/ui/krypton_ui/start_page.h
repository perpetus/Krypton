// Copyright 2027 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_START_PAGE_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_START_PAGE_H_

namespace content {
class WebContents;
}

namespace krypton_ui {

// Whether a tab shows the browser's own new tab page, which the interface
// draws over. A page that an extension put there doesn't count, and neither
// does one of a private or guest window.
bool ShowsStartPage(content::WebContents& contents);

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_START_PAGE_H_
