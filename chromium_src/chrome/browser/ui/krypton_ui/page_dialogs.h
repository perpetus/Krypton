// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_PAGE_DIALOGS_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_PAGE_DIALOGS_H_

#include <memory>
#include <string>

#include "base/functional/callback_forward.h"
#include "base/memory/weak_ptr.h"
#include "content/public/browser/javascript_dialog_manager.h"
#include "content/public/common/javascript_dialog_type.h"

namespace content {
class WebContents;
}

namespace javascript_dialogs {
class AppModalDialogController;
class AppModalDialogView;
class TabModalDialogView;
}  // namespace javascript_dialogs

namespace krypton_ui {

// Whether the window around `contents` has an interface that draws dialogs.
[[nodiscard]] bool CanShowPageDialog(content::WebContents& contents);

// An alert, a confirmation or a prompt that blocks only its tab. `force_closed`
// runs instead of `answered` when it goes away without an answer.
[[nodiscard]] base::WeakPtr<javascript_dialogs::TabModalDialogView>
ShowPagePopup(content::WebContents& contents,
              const std::u16string& title,
              content::JavaScriptDialogType type,
              const std::u16string& message,
              const std::u16string& default_text,
              content::JavaScriptDialogManager::DialogClosedCallback answered,
              base::OnceClosure force_closed);

// A question that blocks the browser, such as whether to leave a page with
// unsaved changes. Its controller shows it.
[[nodiscard]] javascript_dialogs::AppModalDialogView* CreatePageQuestion(
    std::unique_ptr<javascript_dialogs::AppModalDialogController> controller);

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_PAGE_DIALOGS_H_
