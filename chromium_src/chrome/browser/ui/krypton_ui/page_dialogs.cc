// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/page_dialogs.h"

#include <memory>
#include <utility>

#include "base/check.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "build/build_config.h"
#include "chrome/browser/ui/blocked_content/popunder_preventer.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/krypton_ui/browser_dialogs.h"
#include "components/constrained_window/constrained_window_views.h"
#include "components/javascript_dialogs/app_modal_dialog_controller.h"
#include "components/javascript_dialogs/app_modal_dialog_view.h"
#include "components/javascript_dialogs/tab_modal_dialog_view.h"
#include "components/strings/grit/components_strings.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_delegate.h"
#include "ui/aura/window.h"
#include "ui/base/base_window.h"
#include "ui/base/interaction/element_identifier.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/models/dialog_model.h"
#include "ui/base/models/dialog_model_field.h"
#include "ui/base/models/dialog_model_host.h"
#include "ui/base/mojom/ui_base_types.mojom.h"
#include "ui/views/bubble/bubble_dialog_model_host.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_delegate.h"
#include "ui/views/window/dialog_delegate.h"

#if BUILDFLAG(IS_OZONE)
#include "chrome/browser/ui/views/javascript_app_modal_event_blocker.h"
#include "ui/ozone/public/ozone_platform.h"
#endif

