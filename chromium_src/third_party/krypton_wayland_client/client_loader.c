/* Copyright 2026 The Krypton Authors
 * Use of this source code is governed by the GPL-3.0 license in LICENSE.
 */

#include "third_party/krypton_wayland_client/client_loader.h"

#include <dlfcn.h>
#include <errno.h>
#include <pthread.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

#include "wayland-client-core.h"

#define HIDDEN __attribute__((visibility("hidden")))

#define KRYPTON_WL_FUNCTION(index, name) #name,
#define KRYPTON_WL_CONNECT_FUNCTION(index, name) #name,
static const char* const kNames[] = {
#include "third_party/krypton_wayland_client/client_functions.inc"
};
#undef KRYPTON_WL_FUNCTION
#undef KRYPTON_WL_CONNECT_FUNCTION

enum { kCount = sizeof(kNames) / sizeof(kNames[0]) };

/* Every slot sits at its own number, which the assembly relies on. */
#define KRYPTON_WL_FUNCTION(index, name) kSlot_##name,
#define KRYPTON_WL_CONNECT_FUNCTION(index, name) kSlot_##name,
enum {
#include "third_party/krypton_wayland_client/client_functions.inc"
};
#undef KRYPTON_WL_FUNCTION
#undef KRYPTON_WL_CONNECT_FUNCTION
#define KRYPTON_WL_FUNCTION(index, name) \
  _Static_assert(kSlot_##name == index, "slot out of order: " #name);
#define KRYPTON_WL_CONNECT_FUNCTION(index, name) \
  KRYPTON_WL_FUNCTION(index, name)
#include "third_party/krypton_wayland_client/client_functions.inc"
#undef KRYPTON_WL_FUNCTION
#undef KRYPTON_WL_CONNECT_FUNCTION

/* The thunks in client_thunks.S jump through this table. A slot stays null
 * until the library is loaded, and never changes after that. */
HIDDEN void* krypton_wayland_client_functions[kCount];

/* Reached from a thunk whose slot is still null. */
HIDDEN void krypton_wayland_client_require(void);

/* The library's own functions, behind the checks below. */
HIDDEN struct wl_display* krypton_real_wl_display_connect(const char* name);
HIDDEN struct wl_display* krypton_real_wl_display_connect_to_fd(int fd);

static pthread_once_t g_once = PTHREAD_ONCE_INIT;
static int g_available;

static void Load(void) {
  /* Never closed: proxies and queues may outlive every caller. */
  void* library = dlopen("libwayland-client.so.0", RTLD_NOW | RTLD_LOCAL);
  if (!library) {
    fprintf(stderr, "Krypton: libwayland-client.so.0 is missing: %s\n",
            dlerror());
    return;
  }
  void* functions[kCount];
  for (size_t i = 0; i < kCount; ++i) {
    functions[i] = dlsym(library, kNames[i]);
    if (!functions[i]) {
      fprintf(stderr,
              "Krypton: libwayland-client.so.0 is older than 1.20 (no %s)\n",
              kNames[i]);
      return;
    }
  }
  for (size_t i = 0; i < kCount; ++i) {
    __atomic_store_n(&krypton_wayland_client_functions[i], functions[i],
                     __ATOMIC_RELEASE);
  }
  g_available = 1;
}

int krypton_wayland_client_available(void) {
  pthread_once(&g_once, &Load);
  return g_available;
}

void krypton_wayland_client_require(void) {
  if (!krypton_wayland_client_available()) {
    abort();
  }
}

struct wl_display* wl_display_connect(const char* name) {
  if (!krypton_wayland_client_available()) {
    errno = ENOENT;
    return NULL;
  }
  return krypton_real_wl_display_connect(name);
}

struct wl_display* wl_display_connect_to_fd(int fd) {
  if (!krypton_wayland_client_available()) {
    errno = ENOENT;
    return NULL;
  }
  return krypton_real_wl_display_connect_to_fd(fd);
}
