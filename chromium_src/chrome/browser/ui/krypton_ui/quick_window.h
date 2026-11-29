// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.
#ifndef CHROME_BROWSER_UI_KRYPTON_UI_QUICK_WINDOW_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_QUICK_WINDOW_H_

class BrowserWindowInterface;
class GURL;
class Profile;

namespace krypton_ui {
[[nodiscard]] bool IsQuickWindow(const BrowserWindowInterface& browser);
[[nodiscard]] bool OpensExternalLinksInQuickWindow(Profile& profile);
[[nodiscard]] bool OpenQuickWindow(Profile& profile, const GURL& url);
}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_QUICK_WINDOW_H_
