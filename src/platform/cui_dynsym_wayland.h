/* The Wayland backend's system libraries, loaded with dlopen in a build with several backends
 * (CUI_PLATFORM=linux; see cui_dynsym.c). Included by cui_app_wayland.c after the libraries'
 * core headers and before wayland-client-protocol.h and the protocols' client headers, so that
 * every call, the inline request wrappers' included, goes through the tables. */
#ifndef CUI_DYNSYM_WAYLAND_H
#define CUI_DYNSYM_WAYLAND_H

#include <stdbool.h>
#include <wayland-client-core.h>
#include <wayland-cursor.h>
#include <wayland-egl-core.h>
#include <xkbcommon/xkbcommon.h>

/* libwayland-client.so.0: libwayland 1.20 or newer (wl_proxy_marshal_flags) */
#define CUI__DYN_WL_CLIENT(X) \
    X(wl_display_cancel_read) X(wl_display_connect) X(wl_display_disconnect) X(wl_display_dispatch_pending) \
    X(wl_display_flush) X(wl_display_get_fd) X(wl_display_prepare_read) X(wl_display_read_events) \
    X(wl_display_roundtrip) X(wl_proxy_add_listener) X(wl_proxy_destroy) X(wl_proxy_get_version) \
    X(wl_proxy_marshal_flags)
/* libwayland-cursor.so.0 */
#define CUI__DYN_WL_CURSOR(X) \
    X(wl_cursor_image_get_buffer) X(wl_cursor_theme_destroy) X(wl_cursor_theme_get_cursor) X(wl_cursor_theme_load)
/* libxkbcommon.so.0 */
#define CUI__DYN_XKB(X) \
    X(xkb_context_new) X(xkb_context_unref) X(xkb_keymap_key_get_syms_by_level) X(xkb_keymap_key_repeats) \
    X(xkb_keymap_new_from_buffer) X(xkb_keymap_num_layouts_for_key) X(xkb_keymap_unref) X(xkb_state_key_get_layout) \
    X(xkb_state_key_get_utf8) X(xkb_state_mod_name_is_active) X(xkb_state_new) X(xkb_state_unref) \
    X(xkb_state_update_mask)
/* libwayland-egl.so.1: only for OpenGL (cui__plat_gl_create); without it the window draws in software */
#define CUI__DYN_WL_EGL(X) \
    X(wl_egl_window_create) X(wl_egl_window_destroy) X(wl_egl_window_resize)

#define CUI__DYN_FIELD(name) __typeof__(&name) p_##name;
typedef struct { CUI__DYN_WL_CLIENT(CUI__DYN_FIELD) } cui__dyn_wl_client_table;
typedef struct { CUI__DYN_WL_CURSOR(CUI__DYN_FIELD) } cui__dyn_wl_cursor_table;
typedef struct { CUI__DYN_XKB(CUI__DYN_FIELD) } cui__dyn_xkb_table;
typedef struct { CUI__DYN_WL_EGL(CUI__DYN_FIELD) } cui__dyn_wl_egl_table;
#undef CUI__DYN_FIELD

extern cui__dyn_wl_client_table cui__dyn_wl_client;
extern cui__dyn_wl_cursor_table cui__dyn_wl_cursor;
extern cui__dyn_xkb_table cui__dyn_xkb;
extern cui__dyn_wl_egl_table cui__dyn_wl_egl;

/* Loads libwayland-client, libwayland-cursor and libxkbcommon (once; they stay loaded): false
 * with the reason given to cui__app_set_error when one is missing or lacks a function. */
bool cui__dyn_load_wayland(void);
/* Loads libwayland-egl (once): false when it is missing. */
bool cui__dyn_load_wayland_egl(void);

#ifndef CUI_DYNSYM_NO_REDIRECT
#define wl_display_cancel_read (*cui__dyn_wl_client.p_wl_display_cancel_read)
#define wl_display_connect (*cui__dyn_wl_client.p_wl_display_connect)
#define wl_display_disconnect (*cui__dyn_wl_client.p_wl_display_disconnect)
#define wl_display_dispatch_pending (*cui__dyn_wl_client.p_wl_display_dispatch_pending)
#define wl_display_flush (*cui__dyn_wl_client.p_wl_display_flush)
#define wl_display_get_fd (*cui__dyn_wl_client.p_wl_display_get_fd)
#define wl_display_prepare_read (*cui__dyn_wl_client.p_wl_display_prepare_read)
#define wl_display_read_events (*cui__dyn_wl_client.p_wl_display_read_events)
#define wl_display_roundtrip (*cui__dyn_wl_client.p_wl_display_roundtrip)
#define wl_proxy_add_listener (*cui__dyn_wl_client.p_wl_proxy_add_listener)
#define wl_proxy_destroy (*cui__dyn_wl_client.p_wl_proxy_destroy)
#define wl_proxy_get_version (*cui__dyn_wl_client.p_wl_proxy_get_version)
#define wl_proxy_marshal_flags (*cui__dyn_wl_client.p_wl_proxy_marshal_flags)
#define wl_cursor_image_get_buffer (*cui__dyn_wl_cursor.p_wl_cursor_image_get_buffer)
#define wl_cursor_theme_destroy (*cui__dyn_wl_cursor.p_wl_cursor_theme_destroy)
#define wl_cursor_theme_get_cursor (*cui__dyn_wl_cursor.p_wl_cursor_theme_get_cursor)
#define wl_cursor_theme_load (*cui__dyn_wl_cursor.p_wl_cursor_theme_load)
#define xkb_context_new (*cui__dyn_xkb.p_xkb_context_new)
#define xkb_context_unref (*cui__dyn_xkb.p_xkb_context_unref)
#define xkb_keymap_key_get_syms_by_level (*cui__dyn_xkb.p_xkb_keymap_key_get_syms_by_level)
#define xkb_keymap_key_repeats (*cui__dyn_xkb.p_xkb_keymap_key_repeats)
#define xkb_keymap_new_from_buffer (*cui__dyn_xkb.p_xkb_keymap_new_from_buffer)
#define xkb_keymap_num_layouts_for_key (*cui__dyn_xkb.p_xkb_keymap_num_layouts_for_key)
#define xkb_keymap_unref (*cui__dyn_xkb.p_xkb_keymap_unref)
#define xkb_state_key_get_layout (*cui__dyn_xkb.p_xkb_state_key_get_layout)
#define xkb_state_key_get_utf8 (*cui__dyn_xkb.p_xkb_state_key_get_utf8)
#define xkb_state_mod_name_is_active (*cui__dyn_xkb.p_xkb_state_mod_name_is_active)
#define xkb_state_new (*cui__dyn_xkb.p_xkb_state_new)
#define xkb_state_unref (*cui__dyn_xkb.p_xkb_state_unref)
#define xkb_state_update_mask (*cui__dyn_xkb.p_xkb_state_update_mask)
#define wl_egl_window_create (*cui__dyn_wl_egl.p_wl_egl_window_create)
#define wl_egl_window_destroy (*cui__dyn_wl_egl.p_wl_egl_window_destroy)
#define wl_egl_window_resize (*cui__dyn_wl_egl.p_wl_egl_window_resize)
#endif

#endif
