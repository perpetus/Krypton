// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/interface_keyboard.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/location.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/ui/krypton_ui/linux_parent.h"
#include "chrome/browser/ui/krypton_ui/native_window.h"
#include "chrome/browser/ui/krypton_ui/window_session.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "content/public/browser/web_contents.h"
#include "ui/aura/env.h"
#include "ui/views/controls/webview/webview.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"

namespace krypton_ui {
namespace {

bool HasModuleKeyboard(const WindowSession& session) {
  const auto* parent = session.linux_parent();
  return parent && parent->has_keyboard();
}

}  // namespace

InterfaceKeyboard::InterfaceKeyboard(BrowserView& view,
                                     const WindowSession& session)
    : view_(view), session_(session) {
  if (auto* manager = view.GetWidget()->GetFocusManager()) {
    focus_observation_.Observe(manager);
  }
}

InterfaceKeyboard::~InterfaceKeyboard() = default;

void InterfaceKeyboard::OnModuleKeyboardChanged() {
  ScheduleSync();
}

void InterfaceKeyboard::OnDidChangeFocus(views::View* before,
                                         views::View* now) {
  if (!now || !HasModuleKeyboard(*session_)) {
    return;
  }
  const auto* env = aura::Env::GetInstance();
  if (views::IsViewClass<views::WebView>(now) && !env->IsMouseButtonDown() &&
      !env->is_touch_down()) {
    // The browser focuses pages by itself, such as when a tab opens. The user
    // goes on typing in the interface.
    ScheduleSync();
    return;
  }
  // The user pressed into the page, or the browser opened a control of its own
  // to type in, such as its find bar.
  TakeFocusFromModule(view_->GetWidget());
}

void InterfaceKeyboard::OnFocusManagerDestroying(views::FocusManager* manager) {
  focus_observation_.Reset();
}

void InterfaceKeyboard::ScheduleSync() {
  if (!std::exchange(sync_scheduled_, true)) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&InterfaceKeyboard::Sync, weak_factory_.GetWeakPtr()));
  }
}

void InterfaceKeyboard::Sync() {
  sync_scheduled_ = false;
  auto* manager = focus_observation_.GetSource();
  const auto* widget = view_->GetWidget();
  if (!manager || !widget) {
    return;
  }
  if (HasModuleKeyboard(*session_)) {
    focus_owed_ = true;
    // Does nothing without a focused view, and keeps the one stored earlier.
    manager->StoreFocusedView(/*clear_native_focus=*/true);
    return;
  }
  // A window that isn't active gets its focus back when it is activated.
  if (!std::exchange(focus_owed_, false) || manager->GetFocusedView() ||
      !widget->GetTopLevelWidget()->IsActive()) {
    return;
  }
  const auto weak = weak_factory_.GetWeakPtr();
  if (!manager->RestoreFocusedView() && weak) {
    // Its tab closed in the meantime.
    if (auto* contents = view_->GetActiveWebContents()) {
      contents->Focus();
    }
  }
}

}  // namespace krypton_ui
