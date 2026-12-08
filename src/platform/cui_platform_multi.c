/* Several window backends in one build (CUI_PLATFORM=linux): Wayland, X11 and headless,
 * chosen when the app is created. The backends are compiled in whole (each under its own
 * names, see cui_platform.h) and load their system libraries with dlopen when tried
 * (cui_dynsym.c), so one program runs on a Wayland desktop, an X11 one and a machine with no
 * display, and links none of their libraries.
 *
 * The backend for an app: cui_app_desc.backend, else $CUI_BACKEND ("wayland", "x11",
 * "headless"; NULL, "" or "auto": choose), else the first that opens a window of
 *   1. Wayland, when $WAYLAND_DISPLAY is set or $XDG_RUNTIME_DIR/wayland-0 exists,
 *   2. X11, when $DISPLAY is set,
 *   3. headless,
 * saying on stderr why one was passed over (CUI_QUIET=1: nothing). A backend asked for by name
 * that cannot open a window fails the creation, with the reason in cui_app_last_error.
 *
 * The chosen backend serves the app until cui_app_destroy; the next app chooses again. */
#include "cui_platform.h"

#ifdef CUI_PLATFORM_MULTI

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

static const cui__plat_ops *const cui__plat_backends[] = {
#ifdef CUI_BACKEND_WAYLAND
    &cui__plat_ops_wayland,
#endif
#ifdef CUI_BACKEND_X11
    &cui__plat_ops_x11,
#endif
    &cui__plat_ops_headless,
};
#define CUI__PLAT_BACKEND_COUNT (sizeof cui__plat_backends / sizeof cui__plat_backends[0])

static const cui__plat_ops *cui__ops;   /* the app's backend, from a successful init to shutdown */
static const char *cui__attempted;      /* the backend tried last, for cui__plat_name before one serves */

static const cui__plat_ops *cui__plat_find(const char *name) {
    for (size_t i = 0; i < CUI__PLAT_BACKEND_COUNT; i++)
        if (!strcmp(cui__plat_backends[i]->name, name)) return cui__plat_backends[i];
    return NULL;
}

/* Whether to say why a backend was passed over: once per process for each reason (a program
 * that opens window after window says it once), never with CUI_QUIET=1. */
static bool cui__plat_notice(bool *said) {
    const char *q = getenv("CUI_QUIET");
    if (*said || (q && q[0] && strcmp(q, "0") != 0)) return false;
    return *said = true;
}

/* Tries one backend; on success it serves the app. */
static bool cui__plat_try(const cui__plat_ops *ops, cui_app *app) {
    cui__attempted = ops->name;
    if (!ops->probe() || !ops->init(app)) {
        assert(app->plat == NULL);   /* a failed init leaves nothing behind (cui_platform.h) */
        return false;
    }
    cui__ops = ops;
    return true;
}

static bool cui__plat_wayland_display(void) {
    const char *d = getenv("WAYLAND_DISPLAY");
    if (d && d[0]) return true;
    const char *run = getenv("XDG_RUNTIME_DIR");
    if (!run || !run[0]) return false;
    char path[4096];
    struct stat st;
    return snprintf(path, sizeof path, "%s/wayland-0", run) < (int)sizeof path && stat(path, &st) == 0;
}

bool cui__plat_init(cui_app *app) {
    cui__ops = NULL;
    cui__attempted = NULL;
    const char *want = app->desc.backend;
    if (!want || !want[0] || !strcmp(want, "auto")) want = getenv("CUI_BACKEND");
    if (want && want[0] && strcmp(want, "auto") != 0) {
        const cui__plat_ops *ops = cui__plat_find(want);
        if (!ops) {
            char have[64] = "";
            for (size_t i = 0; i < CUI__PLAT_BACKEND_COUNT; i++) {
                if (i) strncat(have, ", ", sizeof have - strlen(have) - 1);
                strncat(have, cui__plat_backends[i]->name, sizeof have - strlen(have) - 1);
            }
            cui__attempted = NULL;
            cui__app_set_error("this build has no %s backend (it has %s)", want, have);
            return false;
        }
        return cui__plat_try(ops, app);   /* (its init or probe gave the reason) */
    }
    /* auto: the first that opens a window, of those the environment points at */
    static bool said_wayland, said_x11, said_none;
    const cui__plat_ops *wayland = cui__plat_find("wayland"), *x11 = cui__plat_find("x11");
    const char *display = getenv("DISPLAY");
    bool any = false;
    if (wayland && cui__plat_wayland_display()) {
        any = true;
        if (cui__plat_try(wayland, app)) return true;
        if (cui__plat_notice(&said_wayland))
            fprintf(stderr, "cui: Wayland unavailable (%s); trying %s\n", cui_app_last_error(),
                    x11 && display && display[0] ? "X11" : "the headless backend");
    }
    if (x11 && display && display[0]) {
        any = true;
        if (cui__plat_try(x11, app)) return true;
        if (cui__plat_notice(&said_x11)) fprintf(stderr, "cui: X11 unavailable (%s); using the headless backend\n", cui_app_last_error());
    }
    if (!any && cui__plat_notice(&said_none)) fprintf(stderr, "cui: no display found; using the headless backend\n");
    return cui__plat_try(&cui__plat_ops_headless, app);
}

