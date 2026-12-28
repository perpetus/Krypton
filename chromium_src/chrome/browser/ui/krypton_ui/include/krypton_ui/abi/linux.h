#ifndef KRYPTON_UI_ABI_LINUX_H_
#define KRYPTON_UI_ABI_LINUX_H_

#include "krypton_ui/abi/core/types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum KrLinuxWindowKind {
  KR_LINUX_WINDOW_WAYLAND = 1,
  KR_LINUX_WINDOW_X11 = 2
} KrLinuxWindowKind;

/* A host native parent on the creating UI thread's default GLib context.
 * Copy the record during the call. The handles inside it are borrowed from
 * the host under the lifetime rules below. Initialize unused fields to zero.
 */
typedef struct KrLinuxWindow {
  size_t struct_size;
  uint32_t kind; /* KrLinuxWindowKind, fixed for this shell */
  uint32_t flags; /* reserved, zero */
  /* Nonzero native-parent lifetime id. Use the same value for shells sharing
   * one live parent. Increase it on replacement even if addresses are reused.
   * At Wayland creation only, zero permits creating the shell model before
   * its first configure. Supply wayland_display and zero the role handles,
   * geometry, sibling and flags. Publish the first live parent afterwards.
   * X11 requires the prefix through x11_window; Wayland requires the whole
   * prefix through wayland_units_per_dip. Check with KR_HAS_FIELD. */
  uint64_t generation;
  /* Live parent XID on the X server selected by DISPLAY. X11 creation
   * returns KR_ERR_UNSUPPORTED until the X11 keyboard contract is added. */
  uint32_t x11_window;
  /* One system libwayland-client instance and connection shared by the host
   * and module. The host reads on a separate thread and dispatches its own
   * queue. Keep the display alive through kr_ui_shutdown (or module
   * teardown if it has no shutdown export). If kr_ui_shutdown fails, a thread
   * of the module may still use the display, for example because the
   * compositor stopped answering. The host then never disconnects it and lets
   * the end of the process close it. */
  void* wayland_display;      /* wl_display* */
  void* wayland_surface;      /* wl_surface* */
  void* wayland_xdg_surface;  /* xdg_surface* */
  void* wayland_xdg_toplevel; /* xdg_toplevel* */
  /* Current effective xdg window geometry in wl_surface-local logical pixels,
   * including its origin relative to the surface. Use a positive size. */
  KrRect wayland_window_geometry;
  /* wl_surface-local units per DIP of KrWindowState, positive.
   * 1 unless desktop text scaling applies. */
  float wayland_units_per_dip;
  /* Optional stable stacking marker. Supply a permanent empty host
   * subsurface of this parent once per generation, outside frame playback.
   * The host queues page layers below it; the module places chrome directly
   * above it or its own lower sibling. Host bubbles can stay above chrome.
   * NULL means the host has supplied no marker. */
  void* wayland_topmost_sibling; /* wl_surface* */
} KrLinuxWindow;

enum KrLinuxKeyboardFlags {
  /* Zero leaves keys, shortcuts and text input with the page. */
  KR_LINUX_KEYBOARD_CHROME = 1u << 0,
  /* Chrome needs text-input-v3 for its active editor. Requires CHROME. */
  KR_LINUX_KEYBOARD_TEXT_INPUT = 1u << 1
};

enum KrLinuxKeyFlags {
  KR_LINUX_KEY_SHIFT = 1u << 0,
  KR_LINUX_KEY_CONTROL = 1u << 1,
  KR_LINUX_KEY_ALT = 1u << 2,
  KR_LINUX_KEY_SUPER = 1u << 3,
  KR_LINUX_KEY_ALT_GRAPH = 1u << 4,
  KR_LINUX_KEY_REPEAT = 1u << 5
};

/* Linux payload for KrBrowser.unhandled_key. A resolved key press for host
 * shortcut matching. Never use it for text insertion, IME or a synthetic
 * native event. Use KR_HAS_FIELD before reading any optional tail. */
