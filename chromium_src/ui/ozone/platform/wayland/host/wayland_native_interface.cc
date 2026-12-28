// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "ui/ozone/platform/wayland/host/wayland_native_interface.h"

#include "base/functional/bind.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/task/sequenced_task_runner.h"
#include "ui/events/event.h"
#include "ui/ozone/platform/wayland/host/wayland_connection.h"
#include "ui/ozone/platform/wayland/host/wayland_surface.h"
#include "ui/ozone/platform/wayland/host/wayland_toplevel_window.h"
#include "ui/ozone/platform/wayland/host/wayland_window_manager.h"
#include "ui/ozone/platform/wayland/host/xdg_toplevel.h"

namespace ui {
namespace {

// Never reused in the process, so an old request can't reach a new role.
uint64_t NextGeneration() {
  static uint64_t last = 0;
  return ++last;
}

}  // namespace

WaylandNativeInterface::WaylandNativeInterface(WaylandToplevelWindow* window,
                                               WaylandConnection* connection)
    : window_(window), connection_(connection) {
  SetNativeInterfaceExtension(window, this);
}

WaylandNativeInterface::~WaylandNativeInterface() {
  SetNativeInterfaceExtension(window_, nullptr);
  observers_.Notify(&Observer::OnNativeInterfaceDestroying);
  // They don't remove themselves from a window that is gone.
  observers_.Clear();
}

void WaylandNativeInterface::OnConfigured() {
  if (generation_ || !window_->xdg_toplevel()) {
    return;
  }
  generation_ = NextGeneration();
  // The window sends this geometry with its first frame, which comes later.
  const auto& state = window_->applied_state();
  geometry_ = gfx::Rect(window_->GetWindowGeometryOriginInWaylandDIP(state),
                        state.geometry_size_dip);
  units_per_dip_ = state.ui_scale;
  if (!observers_.empty()) {
    CreateCeiling();
    NotifyParentChanged();
  }
}

void WaylandNativeInterface::OnGeometrySent(const gfx::Rect& geometry,
                                            float units_per_dip) {
  if (geometry == geometry_ && units_per_dip == units_per_dip_) {
    return;
  }
  geometry_ = geometry;
  units_per_dip_ = units_per_dip;
  if (!generation_ || geometry_notification_pending_ || observers_.empty()) {
    return;
  }
  // This runs while a page frame is played back. The library may lay out its
  // surfaces and ask for a commit, so it hears about it afterwards.
  geometry_notification_pending_ = true;
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&WaylandNativeInterface::NotifyParentChanged,
                                weak_ptr_factory_.GetWeakPtr()));
}

void WaylandNativeInterface::OnParentCommitted() {
  commit_pending_ = false;
}

void WaylandNativeInterface::Withdraw() {
  if (!generation_) {
    return;
  }
  // The library gives its surfaces up inside this call, so the objects it was
  // lent have to stay as they are until it returns.
  observers_.Notify(&Observer::OnNativeInterfaceParentChanged, nullptr);
  generation_ = 0;
  commit_pending_ = false;
  geometry_notification_pending_ = false;
  weak_ptr_factory_.InvalidateWeakPtrs();
  SetKeyboardOwner(nullptr);
  page_keys_.clear();
}

bool WaylandNativeInterface::AcceptsPageKey(const KeyEvent& event) {
  const DomCode code = event.code();
  if (event.type() == EventType::kKeyReleased) {
    const bool accepted = page_keys_.erase(code) > 0;
    OfferKey(event);
    return accepted;
  }
  const auto key = page_keys_.find(code);
  if (event.is_repeat() && key != page_keys_.end()) {
    return key->second;
  }
  if (has_keyboard()) {
    // Its release belongs to the library even if the page has the keyboard by
    // then.
    page_keys_.erase(code);
    return false;
  }
  // Menus and bubbles of the browser get their keys first.
  if (connection_->window_manager()->GetCurrentKeyboardFocusedWindow() ==
          window_ &&
      !window_->active_bubble()) {
    const auto weak_this = weak_ptr_factory_.GetWeakPtr();
    const bool used = OfferKey(event);
    if (!weak_this) {
      return false;
    }
    if (used) {
      page_keys_.erase(code);
      return false;
    }
  }
  if (event.is_repeat()) {
    return false;
  }
  page_keys_.insert_or_assign(code, true);
  return true;
}

// static
WaylandWindow* WaylandNativeInterface::FindWindow(WaylandConnection* connection,
                                                  wl_surface* surface,
                                                  gfx::Vector2dF& origin) {
  for (WaylandWindow* window : connection->window_manager()->GetAllWindows()) {
    auto* native_interface = window->native_interface();
    if (!native_interface) {
      continue;
    }
    for (Observer& observer : native_interface->observers_) {
      if (const auto found = observer.FindNativeInterfaceSurface(surface)) {
        origin = *found;
        return window;
      }
    }
  }
  return nullptr;
}

// static
void WaylandNativeInterface::OnInterfacePressed(WaylandConnection* connection) {
  // An open menu holds the pointer grab, and closes when it loses it.
  auto* manager = connection->window_manager();
  if (auto* grabber = manager->located_events_grabber()) {
    manager->UngrabLocatedEvents(grabber);
  }
  // A bubble closes, if it does so at all, when its window is active again.
  // Closing the menu can have changed the focused window, so ask only now.
  if (auto* focused = manager->GetCurrentKeyboardFocusedWindow()) {
    auto* window = focused->GetRootParentWindow();
    if (window->active_bubble()) {
      window->ActivateBubble(nullptr);
    }
  }
}

