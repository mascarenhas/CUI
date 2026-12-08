/* Headless backend: the whole app layer with no window system, for CI machines
 * without a display, build hosts and screenshots (CUI_SCREENSHOT). Select it with
 * -DCUI_PLATFORM=headless (Linux and the BSDs). Frames are drawn by the software
 * renderer into memory; cui_app_screenshot reads them back. No input ever arrives,
 * so waiting "for the next event" waits a short while instead of forever, unless
 * someone holds a waker (cui_app_waker_acquire) to end the wait. In the host's
 * event loop (cui_app_poll_*) there is no descriptor: the host waits for the time.
 *
 * File dialogs and opening URLs stay in cui_dialogs.c, as for the other backends. */
#define CUI__PLAT_BACKEND headless   /* (its names in a build with several backends: cui_platform.h) */
#include "cui_platform.h"
#include <errno.h>
#include <poll.h>
#include <time.h>

#if !defined(__linux__) && !defined(__FreeBSD__) && !defined(__NetBSD__) && !defined(__OpenBSD__) && !defined(__DragonFly__)
#error "the headless backend is for Linux and the BSDs"
#endif

#define CUI__HEADLESS_IDLE_WAIT 0.05   /* seconds: what a wait with no timeout sleeps when nothing can wake it */

/* The largest side of a frame, in physical pixels. Window sides are kept at most
 * CUI__HEADLESS_MAX_PX / scale logical pixels, so the physical side (size times scale,
 * rounded) converts to int safely here and in cui_end_frame, and the bytes of a whole
 * software frame (w * h * 4) fit in an int. */
#define CUI__HEADLESS_MAX_PX 16384

typedef struct {
    int w, h;                   /* logical size */
    int x, y;                   /* the place set with cui_app_set_position */
    bool has_position;
    cui_window_state state;
    cui_window_state before_min;   /* the state a minimized window comes back in */
    float scale;
} cui__headless;

static cui__headless *cui__hl(cui_app *app) { return app->plat; }

double cui__plat_now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

const char *cui__plat_name(void) { return "headless"; }
int cui__plat_system_dark(void) { return -1; }

/* CUI_SCALE when it is a number in (0.25, 8), else 1: never zero, negative, infinite or NaN. */
static float cui__headless_scale(void) {
    const char *env = getenv("CUI_SCALE");
    if (env) { float s = (float)atof(env); if (s > 0.25f && s < 8) return s; }
    return 1.0f;
}

/* A requested window side, in logical pixels, clamped to [1, CUI__HEADLESS_MAX_PX / scale]
 * before any physical size is computed from it. */
static int cui__headless_side(int side, float scale) {
    int most = (int)((float)CUI__HEADLESS_MAX_PX / scale);   /* scale is in (0.25, 8) */
    if (side < 1) return 1;
    return side > most ? most : side;
}

/* In the host's event loop: nothing to watch and no timers of its own, so the host waits for
 * the frame's time (or for a wake of its own). */
static int cui__headless_poll_prepare(cui_app *app, int *fd, unsigned *events, double *deadline) {
    (void)app;
    *fd = -1;
    *events = 0;
    *deadline = -1;
    return 0;
}

static int cui__headless_poll_dispatch(cui_app *app, bool armed, unsigned fired) {
    (void)app; (void)armed; (void)fired;
    return 0;   /* no event ever comes */
}

bool cui__plat_init(cui_app *app) {
    cui__headless *h = calloc(1, sizeof *h);
    if (!h) return false;
    h->scale = cui__headless_scale();
    h->w = cui__headless_side(app->desc.width, h->scale);
    h->h = cui__headless_side(app->desc.height, h->scale);
    h->state = CUI_WINDOW_NORMAL;
    h->before_min = CUI_WINDOW_NORMAL;
    const cui_window_placement *pl = app->desc.placement;
    if (pl) {
        h->x = pl->x;
        h->y = pl->y;
        h->has_position = pl->has_position;
        if (pl->state == CUI_WINDOW_MAXIMIZED) h->state = CUI_WINDOW_MAXIMIZED;
    }
    app->plat = h;
    app->poll.prepare = cui__headless_poll_prepare;
    app->poll.dispatch = cui__headless_poll_dispatch;
    app->waker = cui__app_waker_new();
    return true;
}

void cui__plat_show(cui_app *app) { (void)app; }

void cui__plat_shutdown(cui_app *app) {
    free(app->plat);
    app->plat = NULL;
}

/* There is no OpenGL: the shared loop falls back to the software renderer. */
bool cui__plat_gl_create(cui_app *app, bool vsync) { (void)app; (void)vsync; return false; }
void *cui__plat_gl_proc(const char *name) { (void)name; return NULL; }
void cui__plat_gl_swap(cui_app *app) { (void)app; }
void cui__plat_gl_release(cui_app *app) { (void)app; }
double cui__plat_refresh_hz(cui_app *app) { (void)app; return 60; }

