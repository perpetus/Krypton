// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/dialog_native_widget.h"

#include <utility>
#include <vector>

#include "base/callback_list.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/memory/weak_ptr.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/ui/krypton_ui/browser_dialogs.h"
#include "chrome/browser/ui/krypton_ui/dialog_record.h"
#include "krypton_ui/abi/dialogs.h"
#include "ui/aura/client/aura_constants.h"
#include "ui/aura/window.h"
#include "ui/base/models/dialog_model.h"
#include "ui/base/models/dialog_model_field.h"
#include "ui/base/mojom/ui_base_types.mojom.h"
#include "ui/base/mojom/window_show_state.mojom.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/bubble/bubble_dialog_model_host.h"
#include "ui/views/views_delegate.h"
#include "ui/views/widget/native_widget_aura.h"
#include "ui/views/widget/native_widget_delegate.h"
#include "ui/views/widget/widget.h"

namespace krypton_ui {
namespace {

// The window of a dialog that the interface draws. It reports the dialog as
// shown while its own surface stays hidden, and shows that one only when the
// interface can't draw the dialog.
class DialogNativeWidget final : public views::NativeWidgetAura,
                                 public BrowserDialogs::Dialog {
 public:
  DialogNativeWidget(views::internal::NativeWidgetDelegate* delegate,
                     BrowserDialogs& dialogs)
      : views::NativeWidgetAura(delegate), dialogs_(dialogs.GetWeakPtr()) {}
  ~DialogNativeWidget() override { Withdraw(); }
  DialogNativeWidget(const DialogNativeWidget&) = delete;
  DialogNativeWidget& operator=(const DialogNativeWidget&) = delete;

  // views::NativeWidgetAura:
  void Show(ui::mojom::WindowShowState state,
            const gfx::Rect& restore_bounds) override {
    const bool activate = state != ui::mojom::WindowShowState::kInactive;
    if (open()) {
      if (activate) {
        Activate();
      }
      return;
    }
    if (!drawn_by_browser_ && Open(activate)) {
      return;
    }
    LeaveToBrowser();
    NativeWidgetAura::Show(state, restore_bounds);
  }

  void Hide() override {
    if (!open()) {
      NativeWidgetAura::Hide();
      return;
    }
    Withdraw();
    if (delegate()) {
      delegate()->OnNativeWidgetVisibilityChanged(false);  // May delete `this`.
    }
  }

  bool IsVisible() const override {
    return open() || NativeWidgetAura::IsVisible();
  }

  bool IsActive() const override {
    return open() ? has_keyboard_ : NativeWidgetAura::IsActive();
  }

  void Activate() override {
    if (!open()) {
      if (drawn_by_browser_) {
        NativeWidgetAura::Activate();
      }
      return;
    }
    if (!dialogs_ || !dialogs_->OwnsKeyboard()) {
      return;
    }
    // The interface takes the keyboard each time the flag is added.
    if (std::exchange(has_keyboard_, false)) {
      Refresh();
    }
    if (open()) {
      has_keyboard_ = true;
      Refresh();
    }
  }

  void Deactivate() override {
    if (!open()) {
      NativeWidgetAura::Deactivate();
    }
  }

  void SetBounds(const gfx::Rect& bounds) override {
    NativeWidgetAura::SetBounds(bounds);
    ScheduleRefresh();
  }

  void ReparentNativeViewImpl(gfx::NativeView parent) override {
    const bool was_open = open();
    Withdraw();
    NativeWidgetAura::ReparentNativeViewImpl(parent);
    auto* dialogs = BrowserDialogs::For(parent);
    dialogs_ = dialogs ? dialogs->GetWeakPtr() : nullptr;
    if (!was_open) {
      return;
    }
    if (dialogs) {
      id_ = dialogs->Add(*this);
      // The page may still be on its way to its new place.
      if (Publish() != Published::kRefused) {
        return;
      }
      Withdraw();
    }
    DrawInBrowser();
  }

  // The hidden controls mustn't take the keyboard from the page.
  ui::InputMethod* GetInputMethod() override {
    return drawn_by_browser_ ? NativeWidgetAura::GetInputMethod() : nullptr;
  }
  bool CanFocus() override {
    return drawn_by_browser_ && NativeWidgetAura::CanFocus();
  }

  void OnWindowDestroying(aura::Window* window) override {
    Withdraw();
    NativeWidgetAura::OnWindowDestroying(window);
  }

  // BrowserDialogs::Dialog:
  void OnDialogAction(const DialogAction& action) override {
    if (auto* host = Host()) {
      PerformDialogAction(*host, action);  // May delete `this`.
    }
  }

  void DrawInBrowser() override {
    id_ = 0;
    LeaveToBrowser();
    if (auto* host = Host()) {
      host->UpdateControls();
    }
    NativeWidgetAura::Show(has_keyboard_
                               ? ui::mojom::WindowShowState::kNormal
                               : ui::mojom::WindowShowState::kInactive,
                           gfx::Rect());
  }

  void OnWindowActiveChanged(bool active) override {
    if (active) {
      if (Placement() == KR_DIALOG_WINDOW) {
        Activate();
      }
    } else if (!dialogs_->OwnsKeyboard()) {
      // The keyboard went to another window, not to the dialog itself.
      has_keyboard_ = false;
      ScheduleRefresh();
    }
  }

 private:
  enum class Published { kYes, kNoRoomYet, kRefused };

  [[nodiscard]] bool open() const { return id_ != 0; }

  // Null once the dialog is closing.
  [[nodiscard]] views::BubbleDialogModelHost* Host() {
    auto* widget = GetWidget();
    auto* host = widget && !widget->IsClosed()
                     ? views::BubbleDialogModelHost::FromDelegate(
                           widget->widget_delegate())
                     : nullptr;
    return host && host->model() ? host : nullptr;
  }

  [[nodiscard]] uint32_t Placement() {
    const auto* host = Host();
    switch (host ? host->GetModalType() : ui::mojom::ModalType::kNone) {
      case ui::mojom::ModalType::kWindow:
      case ui::mojom::ModalType::kSystem:
        return KR_DIALOG_WINDOW;
      case ui::mojom::ModalType::kChild:
        return KR_DIALOG_PAGE;
      case ui::mojom::ModalType::kNone:
        return KR_DIALOG_ANCHORED;
    }
  }

  // Empty while there's no room for the dialog, which a dialog over the whole
  // window doesn't need.
  [[nodiscard]] gfx::Rect Area(uint32_t placement) {
    if (placement == KR_DIALOG_ANCHORED) {
      const auto* host = Host();
      return dialogs_->AnchorArea(host ? host->GetAnchorRect() : gfx::Rect());
    }
    if (placement == KR_DIALOG_PAGE) {
      const auto* page =
          GetNativeView()->GetProperty(aura::client::kChildModalParentKey);
      return dialogs_->PageArea(page && *page ? (*page)->GetBoundsInScreen()
                                              : gfx::Rect());
    }
    return gfx::Rect();
  }

  [[nodiscard]] bool Open(bool activate) {
    if (!dialogs_ || !Host()) {
      return false;
    }
    if (Placement() == KR_DIALOG_WINDOW) {
      const auto weak = weak_factory_.GetWeakPtr();
      dialogs_->PresentWindow();
      if (!weak) {
        return true;
      }
      if (!dialogs_ || !Host()) {
        return false;
      }
    }
    has_keyboard_ =
        activate && GetWidget()->CanActivate() && dialogs_->OwnsKeyboard();
    id_ = dialogs_->Add(*this);
    if (Publish() != Published::kYes) {
      Withdraw();
      return false;
    }
    if (subscriptions_.empty()) {
      Observe();
    }
    if (delegate()) {
      delegate()->OnNativeWidgetVisibilityChanged(true);  // May delete `this`.
    }
    return true;
  }

  void Observe() {
    auto* host = Host();
    auto* contents = host->model()->contents();
    const auto changed = base::BindRepeating(
        [](base::WeakPtr<DialogNativeWidget> widget, ui::DialogModelField*) {
          if (widget) {
            widget->ScheduleRefresh();
          }
        },
        weak_factory_.GetWeakPtr());
    subscriptions_.push_back(contents->AddOnFieldAddedCallback(changed));
    subscriptions_.push_back(contents->AddOnFieldChangedCallback(changed));
    subscriptions_.push_back(
        host->AddButtonsChangedCallback(base::BindRepeating(
            &DialogNativeWidget::ScheduleRefresh, weak_factory_.GetWeakPtr())));
  }

  [[nodiscard]] Published Publish() {
    auto* host = Host();
    if (!dialogs_ || !host) {
      return Published::kRefused;
    }
    BrowserDialogs::Presentation presentation;
    presentation.placement = Placement();
    presentation.area = Area(presentation.placement);
    presentation.take_focus = has_keyboard_;
    if (presentation.area.IsEmpty() &&
        presentation.placement == KR_DIALOG_PAGE) {
      return Published::kNoRoomYet;
    }
    return dialogs_->Show(id_, *host, presentation) ? Published::kYes
                                                    : Published::kRefused;
  }

  // Several changes at once become one update.
  void ScheduleRefresh() {
    if (open() && !std::exchange(refresh_scheduled_, true)) {
      base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE, base::BindOnce(&DialogNativeWidget::RunScheduledRefresh,
                                    weak_factory_.GetWeakPtr()));
    }
  }

