/* Copyright 2026 The Krypton Authors
 * Use of this source code is governed by the GPL-3.0 license in LICENSE.
 *
 * libwayland-client functions the browser forwards to the system's library.
 * All of them exist since version 1.20. A function missing here fails at link
 * time, so a new Chromium use can't go unnoticed.
 *
 * Read by C and by the assembler, so it holds nothing but these lines and
 * comments. The numbers are the slots of the pointer table and must stay
 * consecutive.
 */
KRYPTON_WL_FUNCTION(0, wl_display_cancel_read)
KRYPTON_WL_FUNCTION(1, wl_display_create_queue)
KRYPTON_WL_FUNCTION(2, wl_display_disconnect)
KRYPTON_WL_FUNCTION(3, wl_display_dispatch)
KRYPTON_WL_FUNCTION(4, wl_display_dispatch_pending)
KRYPTON_WL_FUNCTION(5, wl_display_dispatch_queue)
KRYPTON_WL_FUNCTION(6, wl_display_dispatch_queue_pending)
KRYPTON_WL_FUNCTION(7, wl_display_flush)
KRYPTON_WL_FUNCTION(8, wl_display_get_error)
KRYPTON_WL_FUNCTION(9, wl_display_get_fd)
KRYPTON_WL_FUNCTION(10, wl_display_get_protocol_error)
KRYPTON_WL_FUNCTION(11, wl_display_prepare_read)
KRYPTON_WL_FUNCTION(12, wl_display_prepare_read_queue)
KRYPTON_WL_FUNCTION(13, wl_display_read_events)
KRYPTON_WL_FUNCTION(14, wl_display_roundtrip)
KRYPTON_WL_FUNCTION(15, wl_display_roundtrip_queue)
KRYPTON_WL_FUNCTION(16, wl_event_queue_destroy)
KRYPTON_WL_FUNCTION(17, wl_proxy_add_dispatcher)
KRYPTON_WL_FUNCTION(18, wl_proxy_add_listener)
KRYPTON_WL_FUNCTION(19, wl_proxy_create)
KRYPTON_WL_FUNCTION(20, wl_proxy_create_wrapper)
KRYPTON_WL_FUNCTION(21, wl_proxy_destroy)
KRYPTON_WL_FUNCTION(22, wl_proxy_get_class)
KRYPTON_WL_FUNCTION(23, wl_proxy_get_id)
KRYPTON_WL_FUNCTION(24, wl_proxy_get_listener)
KRYPTON_WL_FUNCTION(25, wl_proxy_get_tag)
KRYPTON_WL_FUNCTION(26, wl_proxy_get_user_data)
KRYPTON_WL_FUNCTION(27, wl_proxy_get_version)
KRYPTON_WL_FUNCTION(28, wl_proxy_marshal)
KRYPTON_WL_FUNCTION(29, wl_proxy_marshal_array)
KRYPTON_WL_FUNCTION(30, wl_proxy_marshal_array_constructor)
KRYPTON_WL_FUNCTION(31, wl_proxy_marshal_array_constructor_versioned)
KRYPTON_WL_FUNCTION(32, wl_proxy_marshal_array_flags)
KRYPTON_WL_FUNCTION(33, wl_proxy_marshal_constructor)
KRYPTON_WL_FUNCTION(34, wl_proxy_marshal_constructor_versioned)
KRYPTON_WL_FUNCTION(35, wl_proxy_marshal_flags)
KRYPTON_WL_FUNCTION(36, wl_proxy_set_queue)
KRYPTON_WL_FUNCTION(37, wl_proxy_set_tag)
KRYPTON_WL_FUNCTION(38, wl_proxy_set_user_data)
KRYPTON_WL_FUNCTION(39, wl_proxy_wrapper_destroy)
KRYPTON_WL_FUNCTION(40, wl_log_set_handler_client)
/* Opening a connection is the one call that may fail softly, so C code checks
 * for the library first and then calls these. */
KRYPTON_WL_CONNECT_FUNCTION(41, wl_display_connect)
KRYPTON_WL_CONNECT_FUNCTION(42, wl_display_connect_to_fd)