namespace krypton_ui {
namespace {

DEFINE_LOCAL_ELEMENT_IDENTIFIER_VALUE(kAnswerId);
DEFINE_LOCAL_ELEMENT_IDENTIFIER_VALUE(kSuppressId);

// The browser window that has the tab, which for a Space of another profile
// isn't the top-level one.
gfx::NativeWindow WindowOf(content::WebContents& contents) {
  auto* browser =
      GlobalBrowserCollection::GetInstance()->FindBrowserWithTab(&contents);
  auto* window = browser ? browser->GetWindow() : nullptr;
  return window ? window->GetNativeWindow()
                : contents.GetTopLevelNativeWindow();
}

// What the page says and, for a prompt, where to answer it.
void AddPageText(ui::DialogModel::Builder& builder,
                 content::JavaScriptDialogType type,
                 const std::u16string& title,
                 const std::u16string& message,
                 const std::u16string& default_text) {
  builder.SetTitle(title).OverrideShowCloseButton(/*show_close_button=*/false);
  if (!message.empty()) {
    builder.AddParagraph(ui::DialogModelLabel(message));
  }
  if (type == content::JAVASCRIPT_DIALOG_TYPE_PROMPT) {
    builder
        .AddTextfield(kAnswerId, std::u16string(), default_text,
                      ui::DialogModelTextfield::Params().SetAccessibleName(
                          message.empty() ? title : message))
        .SetInitiallyFocusedField(kAnswerId);
  }
}

class PagePopup final : public ui::DialogModelDelegate,
                        public javascript_dialogs::TabModalDialogView {
 public:
  PagePopup(std::unique_ptr<tabs::ScopedTabModalUI> tab_modal,
            bool prompt,
            content::JavaScriptDialogManager::DialogClosedCallback answered,
            base::OnceClosure force_closed)
      : tab_modal_(std::move(tab_modal)),
        prompt_(prompt),
        answered_(std::move(answered)),
        force_closed_(std::move(force_closed)) {}

  // javascript_dialogs::TabModalDialogView:
  void CloseDialogWithoutCallback() override {
    tab_modal_.reset();
    answered_.Reset();
    force_closed_.Reset();
    dialog_model()->host()->Close();  // Deletes `this`.
  }
  std::u16string GetUserInput() override {
    return prompt_ ? dialog_model()->GetTextfieldByUniqueId(kAnswerId)->text()
                   : std::u16string();
  }

  void OnAccepted() { Answer(true, GetUserInput()); }
  void OnCancelled() { Answer(false, std::u16string()); }
  void OnClosed() {
    if (widget_ && widget_->closed_reason() ==
                       views::Widget::ClosedReason::kEscKeyPressed) {
      OnCancelled();
    } else {
      OnDestroying();
    }
  }
  void OnDestroying() {
    // The tab strip can be gone before the rest of the dialog.
    tab_modal_.reset();
    if (force_closed_) {
      std::move(force_closed_).Run();
    }
  }

  void SetWidget(views::Widget& widget) { widget_ = widget.GetWeakPtr(); }
  [[nodiscard]] base::WeakPtr<PagePopup> GetWeakPtr() {
    return weak_factory_.GetWeakPtr();
  }

 private:
  void Answer(bool accepted, const std::u16string& text) {
    force_closed_.Reset();
    if (answered_) {
      std::move(answered_).Run(accepted, text);
    }
  }

  // Keeps other dialogs away from the tab.
  std::unique_ptr<tabs::ScopedTabModalUI> tab_modal_;
  const bool prompt_;
  content::JavaScriptDialogManager::DialogClosedCallback answered_;
  base::OnceClosure force_closed_;
  base::WeakPtr<views::Widget> widget_;
  base::WeakPtrFactory<PagePopup> weak_factory_{this};
};

class PageQuestion final : public ui::DialogModelDelegate,
                           public javascript_dialogs::AppModalDialogView {
 public:
  explicit PageQuestion(
      std::unique_ptr<javascript_dialogs::AppModalDialogController> controller)
      : controller_(std::move(controller)),
        popunder_preventer_(controller_->web_contents()) {}

  // javascript_dialogs::AppModalDialogView:
  void ShowAppModalDialog() override {
    if (widget_) {
      BlockOtherWindows();
      widget_->Show();
    }
  }
  void ActivateAppModalDialog() override {
    if (widget_) {
      widget_->Show();
    }
    if (widget_) {
      widget_->Activate();
    }
  }
  void CloseAppModalDialog() override {
    ReleaseOtherWindows();
    if (widget_) {
      widget_->Close();
    }
  }
  void AcceptAppModalDialog() override {
    if (widget_) {
      widget_->widget_delegate()->AsDialogDelegate()->AcceptDialog();
    }
  }
  void CancelAppModalDialog() override {
    if (widget_) {
      widget_->widget_delegate()->AsDialogDelegate()->CancelDialog();
    }
  }
  bool IsShowing() const override { return widget_ && widget_->IsVisible(); }

  void OnAccepted() {
    ReleaseOtherWindows();
    const auto* answer = dialog_model()->HasField(kAnswerId)
                             ? dialog_model()->GetTextfieldByUniqueId(kAnswerId)
                             : nullptr;
    controller_->OnAccept(answer ? answer->text() : std::u16string(),
                          suppressed());
  }
  void OnCancelled() {
    ReleaseOtherWindows();
    controller_->OnCancel(suppressed());
  }
  void OnDestroying() {
    ReleaseOtherWindows();
    controller_->OnClose();
  }

  void SetWidget(views::Widget& widget) { widget_ = widget.GetWeakPtr(); }

 private:
  // The question holds back every browser window. Some systems leave the others
  // to the browser.
  void BlockOtherWindows() {
#if BUILDFLAG(IS_OZONE)
    if (!event_blocker_ && ui::OzonePlatform::GetInstance()
                               ->GetPlatformProperties()
                               .app_modal_dialogs_use_event_blocker) {
      event_blocker_ = std::make_unique<JavascriptAppModalEventBlocker>(
          widget_->GetNativeWindow());
    }
#endif
  }
  void ReleaseOtherWindows() {
#if BUILDFLAG(IS_OZONE)
    event_blocker_.reset();
#endif
  }

  [[nodiscard]] bool suppressed() {
    return dialog_model()->HasField(kSuppressId) &&
           dialog_model()->GetCheckboxByUniqueId(kSuppressId)->is_checked();
  }

  const std::unique_ptr<javascript_dialogs::AppModalDialogController>
      controller_;
  PopunderPreventer popunder_preventer_;
  base::WeakPtr<views::Widget> widget_;
#if BUILDFLAG(IS_OZONE)
  std::unique_ptr<JavascriptAppModalEventBlocker> event_blocker_;
#endif
};

}  // namespace

bool CanShowPageDialog(content::WebContents& contents) {
  const auto window = WindowOf(contents);
  return window && BrowserDialogs::For(window);
}

base::WeakPtr<javascript_dialogs::TabModalDialogView> ShowPagePopup(
    content::WebContents& contents,
    const std::u16string& title,
    content::JavaScriptDialogType type,
    const std::u16string& message,
    const std::u16string& default_text,
    content::JavaScriptDialogManager::DialogClosedCallback answered,
    base::OnceClosure force_closed) {
  auto* tab = tabs::TabInterface::GetFromContents(&contents);
  CHECK(tab && tab->CanShowModalUI());
  auto owned = std::make_unique<PagePopup>(
      tab->ShowModalUI(), type == content::JAVASCRIPT_DIALOG_TYPE_PROMPT,
      std::move(answered), std::move(force_closed));
  auto* popup = owned.get();
  auto weak = popup->GetWeakPtr();
  ui::DialogModel::Builder builder(std::move(owned));
  AddPageText(builder, type, title, message, default_text);
  builder
      .AddOkButton(
          base::BindOnce(&PagePopup::OnAccepted, base::Unretained(popup)))
      .SetCloseActionCallback(
          base::BindOnce(&PagePopup::OnClosed, base::Unretained(popup)))
      .SetDialogDestroyingCallback(
          base::BindOnce(&PagePopup::OnDestroying, base::Unretained(popup)));
  // An alert has nothing to choose.
  if (type != content::JAVASCRIPT_DIALOG_TYPE_ALERT) {
    builder.AddCancelButton(
        base::BindOnce(&PagePopup::OnCancelled, base::Unretained(popup)));
  }
  auto* widget = constrained_window::ShowWebModal(builder.Build(), &contents);
  if (weak) {
    popup->SetWidget(*widget);
  }
  return weak;
}

javascript_dialogs::AppModalDialogView* CreatePageQuestion(
    std::unique_ptr<javascript_dialogs::AppModalDialogController> owned) {
  auto& controller = *owned;
  auto& contents = *controller.web_contents();
  auto owned_question = std::make_unique<PageQuestion>(std::move(owned));
  auto* question = owned_question.get();
  contents.GetDelegate()->ActivateContents(&contents);

  ui::DialogModel::Builder builder(std::move(owned_question));
  const auto type = controller.javascript_dialog_type();
  AddPageText(builder, type, controller.title(), controller.message_text(),
              controller.default_prompt_text());
  if (controller.display_suppress_checkbox()) {
    builder.AddCheckbox(kSuppressId,
                        ui::DialogModelLabel(l10n_util::GetStringUTF16(
                            IDS_JAVASCRIPT_MESSAGEBOX_SUPPRESS_OPTION)));
  }
  ui::DialogModel::Button::Params ok;
  if (controller.is_before_unload_dialog()) {
    ok.SetLabel(l10n_util::GetStringUTF16(
        controller.is_reload() ? IDS_BEFORERELOAD_MESSAGEBOX_OK_BUTTON_LABEL
                               : IDS_BEFOREUNLOAD_MESSAGEBOX_OK_BUTTON_LABEL));
  }
  builder
      .AddOkButton(
          base::BindOnce(&PageQuestion::OnAccepted, base::Unretained(question)),
          ok)
      .SetCloseActionCallback(base::BindOnce(&PageQuestion::OnCancelled,
                                             base::Unretained(question)))
      .SetDialogDestroyingCallback(base::BindOnce(&PageQuestion::OnDestroying,
                                                  base::Unretained(question)));
  if (type != content::JAVASCRIPT_DIALOG_TYPE_ALERT) {
    builder.AddCancelButton(
        base::BindOnce(&PageQuestion::OnCancelled, base::Unretained(question)));
  }

  gfx::NativeWindow parent = WindowOf(contents);
  if (parent && !parent->GetRootWindow()) {
    parent = nullptr;  // A page that isn't on the screen can't hold a dialog.
  }
  question->SetWidget(*constrained_window::CreateBrowserModalDialogViews(
      views::BubbleDialogModelHost::CreateModal(builder.Build(),
                                                ui::mojom::ModalType::kWindow),
      parent));
  return question;
}

}  // namespace krypton_ui
