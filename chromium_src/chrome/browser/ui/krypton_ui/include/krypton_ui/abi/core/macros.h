#ifndef KRYPTON_UI_ABI_CORE_MACROS_H_
#define KRYPTON_UI_ABI_CORE_MACROS_H_

/*
 * Krypton UI contract.
 *
 * The only interface between the Krypton browser host and a platform
 * UI module (krypton_ui.dll on Windows, a framework on macOS later). Plain C
 * so the host never needs the module's language, compiler or C++ standard.
 *
 * Model: state in, intents out.
 *   - The host pushes browser state into the module through KrShellUI.
 *   - The module reports what the user asked for through KrBrowser.
 *
 * Rules for both sides:
 *   - Every call happens on the host's UI thread.
 *   - Pointers and strings passed into a call are valid only for that call.
 *     Copy anything you keep.
 *   - Strings are UTF-8 and length-delimited (KrStr); they are not required
 *     to be NUL-terminated.
 *   - Geometry is in DIPs, relative to the client area of the host window.
 *   - No exceptions, longjmps or other unwinding may cross this boundary.
 *   - Tables start with struct_size. New functions are only ever appended, so
 *     a caller must check that a slot lies inside struct_size before using it
 *     (see KR_HAS_SLOT). That lets old hosts and new modules work together.
 * - ABI v2 payload records also start with struct_size. Initialize it to the
 *   caller's sizeof(record). Unknown trailing fields are ignored; incomplete
 *   required prefixes are rejected without changing state. Within v2, new
 *   fields must be appended and read only after KR_HAS_FIELD succeeds.
 * - Arrays carry a byte element_size, normally sizeof(element). Every element
 *   has its own struct_size, which must fit inside that stride. Empty arrays
 *   may use NULL and a zero stride. Nonempty arrays require valid storage for
 *   count * element_size bytes. KrMenu.item_size is its nested item stride.
 * - KrStr, KrRect, colors, ids and KrThemePoint are fixed value types, not
 *   independently extensible records. Changing them requires an ABI bump.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Bump on any incompatible change. Appending a slot to a table is compatible
 * and does not need a bump. */
#define KR_UI_ABI_VERSION 2u

#if defined(_WIN32)
#define KR_UI_CALL __cdecl
#if defined(KR_UI_BUILDING)
#define KR_UI_API __declspec(dllexport)
#else
#define KR_UI_API
#endif
#else
#define KR_UI_CALL
#define KR_UI_API __attribute__((visibility("default")))
#endif

/* True for a non-null record that includes the entire field. A callback
 * must also be non-null before it can be called. */
#define KR_HAS_SLOT(table, type, slot) \
  ((table) != NULL &&                  \
   (table)->struct_size >= offsetof(type, slot) + sizeof((table)->slot))

/* A payload follows the same complete-field rule as a callback table. */
#define KR_HAS_FIELD(record, type, field) KR_HAS_SLOT(record, type, field)

#endif /* KRYPTON_UI_ABI_CORE_MACROS_H_ */
