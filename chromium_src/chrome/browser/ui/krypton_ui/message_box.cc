// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/message_box.h"

#include <memory>
#include <utility>

#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "chrome/browser/ui/krypton_ui/browser_dialogs.h"
#include "components/constrained_window/constrained_window_views.h"
#include "ui/base/interaction/element_identifier.h"
#include "ui/base/models/dialog_model.h"
#include "ui/base/models/dialog_model_field.h"

namespace krypton_ui {
namespace {

DEFINE_LOCAL_ELEMENT_IDENTIFIER_VALUE(kCheckboxId);

class MessageBoxDelegate final : public ui::DialogModelDelegate {
 public:
  explicit MessageBoxDelegate(
      base::OnceCallback<void(chrome::MessageBoxResult)> answered)
      : answered_(std::move(answered)) {}

  void OnAccepted() {
    const bool agreed =
        !dialog_model()->HasField(kCheckboxId) ||
        dialog_model()->GetCheckboxByUniqueId(kCheckboxId)->is_checked();
    Answer(agreed ? chrome::MESSAGE_BOX_RESULT_YES
                  : chrome::MESSAGE_BOX_RESULT_NO);
  }
  void OnDismissed() { Answer(chrome::MESSAGE_BOX_RESULT_NO); }

 private:
  void Answer(chrome::MessageBoxResult result) {
    if (answered_) {
      std::move(answered_).Run(result);
    }
  }

  base::OnceCallback<void(chrome::MessageBoxResult)> answered_;
};

}  // namespace

bool CanShowMessageBox(gfx::NativeWindow parent) {
  return parent && BrowserDialogs::For(parent);
}

void ShowMessageBox(
    gfx::NativeWindow parent,
    MessageBoxText box,
    base::OnceCallback<void(chrome::MessageBoxResult)> answered) {
  auto owned = std::make_unique<MessageBoxDelegate>(std::move(answered));
  const auto dismissed = [delegate = owned.get()] {
    return base::BindOnce(&MessageBoxDelegate::OnDismissed,
                          base::Unretained(delegate));
  };
  auto accepted = base::BindOnce(&MessageBoxDelegate::OnAccepted,
                                 base::Unretained(owned.get()));
  ui::DialogModel::Builder builder(std::move(owned));
  builder.SetTitle(std::move(box.title))
      .AddParagraph(ui::DialogModelLabel(std::move(box.message)))
      .AddOkButton(
          std::move(accepted),
          ui::DialogModel::Button::Params().SetLabel(std::move(box.accept)))
      .OverrideShowCloseButton(/*show_close_button=*/true)
      .SetCloseActionCallback(dismissed())
      .SetDialogDestroyingCallback(dismissed());
  if (!box.cancel.empty()) {
    builder.AddCancelButton(
        dismissed(),
        ui::DialogModel::Button::Params().SetLabel(std::move(box.cancel)));
  }
  if (!box.checkbox.empty()) {
    builder.AddCheckbox(kCheckboxId,
                        ui::DialogModelLabel(std::move(box.checkbox)));
  }
  constrained_window::ShowBrowserModal(builder.Build(), parent);
}

}  // namespace krypton_ui
