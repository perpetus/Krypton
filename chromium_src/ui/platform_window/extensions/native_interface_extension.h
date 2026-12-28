// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef UI_PLATFORM_WINDOW_EXTENSIONS_NATIVE_INTERFACE_EXTENSION_H_
#define UI_PLATFORM_WINDOW_EXTENSIONS_NATIVE_INTERFACE_EXTENSION_H_

#include <cstdint>
#include <optional>

#include "base/component_export.h"
#include "base/memory/raw_ptr_exclusion.h"
#include "base/observer_list_types.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/vector2d_f.h"

struct wl_display;
struct wl_surface;
struct xdg_surface;
struct xdg_toplevel;

namespace ui {

class KeyEvent;
class PlatformWindow;

// A window's own Wayland objects, lent to an interface library that draws
// child surfaces and popups of the same window over the same connection.
//
// The library borrows them. They stay valid until observers are told that the
// parent is gone.
struct COMPONENT_EXPORT(PLATFORM_WINDOW) NativeInterfaceParent {
  // Identifies one lifetime of the window's xdg role, and grows with every new
  // one in the process. Zero while the window has none, or none that the
  // compositor has configured; only `display` is set then.
  uint64_t generation = 0;

  // RAW_PTR_EXCLUSION: owned by libwayland-client, which PartitionAlloc doesn't
  // manage.
  RAW_PTR_EXCLUSION wl_display* display = nullptr;
  RAW_PTR_EXCLUSION wl_surface* surface = nullptr;
  RAW_PTR_EXCLUSION ::xdg_surface* xdg_surface = nullptr;
  RAW_PTR_EXCLUSION ::xdg_toplevel* xdg_toplevel = nullptr;
  // An empty child surface that stays above every layer of the page and below
  // the browser's own bubbles.
  RAW_PTR_EXCLUSION wl_surface* page_ceiling = nullptr;

  // The window geometry in `surface`'s own logical pixels.
  gfx::Rect geometry;
  // `surface`'s logical pixels per DIP. Differs from 1 only with a text scale.
  float units_per_dip = 1;
};

// Who receives the window's keys. The compositor always sends them to the
// window's surface, so the browser and the library have to agree.
enum class NativeInterfaceKeyboard {
  // The browser: pages, their text input and the browser's shortcuts.
  kPage,
  // The library. The browser's shortcuts and text input rest.
  kInterface,
};

// Lets an interface library draw in a toplevel window. UI thread only.
class COMPONENT_EXPORT(PLATFORM_WINDOW) NativeInterfaceExtension {
 public:
  class COMPONENT_EXPORT(PLATFORM_WINDOW) Observer
      : public base::CheckedObserver {
   public:
    // The first configure of a role, a new geometry or scale, or, with null,
    // the end of the role. Null arrives while the objects are still valid and
    // must be handled before returning.
    virtual void OnNativeInterfaceParentChanged(
        const NativeInterfaceParent* parent) = 0;
    // The browser, or another observer, took the keyboard that this observer
    // held in `generation`. Can arrive inside any call to the window.
    virtual void OnNativeInterfaceKeyboardTaken(uint64_t generation) = 0;
    // The window is going away, after it told that the parent is gone. The
    // observer must not touch it again, not even to remove itself.
    virtual void OnNativeInterfaceDestroying() = 0;
    // A press that the page is about to get, or any release. True uses a press
    // up, and the page then gets neither its repeats nor its release. The
    // result for a release is ignored. The window can be gone afterwards.
    virtual bool OnNativeInterfaceKey(const KeyEvent& event) = 0;
    // Where `surface`, one of the library's, starts on the window's own
    // surface, in that surface's logical pixels. Empty when it isn't part of
    // the window.
    virtual std::optional<gfx::Vector2dF> FindNativeInterfaceSurface(
        wl_surface* surface) = 0;
  };

  // Observers aren't told about the present state; GetNativeInterfaceParent()
  // returns it.
  virtual void AddNativeInterfaceObserver(Observer* observer) = 0;
  // Also returns the keyboard to the page if `observer` holds it.
  virtual void RemoveNativeInterfaceObserver(Observer* observer) = 0;

  virtual NativeInterfaceParent GetNativeInterfaceParent() const = 0;

  // Commits the window's surface soon, once for any number of calls, so that
  // the order and place of its child surfaces take effect without a new frame
  // from the page. Requests for an earlier generation are ignored.
  virtual void RequestNativeInterfaceCommit(uint64_t generation) = 0;

  // Moves the window's keys. Takes effect before returning. Only the observer
  // that has the keyboard can return it, and only for the present generation.
  virtual void SetNativeInterfaceKeyboard(Observer* observer,
                                          uint64_t generation,
                                          NativeInterfaceKeyboard keyboard) = 0;
  virtual bool HasNativeInterfaceKeyboard(const Observer* observer) const = 0;
  // Returns the keys to the page, whoever has them.
  virtual void TakeNativeInterfaceKeyboard() = 0;

 protected:
  virtual ~NativeInterfaceExtension();

  // Sets the pointer to the extension as a property of the PlatformWindow.
  void SetNativeInterfaceExtension(PlatformWindow* window,
                                   NativeInterfaceExtension* extension);
};

// Null when `window`'s platform can't host an interface library.
COMPONENT_EXPORT(PLATFORM_WINDOW)
NativeInterfaceExtension* GetNativeInterfaceExtension(
    const PlatformWindow& window);

// An interface library that couldn't stop may still use the connection from a
// thread of its own. The connection then stays open until the process exits.
COMPONENT_EXPORT(PLATFORM_WINDOW) void KeepNativeInterfaceConnection();
COMPONENT_EXPORT(PLATFORM_WINDOW) bool KeepsNativeInterfaceConnection();

}  // namespace ui

#endif  // UI_PLATFORM_WINDOW_EXTENSIONS_NATIVE_INTERFACE_EXTENSION_H_