typedef struct KrLinuxKeyPress {
  size_t struct_size;
  /* Physical evdev code. The host resolves it with its own layout engine,
   * independent of the arrival order on the two Wayland queues. Zero only
   * when the event has no physical code, such as for some virtual keyboards. */
  uint32_t evdev_code;
  uint32_t flags; /* KrLinuxKeyFlags */
  uint32_t keysym; /* XKB fallback when evdev_code is zero */
} KrLinuxKeyPress;

/* Keys that can act on the window while the page has the keyboard. */
typedef enum KrLinuxWindowKey {
  KR_LINUX_WINDOW_KEY_CONTROL = 1,
  KR_LINUX_WINDOW_KEY_TAB = 2,
  KR_LINUX_WINDOW_KEY_ENTER = 3,
  KR_LINUX_WINDOW_KEY_ESCAPE = 4,
  KR_LINUX_WINDOW_KEY_F6 = 5,
  KR_LINUX_WINDOW_KEY_LEFT = 6,
  KR_LINUX_WINDOW_KEY_RIGHT = 7,
  KR_LINUX_WINDOW_KEY_UP = 8,
  KR_LINUX_WINDOW_KEY_DOWN = 9
} KrLinuxWindowKey;

/* `text.data` is NULL when the clipboard holds no text or its owner didn't
 * answer. Valid for the length of the call. */
typedef void(KR_UI_CALL* KrLinuxTextFn)(void* context, KrStr text);

/* What a Linux host does for the module's whole process. A compositor may tell
 * only one wl_data_device of a client about the clipboard and about drags, and
 * pages need that one. So a module with this record creates none of its own.
 * UI thread only, until kr_ui_shutdown returns. */
typedef struct KrLinuxHost {
  size_t struct_size;
  void* self;
  /* Differs after every change of the clipboard. Zero while it has no text. */
  uint64_t(KR_UI_CALL* clipboard_revision)(void* self);
  /* Calls `receive` once, during this call or later. The program that owns the
   * clipboard can take its time, so the host never waits for it. */
  void(KR_UI_CALL* read_clipboard_text)(void* self,
                                        KrLinuxTextFn receive,
                                        void* context);
  void(KR_UI_CALL* write_clipboard_text)(void* self, KrStr text);
} KrLinuxHost;

/* What a Linux host asks of the module. `shell` is KrShellUI.self. */
typedef struct KrLinuxModule {
  size_t struct_size;
  /* Offers a key before the page and the browser's shortcuts get it: presses
   * while the page has the keyboard, and every release. `key` is a
   * KrLinuxWindowKey and `flags` are KrLinuxKeyFlags. True uses a press up,
   * with its repeats and its release. The result for a release is ignored. */
  bool(KR_UI_CALL* window_key)(void* shell,
                               uint32_t key,
                               uint32_t flags,
                               bool pressed);
  /* Where one of the module's surfaces starts on `wayland_surface`, in its
   * logical pixels. The host needs it for a drag over that surface. False when
   * the surface isn't part of the shell's window. */
  bool(KR_UI_CALL* surface_origin)(void* shell,
                                   void* surface, /* wl_surface* */
                                   float* x,
                                   float* y);
  /* Whether the desktop asks programs for less motion. */
  void(KR_UI_CALL* set_reduced_motion)(bool reduced);
} KrLinuxModule;

/* Optional export. Call it once, before the first kr_ui_create. The module
 * copies `host` and fills the part of `module` that struct_size covers. */
KR_UI_API KrResult KR_UI_CALL kr_ui_connect_linux(const KrLinuxHost* host,
                                                  KrLinuxModule* module);
typedef KrResult(KR_UI_CALL* KrUiConnectLinuxFn)(const KrLinuxHost* host,
                                                 KrLinuxModule* module);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* KRYPTON_UI_ABI_LINUX_H_ */
