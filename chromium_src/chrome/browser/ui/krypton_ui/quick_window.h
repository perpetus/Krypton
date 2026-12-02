// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.
#ifndef CHROME_BROWSER_UI_KRYPTON_UI_QUICK_WINDOW_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_QUICK_WINDOW_H_

#include <string>

#include "base/functional/callback_forward.h"

class BrowserWindowInterface;
class GURL;
class Profile;
namespace content {
class NavigationHandle;
struct OpenURLParams;
class WebContents;
}  // namespace content
namespace gfx {
class Rect;
class Size;
}  // namespace gfx

namespace krypton_ui {
[[nodiscard]] bool IsQuickWindow(const BrowserWindowInterface& browser);
[[nodiscard]] bool IsAddressOnlyQuickWindow(
    const BrowserWindowInterface& browser);
[[nodiscard]] gfx::Rect QuickWindowBounds(Profile& profile, bool address_only);
[[nodiscard]] gfx::Size QuickWindowMinimumSize(
    const BrowserWindowInterface& browser);
void RememberQuickWindowSize(BrowserWindowInterface& browser,
                             const gfx::Size& size);
[[nodiscard]] std::u16string QuickWindowTitle(
    const BrowserWindowInterface& browser);
[[nodiscard]] bool OpensExternalLinksInQuickWindow(Profile& profile);
[[nodiscard]] bool OpenQuickWindow(Profile& profile, const GURL& url);
[[nodiscard]] content::WebContents* OpenQuickWindowForLink(
    Profile& profile,
    content::WebContents& source,
    const content::OpenURLParams& link,
    base::OnceCallback<void(content::NavigationHandle&)>& callback);
}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_QUICK_WINDOW_H_
