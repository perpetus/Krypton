// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_INTERFACE_KEYBOARD_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_INTERFACE_KEYBOARD_H_

#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "ui/views/focus/focus_manager.h"

class BrowserView;

namespace krypton_ui {

class WindowSession;

// Keeps the browser's focus and the module's keyboard from claiming the same
// keys. On Windows the system does this: the module's surfaces are windows,
// and focusing one blurs the page. A Wayland compositor knows only the
// browser's surface, so nothing blurs the page unless this does.
//
// While the module has the keyboard, no view of the browser is focused. When it
// gives the keyboard back, the view that had the focus has it again.
class InterfaceKeyboard final : public views::FocusChangeListener {
 public:
  // `session` has a window and outlives this object.
  InterfaceKeyboard(BrowserView& view, const WindowSession& session);
  InterfaceKeyboard(const InterfaceKeyboard&) = delete;
  InterfaceKeyboard& operator=(const InterfaceKeyboard&) = delete;
  ~InterfaceKeyboard() override;

  // The module took or returned the keyboard. Only schedules, because this
  // arrives inside a call from the module.
  void OnModuleKeyboardChanged();

 private:
  // views::FocusChangeListener:
  void OnDidChangeFocus(views::View* before, views::View* now) override;
  void OnFocusManagerDestroying(views::FocusManager* manager) override;

  void ScheduleSync();
  void Sync();

  const raw_ref<BrowserView> view_;
  const raw_ref<const WindowSession> session_;
  base::ScopedObservation<views::FocusManager, views::FocusChangeListener>
      focus_observation_{this};
  bool sync_scheduled_ = false;
  // Whether the focus is due back once the module has returned the keyboard.
  bool focus_owed_ = false;
  base::WeakPtrFactory<InterfaceKeyboard> weak_factory_{this};
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_INTERFACE_KEYBOARD_H_