  void RunScheduledRefresh() {
    refresh_scheduled_ = false;
    Refresh();
  }

  void Refresh() {
    if (open() && Host() && Publish() == Published::kRefused) {
      Withdraw();
      DrawInBrowser();
    }
  }

  void Withdraw() {
    if (const auto id = std::exchange(id_, 0); id && dialogs_) {
      dialogs_->Remove(id);
    }
  }

  void LeaveToBrowser() {
    if (std::exchange(drawn_by_browser_, true)) {
      return;
    }
    if (const auto* parent = GetWidget() ? GetWidget()->parent() : nullptr) {
      BrowserDialogs::ApplyStyle(parent->GetNativeView());
    }
  }

  base::WeakPtr<BrowserDialogs> dialogs_;
  KrDialogId id_ = 0;  // Set while the interface shows the dialog.
  // Whether the dialog took the keyboard and its window still has it.
  bool has_keyboard_ = false;
  bool drawn_by_browser_ = false;
  bool refresh_scheduled_ = false;
  std::vector<base::CallbackListSubscription> subscriptions_;
  base::WeakPtrFactory<DialogNativeWidget> weak_factory_{this};
};

views::NativeWidget* CreateDialogWidget(
    const views::Widget::InitParams& params,
    views::internal::NativeWidgetDelegate* delegate) {
  auto* host = views::BubbleDialogModelHost::FromDelegate(params.delegate);
  if (host && params.parent &&
      host->GetModalType() != ui::mojom::ModalType::kSystem &&
      CanDescribeDialog(*host)) {
    if (auto* dialogs = BrowserDialogs::For(params.parent)) {
      return new DialogNativeWidget(delegate, *dialogs);
    }
  }
  if (params.parent && params.delegate && params.delegate->AsDialogDelegate()) {
    BrowserDialogs::ApplyStyle(params.parent);
  }
  return nullptr;
}

}  // namespace

void InstallDialogWidgets() {
  auto* views_delegate = views::ViewsDelegate::GetInstance();
  if (views_delegate->native_widget_factory().is_null()) {
    views_delegate->set_native_widget_factory(
        base::BindRepeating(&CreateDialogWidget));
  }
}

}  // namespace krypton_ui
