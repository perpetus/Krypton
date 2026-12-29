// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_DIALOG_NATIVE_WIDGET_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_DIALOG_NATIVE_WIDGET_H_

namespace krypton_ui {

// From now on, the interface of a window draws the dialogs that Chromium
// describes with a ui::DialogModel. The dialogs that it can't draw keep
// Chromium's window and take on the interface's colors.
void InstallDialogWidgets();

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_DIALOG_NATIVE_WIDGET_H_
