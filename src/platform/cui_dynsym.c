/* The window system libraries of a build with several backends (CUI_PLATFORM=linux), loaded
 * when a backend is tried instead of linked, so a program runs where they are missing (and
 * the backend is passed over) and links none of them. A library is opened by its soname with
 * RTLD_NOW | RTLD_LOCAL on first use and never closed (libX11 and libwayland keep handlers and
 * thread state); every function the backend calls comes from a table filled in here, which
 * cui_dynsym_x11.h and cui_dynsym_wayland.h redirect the calls to. */
#include "cui_platform.h"

#ifdef CUI_PLATFORM_MULTI

#define CUI_DYNSYM_NO_REDIRECT
#ifdef CUI_BACKEND_X11
#include "cui_dynsym_x11.h"
#endif
#ifdef CUI_BACKEND_WAYLAND
#include "cui_dynsym_wayland.h"
#endif
#include <dlfcn.h>

/* Opens `soname` once (*handle, *tried) and fills the table from it; false with the reason in
 * cui_app_last_error, prefixed with `who`. */
static bool cui__dyn_open(const char *who, const char *soname, void **handle, bool *tried, const char **missing) {
    if (!*tried) {
        *tried = true;
        *handle = dlopen(soname, RTLD_NOW | RTLD_LOCAL);
    }
    if (!*handle) {
        cui__app_set_error("%s: cannot load %s", who, soname);
        return false;
    }
    *missing = NULL;
    return true;
}

#define CUI__DYN_LOAD(name) \
    if (!(*(void **)&table->p_##name = dlsym(handle, #name)) && !missing) missing = #name;

#ifdef CUI_BACKEND_X11
cui__dyn_x11_table cui__dyn_x11;

bool cui__dyn_load_x11(void) {
    static void *handle;
    static bool tried, ok;
    const char *missing = NULL;
    if (ok) return true;
    if (!cui__dyn_open("x11", "libX11.so.6", &handle, &tried, &missing)) return false;
    cui__dyn_x11_table *table = &cui__dyn_x11;
    CUI__DYN_X11(CUI__DYN_LOAD)
    if (missing) { cui__app_set_error("x11: libX11.so.6 has no %s", missing); return false; }
    return ok = true;
}
#endif

#ifdef CUI_BACKEND_WAYLAND
cui__dyn_wl_client_table cui__dyn_wl_client;
cui__dyn_wl_cursor_table cui__dyn_wl_cursor;
cui__dyn_xkb_table cui__dyn_xkb;
cui__dyn_wl_egl_table cui__dyn_wl_egl;

bool cui__dyn_load_wayland(void) {
    static void *client, *cursor, *xkb;
    static bool tried_client, tried_cursor, tried_xkb, ok;
    const char *missing = NULL;
    if (ok) return true;
    if (!cui__dyn_open("wayland", "libwayland-client.so.0", &client, &tried_client, &missing)) return false;
    {
        void *handle = client;
        cui__dyn_wl_client_table *table = &cui__dyn_wl_client;
        CUI__DYN_WL_CLIENT(CUI__DYN_LOAD)
        if (missing) { cui__app_set_error("wayland: libwayland-client.so.0 has no %s (1.20 or newer is needed)", missing); return false; }
    }
    if (!cui__dyn_open("wayland", "libwayland-cursor.so.0", &cursor, &tried_cursor, &missing)) return false;
    {
        void *handle = cursor;
        cui__dyn_wl_cursor_table *table = &cui__dyn_wl_cursor;
        CUI__DYN_WL_CURSOR(CUI__DYN_LOAD)
        if (missing) { cui__app_set_error("wayland: libwayland-cursor.so.0 has no %s", missing); return false; }
    }
    if (!cui__dyn_open("wayland", "libxkbcommon.so.0", &xkb, &tried_xkb, &missing)) return false;
    {
        void *handle = xkb;
        cui__dyn_xkb_table *table = &cui__dyn_xkb;
        CUI__DYN_XKB(CUI__DYN_LOAD)
        if (missing) { cui__app_set_error("wayland: libxkbcommon.so.0 has no %s", missing); return false; }
    }
    return ok = true;
}

bool cui__dyn_load_wayland_egl(void) {
    static void *handle;
    static bool tried, ok, failed;
    if (ok) return true;
    if (failed) return false;
    if (!tried) { tried = true; handle = dlopen("libwayland-egl.so.1", RTLD_NOW | RTLD_LOCAL); }
    const char *missing = NULL;
    cui__dyn_wl_egl_table *table = &cui__dyn_wl_egl;
    if (handle) { CUI__DYN_WL_EGL(CUI__DYN_LOAD) }
    if (!handle || missing) { failed = true; return false; }   /* (no OpenGL: the window draws in software) */
    return ok = true;
}
#endif

#endif
