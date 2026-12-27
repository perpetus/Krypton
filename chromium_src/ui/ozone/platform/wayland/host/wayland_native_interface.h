// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef UI_OZONE_PLATFORM_WAYLAND_HOST_WAYLAND_NATIVE_INTERFACE_H_
#define UI_OZONE_PLATFORM_WAYLAND_HOST_WAYLAND_NATIVE_INTERFACE_H_

#include <cstdint>

#include "base/containers/flat_map.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/observer_list.h"
#include "ui/events/keycodes/dom/dom_code.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/ozone/platform/wayland/common/wayland_object.h"
#include "ui/platform_window/extensions/native_interface_extension.h"

namespace ui {

class WaylandConnection;
class WaylandToplevelWindow;

// The part of a toplevel window that an interface library draws in: its lent
// Wayland objects, the order of page and interface surfaces, commits between
// page frames, and whose turn it is on the keyboard.
class WaylandNativeInterface final : public NativeInterfaceExtension {
 public:
  WaylandNativeInterface(WaylandToplevelWindow* window,
                         WaylandConnection* connection);
  WaylandNativeInterface(const WaylandNativeInterface&) = delete;
  WaylandNativeInterface& operator=(const WaylandNativeInterface&) = delete;
  ~WaylandNativeInterface() override;

  // The window handled a configure of its present role. Lends the window if
  // this was the role's first.
  void OnConfigured();
  // The window sent `geometry`, in its surface's logical pixels, of which
  // `units_per_dip` make one DIP.
  void OnGeometrySent(const gfx::Rect& geometry, float units_per_dip);
  // The window's surface was committed with a page frame.
  void OnParentCommitted();
  // The window is about to give up its role.
  void Withdraw();

  // The surface that page layers go below, or null without a library.
  wl_surface* page_ceiling() const { return ceiling_surface_.get(); }

  // Whether the library, not the browser, receives this window's keys and text.
  bool has_keyboard() const { return !!keyboard_owner_; }

  // Whether the browser should handle this key event. It handles the release
  // of a key exactly when it handled the press.
  bool AcceptsPageKey(DomCode code, bool pressed, bool repeat);

  // A surface of the library took a pointer press. Ends what a press elsewhere
  // in the browser ends: its own open menus and bubbles.
  static void OnInterfacePressed(WaylandConnection* connection);

  // NativeInterfaceExtension:
  void AddNativeInterfaceObserver(Observer* observer) override;
  void RemoveNativeInterfaceObserver(Observer* observer) override;
  NativeInterfaceParent GetNativeInterfaceParent() const override;
  void RequestNativeInterfaceCommit(uint64_t generation) override;
  void SetNativeInterfaceKeyboard(Observer* observer,
                                  uint64_t generation,
                                  NativeInterfaceKeyboard keyboard) override;
  bool HasNativeInterfaceKeyboard(const Observer* observer) const override;
  void TakeNativeInterfaceKeyboard() override;

 private:
  void CreateCeiling();
  void NotifyParentChanged();
  void CommitParent();
  void SetKeyboardOwner(Observer* owner);

  const raw_ptr<WaylandToplevelWindow> window_;
  const raw_ptr<WaylandConnection> connection_;
  base::ObserverList<Observer> observers_;

  // Zero while nothing is lent.
  uint64_t generation_ = 0;
  gfx::Rect geometry_;
  float units_per_dip_ = 1;
  bool geometry_notification_pending_ = false;

  wl::Object<wl_surface> ceiling_surface_;
  wl::Object<wl_subsurface> ceiling_subsurface_;

  // Set from a commit request until any commit of the window's surface.
  bool commit_pending_ = false;

  // The observer whose library holds the keyboard, or null for the page.
  raw_ptr<Observer> keyboard_owner_ = nullptr;
  // Keys the browser saw go down, and whether they may still repeat there.
  base::flat_map<DomCode, bool> page_keys_;

  base::WeakPtrFactory<WaylandNativeInterface> weak_ptr_factory_{this};
};

}  // namespace ui

#endif  // UI_OZONE_PLATFORM_WAYLAND_HOST_WAYLAND_NATIVE_INTERFACE_H_