/* The pixels stay in app->sw_pixels, where cui_app_screenshot finds them. */
void cui__plat_present(cui_app *app, const void *bgra, int w, int h, int stride) {
    (void)app; (void)bgra; (void)w; (void)h; (void)stride;
}

bool cui__plat_present_part(cui_app *app, const void *bgra, int w, int h, int stride, int x, int y, int pw, int ph) {
    (void)app; (void)bgra; (void)w; (void)h; (void)stride; (void)x; (void)y; (void)pw; (void)ph;
    return true;
}

void cui__plat_wait(cui_app *app, double timeout) {
    /* no event can come: without a waker held to end it, do not wait forever */
    if (timeout < 0 && !cui__app_waker_held(app)) timeout = CUI__HEADLESS_IDLE_WAIT;
    if (timeout == 0) return;
    int fd = cui__app_wake_fd(app);
    if (fd >= 0) {
        double until = timeout > 0 ? cui__plat_now() + timeout : 0;
        for (;;) {
            int ms = -1;
            if (timeout > 0) {
                double left = until - cui__plat_now();
                if (left <= 0) return;
                ms = left > 3600 ? 3600000 : (int)(left * 1000.0 + 0.999);
            }
            struct pollfd p = { fd, POLLIN, 0 };
            int r = poll(&p, 1, ms);
            if (r > 0) { cui__app_wake_drain(app); return; }
            if (r == 0 || errno != EINTR) return;   /* (resume after a signal) */
        }
    }
    struct timespec ts;
    ts.tv_sec = (time_t)timeout;
    ts.tv_nsec = (long)((timeout - (double)ts.tv_sec) * 1e9);
    while (nanosleep(&ts, &ts) != 0 && errno == EINTR) {}   /* resume after a signal */
}

void cui__plat_metrics(cui_app *app, float *w, float *h, float *scale, int *fb_w, int *fb_h) {
    cui__headless *hl = cui__hl(app);
    float s = hl->scale;
    *w = (float)hl->w;
    *h = (float)hl->h;
    *scale = s;
    *fb_w = (int)(hl->w * s + 0.5f);   /* in range: cui__headless_side bounds the sides for this scale */
    *fb_h = (int)(hl->h * s + 0.5f);
}

void cui__plat_set_title(cui_app *app, const char *title) { (void)app; (void)title; }   /* kept in app->title */

void cui__plat_set_size(cui_app *app, int w, int h) {
    cui__headless *hl = cui__hl(app);
    if (w < app->desc.min_width) w = app->desc.min_width;
    if (h < app->desc.min_height) h = app->desc.min_height;
    hl->w = cui__headless_side(w, hl->scale);
    hl->h = cui__headless_side(h, hl->scale);
    cui_request_redraw(app->ui);
}

void *cui__plat_native(cui_app *app) { (void)app; return NULL; }

void cui__plat_maximize(cui_app *app) {
    cui__headless *hl = cui__hl(app);
    hl->state = CUI_WINDOW_MAXIMIZED;
}

void cui__plat_minimize(cui_app *app) {
    cui__headless *hl = cui__hl(app);
    if (hl->state != CUI_WINDOW_MINIMIZED) hl->before_min = hl->state;
    hl->state = CUI_WINDOW_MINIMIZED;
}

void cui__plat_restore(cui_app *app) {
    cui__headless *hl = cui__hl(app);
    hl->state = hl->state == CUI_WINDOW_MINIMIZED ? hl->before_min : CUI_WINDOW_NORMAL;
}

cui_window_state cui__plat_window_state(cui_app *app) { return cui__hl(app)->state; }

void cui__plat_set_position(cui_app *app, int x, int y) {
    cui__headless *hl = cui__hl(app);
    hl->x = x;
    hl->y = y;
    hl->has_position = true;
}

void cui__plat_placement(cui_app *app, cui_window_placement *out) {
    cui__headless *hl = cui__hl(app);
    out->x = hl->x;
    out->y = hl->y;
    out->width = hl->w;
    out->height = hl->h;
    out->has_position = hl->has_position;
    bool maximized = hl->state == CUI_WINDOW_MAXIMIZED ||
                     (hl->state == CUI_WINDOW_MINIMIZED && hl->before_min == CUI_WINDOW_MAXIMIZED);
    out->state = maximized ? CUI_WINDOW_MAXIMIZED : CUI_WINDOW_NORMAL;
}

#ifdef CUI_PLATFORM_MULTI
static bool cui__hl_probe(void) { return true; }
CUI__PLAT_DEFINE_OPS(cui__hl_probe, NULL, NULL);
#endif
