/* Copyright 2026 The Krypton Authors
 * Use of this source code is governed by the GPL-3.0 license in LICENSE.
 */

#ifndef THIRD_PARTY_KRYPTON_WAYLAND_CLIENT_CLIENT_LOADER_H_
#define THIRD_PARTY_KRYPTON_WAYLAND_CLIENT_CLIENT_LOADER_H_

#ifdef __cplusplus
extern "C" {
#endif

/* Loads the system's libwayland-client on first use and reports whether every
 * function the browser needs is there. The result never changes afterwards.
 *
 * A Wayland connection can only be shared inside one copy of libwayland-client:
 * its objects, queues and read locks are private to that copy. The browser's
 * interface module and the graphics drivers use the system's copy, so the
 * browser does too instead of the one Chromium links into itself.
 *
 * May be called on any thread. */
__attribute__((visibility("hidden"))) int krypton_wayland_client_available(
    void);

#ifdef __cplusplus
}
#endif

#endif /* THIRD_PARTY_KRYPTON_WAYLAND_CLIENT_CLIENT_LOADER_H_ */
