// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.
#ifndef CHROME_BROWSER_UI_KRYPTON_UI_SITE_PERMISSIONS_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_SITE_PERMISSIONS_H_

#include <cstdint>
#include <memory>
#include <string>

#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "chrome/browser/ui/krypton_ui/include/krypton_ui/abi.h"
#include "components/permissions/permission_prompt.h"

class BrowserWindowInterface;

namespace content {
class WebContents;
}

namespace krypton_ui {
class WindowSession;

// Shows permission requests in the native interface. Stored permissions are
// edited only on the browser's own Site settings page.
class SitePermissions final {
 public:
  SitePermissions(BrowserWindowInterface& browser, WindowSession& session);
  ~SitePermissions();
  base::WeakPtr<SitePermissions> GetWeakPtr() {
    return weak_factory_.GetWeakPtr();
  }
  // Opens the Site settings page of `origin`, or of all sites when empty.
  void OpenSettings(std::string origin);
  std::unique_ptr<permissions::PermissionPrompt> CreatePrompt(
      content::WebContents* contents,
      permissions::PermissionPrompt::Delegate* delegate);
  void Respond(uint64_t request, uint32_t decision);
  void DismissPrompt(uint64_t request);

 private:
  void ApplyOpenSettings(std::string origin);
  void ApplyResponse(uint64_t request, uint32_t decision);

  const raw_ref<BrowserWindowInterface> browser_;
  const raw_ref<WindowSession> session_;
  uint64_t next_prompt_ = 0, prompt_ = 0;
  bool prompt_allow_once_ = false;
  base::WeakPtr<permissions::PermissionPrompt::Delegate> prompt_delegate_;
  base::WeakPtr<content::WebContents> prompt_contents_;
  base::WeakPtrFactory<SitePermissions> weak_factory_{this};
};

// Returns null for non-Krypton windows and request variants whose specialized
// Chromium UI (quiet prompts, embedded elements, accuracy choices) must remain.
std::unique_ptr<permissions::PermissionPrompt> CreatePermissionPrompt(
    content::WebContents* contents,
    permissions::PermissionPrompt::Delegate* delegate);
}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_SITE_PERMISSIONS_H_
