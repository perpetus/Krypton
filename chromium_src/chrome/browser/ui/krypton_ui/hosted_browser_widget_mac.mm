// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/hosted_browser_widget.h"

namespace krypton_ui {

// Profiles can't share a window here yet: a child widget is a window of its
// own on macOS, so this needs a version of hosted_browser_widget_aura.cc on top
// of BrowserNativeWidgetMac. Nothing asks for one until the interface module
// draws windows on macOS (Module::DrawsWindows()).
BrowserNativeWidget* CreateHostedBrowserNativeWidget(BrowserWidget* widget,
                                                     BrowserView* view) {
  return nullptr;
}

void SetHostedWidgetPresented(views::Widget* widget, bool presented) {}

bool HostedWidgetWasShown(views::Widget* widget) {
  return false;
}

void SetHostedWidgetActive(views::Widget* widget, bool active) {}

}  // namespace krypton_ui
