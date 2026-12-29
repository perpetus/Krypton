// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include <algorithm>
#include <array>
#include <utility>

#include "chrome/browser/ui/krypton_ui/linux_window.h"
#include "chrome/browser/ui/krypton_ui/native_window.h"
#include "krypton_ui/abi/linux.h"
#include "ui/aura/window.h"
#include "ui/aura/window_tree_host.h"
#include "ui/base/buildflags.h"
#include "ui/events/base_event_utils.h"
#include "ui/events/event.h"
#include "ui/events/keycodes/dom/keycode_converter.h"
#include "ui/events/ozone/layout/keyboard_layout_engine.h"
#include "ui/events/ozone/layout/keyboard_layout_engine_manager.h"
#include "ui/platform_window/extensions/native_interface_extension.h"
#include "ui/views/widget/widget.h"

#if BUILDFLAG(USE_XKBCOMMON)
#include "ui/events/ozone/layout/xkb/xkb_keyboard_layout_engine.h"
#endif

namespace krypton_ui {
namespace {

ui::EventFlags EventFlagsOf(const KrLinuxKeyPress& press) {
  constexpr std::array<std::pair<uint32_t, ui::EventFlags>, 6> kFlags = {{
      {KR_LINUX_KEY_SHIFT, ui::EF_SHIFT_DOWN},
      {KR_LINUX_KEY_CONTROL, ui::EF_CONTROL_DOWN},
      {KR_LINUX_KEY_ALT, ui::EF_ALT_DOWN},
      {KR_LINUX_KEY_SUPER, ui::EF_COMMAND_DOWN},
      {KR_LINUX_KEY_ALT_GRAPH, ui::EF_ALTGR_DOWN},
      {KR_LINUX_KEY_REPEAT, ui::EF_IS_REPEAT},
  }};
  ui::EventFlags result = ui::EF_NONE;
  for (const auto& [from, to] : kFlags) {
    if (press.flags & from) {
      result |= to;
    }
  }
  return result;
}

ui::DomCode PhysicalKeyOf(const KrLinuxKeyPress& press,
                          const ui::KeyboardLayoutEngine& layout) {
  if (press.evdev_code) {
    return ui::KeycodeConverter::EvdevCodeToDomCode(
        static_cast<int>(press.evdev_code));
  }
#if BUILDFLAG(USE_XKBCOMMON)
  // A virtual keyboard sent a symbol. Find a key that has it in this layout.
  if (KR_HAS_FIELD(&press, KrLinuxKeyPress, keysym)) {
    return static_cast<const ui::XkbKeyboardLayoutEngine&>(layout)
        .GetDomCodeByKeysym(press.keysym, /*modifiers=*/std::nullopt);
  }
#endif
  return ui::DomCode::NONE;
}

}  // namespace

void* NativeWindowFor(const views::Widget* widget) {
  const auto window = widget ? widget->GetNativeWindow() : nullptr;
  return window && window->GetHost()
             ? NativeWindowFromId(window->GetHost()->GetAcceleratedWidget())
             : nullptr;
}

std::optional<gfx::Point> ReadNativeClientOrigin(const views::Widget* widget) {
  // A profile's widget is a child that covers exactly the frame's client area.
  const auto* frame = widget ? widget->GetTopLevelWidget() : nullptr;
  if (!frame) {
    return std::nullopt;
  }
  const auto insets = FrameInsetsOf(NativeWindowFor(frame));
  return frame->GetWindowBoundsInScreen().origin() +
         gfx::Vector2d(insets.left(), insets.top());
}

gfx::Rect WindowBoundsForClient(const views::Widget* widget,
                                const gfx::Rect& client) {
  // A profile's widget is a child without a frame of its own.
  auto result = client;
  if (widget && widget->GetTopLevelWidget() == widget) {
    result.Inset(-FrameInsetsOf(NativeWindowFor(widget)));
  }
  return result;
}

void TakeFocusFromModule(const views::Widget* widget) {
  // The compositor knows only the browser's surface, so nobody but the browser
  // itself can move the keys here.
  if (auto* window = InterfaceOf(NativeWindowFor(widget))) {
    window->TakeNativeInterfaceKeyboard();
  }
}

bool OwnsForegroundWindow(const views::Widget* widget) {
  if (!widget) {
    return false;
  }
  return widget->IsActive() ||
         std::ranges::any_of(
             views::Widget::GetAllOwnedWidgets(widget->GetNativeView()),
             [](const views::Widget* owned) { return owned->IsActive(); });
}

bool KeepAboveWindow(const views::Widget* widget, void* window) {
  // The module opens videos in their own app here instead.
  return false;
}

std::optional<ui::KeyEvent> KeyPressFromModule(const void* native_message) {
  const auto& press = *static_cast<const KrLinuxKeyPress*>(native_message);
  const auto* layout =
      ui::KeyboardLayoutEngineManager::GetKeyboardLayoutEngine();
  if (!KR_HAS_FIELD(&press, KrLinuxKeyPress, flags) || !layout) {
    return std::nullopt;
  }
  // The browser's own layout decides what the key means, exactly as it does for
  // keys that arrive at the browser first.
  const auto code = PhysicalKeyOf(press, *layout);
  const auto flags = EventFlagsOf(press);
  ui::DomKey key;
  ui::KeyboardCode key_code;
  if (code == ui::DomCode::NONE ||
      !layout->Lookup(code, flags, &key, &key_code)) {
    return std::nullopt;
  }
  return ui::KeyEvent(ui::EventType::kKeyPressed, key_code, code, flags, key,
                      ui::EventTimeForNow());
}

void SetFrameCorners(const views::Widget* widget, FrameCorners corners) {
  // LinuxFrameView draws the frame, corners included.
}

bool SetFrameDark(const views::Widget* widget, bool dark) {
  return false;
}

bool SetFrameMaterial(const views::Widget* widget, FrameMaterial material) {
  return !HasNativeFrameMaterial(material);
}

}  // namespace krypton_ui
