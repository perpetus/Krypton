// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "ui/platform_window/extensions/native_interface_extension.h"

#include "ui/base/class_property.h"
#include "ui/platform_window/platform_window.h"

DEFINE_UI_CLASS_PROPERTY_TYPE(ui::NativeInterfaceExtension*)

namespace ui {

DEFINE_UI_CLASS_PROPERTY_KEY(NativeInterfaceExtension*,
                             kNativeInterfaceExtensionKey,
                             nullptr)

namespace {
bool g_keep_connection = false;
}  // namespace

NativeInterfaceExtension::~NativeInterfaceExtension() = default;

void NativeInterfaceExtension::SetNativeInterfaceExtension(
    PlatformWindow* window,
    NativeInterfaceExtension* extension) {
  window->SetProperty(kNativeInterfaceExtensionKey, extension);
}

NativeInterfaceExtension* GetNativeInterfaceExtension(
    const PlatformWindow& window) {
  return window.GetProperty(kNativeInterfaceExtensionKey);
}

void KeepNativeInterfaceConnection() {
  g_keep_connection = true;
}

bool KeepsNativeInterfaceConnection() {
  return g_keep_connection;
}

}  // namespace ui