void WaylandNativeInterface::AddNativeInterfaceObserver(Observer* observer) {
  observers_.AddObserver(observer);
  if (generation_) {
    CreateCeiling();
  }
}

void WaylandNativeInterface::RemoveNativeInterfaceObserver(Observer* observer) {
  if (keyboard_owner_ == observer) {
    SetKeyboardOwner(nullptr);
  }
  observers_.RemoveObserver(observer);
}

NativeInterfaceParent WaylandNativeInterface::GetNativeInterfaceParent() const {
  NativeInterfaceParent parent;
  parent.display = connection_->display();
  if (!generation_) {
    return parent;
  }
  parent.generation = generation_;
  parent.surface = window_->root_surface()->surface();
  parent.xdg_surface = window_->xdg_toplevel()->xdg_surface();
  parent.xdg_toplevel = window_->xdg_toplevel()->wl_object();
  parent.page_ceiling = ceiling_surface_.get();
  parent.geometry = geometry_;
  parent.units_per_dip = units_per_dip_;
  return parent;
}

void WaylandNativeInterface::RequestNativeInterfaceCommit(uint64_t generation) {
  if (!generation_ || generation != generation_ || commit_pending_) {
    return;
  }
  commit_pending_ = true;
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&WaylandNativeInterface::CommitParent,
                                weak_ptr_factory_.GetWeakPtr()));
}

void WaylandNativeInterface::SetNativeInterfaceKeyboard(
    Observer* observer,
    uint64_t generation,
    NativeInterfaceKeyboard keyboard) {
  if (!generation_ || generation != generation_) {
    return;
  }
  switch (keyboard) {
    case NativeInterfaceKeyboard::kInterface: {
      // Two shells of the same window can follow each other.
      Observer* const previous = keyboard_owner_;
      SetKeyboardOwner(observer);
      if (previous && previous != observer) {
        previous->OnNativeInterfaceKeyboardTaken(generation);
      }
      break;
    }
    case NativeInterfaceKeyboard::kPage:
      if (keyboard_owner_ == observer) {
        SetKeyboardOwner(nullptr);
      }
      break;
  }
}

bool WaylandNativeInterface::HasNativeInterfaceKeyboard(
    const Observer* observer) const {
  return keyboard_owner_ && keyboard_owner_ == observer;
}

void WaylandNativeInterface::TakeNativeInterfaceKeyboard() {
  if (Observer* const previous = keyboard_owner_) {
    SetKeyboardOwner(nullptr);
    previous->OnNativeInterfaceKeyboardTaken(generation_);
  }
}

void WaylandNativeInterface::CreateCeiling() {
  if (ceiling_surface_) {
    return;
  }
  ceiling_surface_ = connection_->CreateSurface();
  // A new child surface is the topmost, so this one goes above every page layer
  // there is. Later page layers are put below it when they are created.
  ceiling_subsurface_.reset(wl_subcompositor_get_subsurface(
      connection_->subcompositor(), ceiling_surface_.get(),
      window_->root_surface()->surface()));
}

void WaylandNativeInterface::NotifyParentChanged() {
  geometry_notification_pending_ = false;
  if (!generation_) {
    return;
  }
  const NativeInterfaceParent parent = GetNativeInterfaceParent();
  observers_.Notify(&Observer::OnNativeInterfaceParentChanged, &parent);
}

void WaylandNativeInterface::CommitParent() {
  // A page frame came first and took the library's changes along.
  if (!commit_pending_) {
    return;
  }
  commit_pending_ = false;
  // Without a buffer the window isn't shown yet, and committing it would break
  // the first configure. The first page frame commits it.
  if (window_->xdg_toplevel() && window_->root_surface()->has_buffer()) {
    window_->root_surface()->Commit(/*flush=*/true);
  }
}

bool WaylandNativeInterface::OfferKey(const KeyEvent& event) {
  for (Observer& observer : observers_) {
    if (observer.OnNativeInterfaceKey(event)) {
      return true;
    }
  }
  return false;
}

void WaylandNativeInterface::SetKeyboardOwner(Observer* owner) {
  const bool had_keyboard = has_keyboard();
  if (had_keyboard == !!owner) {
    keyboard_owner_ = owner;
    return;
  }

  auto* manager = connection_->window_manager();
  // One client may enable text input only once per seat, so the page's editor
  // is switched off while the library has the keyboard.
  const bool uses_text_input_focus = connection_->SupportsTextInputFocus();
  WaylandWindow* focused = uses_text_input_focus
                               ? manager->GetCurrentTextInputFocusedWindow()
                               : manager->GetCurrentKeyboardFocusedWindow();
  if (focused && focused->GetRootParentWindow() != window_) {
    focused = nullptr;
  }
  const auto set_page_text_input = [&](bool enabled) {
    if (!focused) {
      return;
    }
    if (uses_text_input_focus) {
      focused->OnTextInputFocusChanged(enabled);
    } else {
      focused->OnKeyboardFocusChanged(enabled);
    }
  };

  if (owner) {
    set_page_text_input(false);
    keyboard_owner_ = owner;
    // A key held across the change stops repeating in the page, but its release
    // still goes there.
    for (auto& [code, may_repeat] : page_keys_) {
      may_repeat = false;
    }
  } else {
    keyboard_owner_ = nullptr;
    set_page_text_input(true);
  }
  connection_->Flush();
}

}  // namespace ui