void cui__plat_shutdown(cui_app *app) {
    if (cui__ops) cui__ops->shutdown(app);
    cui__ops = NULL;
}

/* The backend serving the app, else the one tried last, else the build's name. */
const char *cui__plat_name(void) {
    return cui__ops ? cui__ops->name : cui__attempted ? cui__attempted : "linux";
}

double cui__plat_now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

int cui__plat_system_dark(void) { return cui__ops ? cui__ops->system_dark() : -1; }

/* The rest forward to the backend serving the app; with none (an app that is gone, or never
 * opened), they do nothing. */
bool cui__plat_gl_create(cui_app *app, bool vsync) { return cui__ops && cui__ops->gl_create(app, vsync); }
void *cui__plat_gl_proc(const char *name) { return cui__ops ? cui__ops->gl_proc(name) : NULL; }
void cui__plat_gl_swap(cui_app *app) { if (cui__ops) cui__ops->gl_swap(app); }
double cui__plat_refresh_hz(cui_app *app) { return cui__ops ? cui__ops->refresh_hz(app) : 0; }
void cui__plat_gl_release(cui_app *app) { if (cui__ops) cui__ops->gl_release(app); }
void cui__plat_present(cui_app *app, const void *bgra, int w, int h, int stride) {
    if (cui__ops) cui__ops->present(app, bgra, w, h, stride);
}
bool cui__plat_present_part(cui_app *app, const void *bgra, int w, int h, int stride, int x, int y, int pw, int ph) {
    return cui__ops && cui__ops->present_part(app, bgra, w, h, stride, x, y, pw, ph);
}
void cui__plat_wait(cui_app *app, double timeout) { if (cui__ops) cui__ops->wait(app, timeout); }
void cui__plat_metrics(cui_app *app, float *w, float *h, float *scale, int *fb_w, int *fb_h) {
    if (cui__ops) { cui__ops->metrics(app, w, h, scale, fb_w, fb_h); return; }
    *w = *h = 0;
    *scale = 1;
    *fb_w = *fb_h = 0;
}
void cui__plat_set_title(cui_app *app, const char *title) { if (cui__ops) cui__ops->set_title(app, title); }
void cui__plat_set_size(cui_app *app, int w, int h) { if (cui__ops) cui__ops->set_size(app, w, h); }
void cui__plat_show(cui_app *app) { if (cui__ops) cui__ops->show(app); }
void *cui__plat_native(cui_app *app) { return cui__ops ? cui__ops->native(app) : NULL; }
void cui__plat_maximize(cui_app *app) { if (cui__ops) cui__ops->maximize(app); }
void cui__plat_minimize(cui_app *app) { if (cui__ops) cui__ops->minimize(app); }
void cui__plat_restore(cui_app *app) { if (cui__ops) cui__ops->restore(app); }
cui_window_state cui__plat_window_state(cui_app *app) {
    return cui__ops ? cui__ops->window_state(app) : CUI_WINDOW_NORMAL;
}
void cui__plat_set_position(cui_app *app, int x, int y) { if (cui__ops) cui__ops->set_position(app, x, y); }
void cui__plat_placement(cui_app *app, cui_window_placement *out) {
    if (cui__ops) cui__ops->placement(app, out);
    else memset(out, 0, sizeof *out);
}
cui_x11_window *cui__plat_x11_window(cui_app *app) {
    return cui__ops && cui__ops->x11_window ? cui__ops->x11_window(app) : NULL;
}
bool cui__plat_gpu_frame(cui_app *app, int width, int height) {
    return !cui__ops || !cui__ops->gpu_frame || cui__ops->gpu_frame(app, width, height);
}

#endif
