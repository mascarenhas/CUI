/* The shared app loop: renderer selection, frame pacing, event driven
 * sleeping and screenshots. Backends supply windows and events. */
#include "cui_platform.h"

#if !defined(_WIN32)
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#if defined(__linux__)
#include <sys/eventfd.h>
#endif
#endif
#if defined(_MSC_VER)
#include <intrin.h>
#endif

static cui_app *cui__current_app;
static void cui__app_set_clip(void *user, const char *utf8);
static const char *cui__app_get_clip(void *user);

static bool cui__env_is(const char *name, const char *value) {
    const char *v = getenv(name);
    return v && strcmp(v, value) == 0;
}

/* ---- why cui_app_create failed ---- */

static char cui__app_error[256];

void cui__app_set_error(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(cui__app_error, sizeof cui__app_error, fmt, ap);
    va_end(ap);
}

const char *cui_app_last_error(void) { return cui__app_error; }

int cui__app_lost(cui_app *app, const char *why) {
    if (!app->lost) cui__app_set_error("%s: %s", cui__plat_name(), why);
    app->lost = true;
    app->running = false;
    /* the OpenGL context went with the connection: from here on the renderer makes no OpenGL
     * call (cui_app_destroy only frees its memory) and cui_gl_of(ui) is NULL */
    if (app->gl) cui_gl_abandon(app->gl);
    return -1;
}

/* ---- wakers ---- */

static long cui__atomic_add(long *p, long d) {
#if defined(_MSC_VER)
    return _InterlockedExchangeAdd((volatile long *)p, d) + d;
#else
    return __atomic_add_fetch(p, d, __ATOMIC_ACQ_REL);
#endif
}

cui_app_waker *cui_app_waker_acquire(cui_app *app) {
    app = app ? app : cui__current_app;
    if (!app || !app->waker) return NULL;
    cui__atomic_add(&app->waker->refs, 1);
    return app->waker;
}

void cui_app_waker_wake(cui_app_waker *w) { if (w) w->signal(w); }

void cui_app_waker_release(cui_app_waker *w) {
    if (w && cui__atomic_add(&w->refs, -1) == 0) w->free(w);
}

void cui_app_wake(cui_app *app) {
    if (!app) return;
    if (app->waker) app->waker->signal(app->waker);
    else if (app->wake) app->wake(app);
}

bool cui__app_waker_held(cui_app *app) { return app->waker && cui__atomic_add(&app->waker->refs, 0) > 1; }

#if !defined(_WIN32)
/* One write: a full pipe or eventfd already holds a wake, so EAGAIN is fine. Both ends of a pipe
 * live as long as the waker, so there is no EPIPE while someone holds a reference to write. */
static void cui__waker_fd_signal(cui_app_waker *w) {
#if defined(__linux__)
    uint64_t one = 1;
    while (write(w->wfd, &one, sizeof one) < 0 && errno == EINTR) {}
#else
    char one = 1;
    while (write(w->wfd, &one, 1) < 0 && errno == EINTR) {}
#endif
}

static void cui__waker_fd_free(cui_app_waker *w) {
    close(w->rfd);
    if (w->wfd != w->rfd) close(w->wfd);
    free(w);
}

#if !defined(__linux__)
static bool cui__fd_flags(int fd) {
    int fl = fcntl(fd, F_GETFL), fdf = fcntl(fd, F_GETFD);
    return fl >= 0 && fdf >= 0 && fcntl(fd, F_SETFL, fl | O_NONBLOCK) == 0 && fcntl(fd, F_SETFD, fdf | FD_CLOEXEC) == 0;
}
#endif

cui_app_waker *cui__app_waker_new(void) {
    cui_app_waker *w = calloc(1, sizeof *w);
    if (!w) return NULL;
    w->refs = 1;
    w->signal = cui__waker_fd_signal;
    w->free = cui__waker_fd_free;
#if defined(__linux__)
    w->rfd = w->wfd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    if (w->rfd < 0) { free(w); return NULL; }
#else
    int p[2];
    if (pipe(p) != 0) { free(w); return NULL; }   /* (pipe2 is not everywhere) */
    if (!cui__fd_flags(p[0]) || !cui__fd_flags(p[1])) { close(p[0]); close(p[1]); free(w); return NULL; }
    w->rfd = p[0];
    w->wfd = p[1];
#endif
    return w;
}

int cui__app_wake_fd(cui_app *app) { return app->waker ? app->waker->rfd : -1; }

bool cui__app_wake_drain(cui_app *app) {
    if (!app->waker) return false;
    bool woke = false;
    char buf[64];
    for (;;) {
        ssize_t n = read(app->waker->rfd, buf, sizeof buf);
        if (n > 0) { woke = true; continue; }
        if (n < 0 && errno == EINTR) continue;
        return woke;   /* EAGAIN: nothing more */
    }
}
#endif

/* Ends a wait cui_app_poll_prepare armed. Every call that may touch the connection does this
 * first, so a read prepared for the host's wait is never left behind or used afterwards. */
static void cui__app_poll_disarm(cui_app *app) {
    if (!app->poll.armed) return;
    app->poll.armed = false;
    if (app->poll.cancel) app->poll.cancel(app);
}

/* The platform's GPU renderer (cui_gpu_*), in builds that have it */
#if defined(CUI_D3D12) && defined(_WIN32)
#define CUI__APP_GPU 1
#define CUI__APP_GPU_NAME "d3d12"
#elif defined(CUI_METAL) && defined(__APPLE__)
#define CUI__APP_GPU 1
#define CUI__APP_GPU_NAME "metal"
#elif defined(CUI_VULKAN) && defined(__linux__)
#define CUI__APP_GPU 1
#define CUI__APP_GPU_NAME "vulkan"
#else
#define CUI__APP_GPU 0
#endif

#if CUI__APP_GPU && defined(__linux__)
/* The X11 or Wayland backend's window as cui_gpu_create takes it, with its current size; the
 * other Linux backends (GLFW, SDL) do not have one. */
extern cui_x11_window *cui__plat_x11_window(cui_app *app) __attribute__((weak));
/* The Wayland backend's: false when a frame must not be drawn now (the window is hidden, and a
 * presentation would wait for it without end, or the window took another size than w by h). */
extern bool cui__plat_gpu_frame(cui_app *app, int width, int height) __attribute__((weak));
#endif

static void cui__app_make_software(cui_app *app) {
    if (!app->sw) app->sw = cui_sw_create();
    cui_sw_set_incremental(app->sw, true);   /* only what changed is drawn again */
    app->software = true;
    cui_renderer_iface iface = cui_sw_iface(app->sw);
    cui_set_renderer(app->ui, &iface);
}

static bool cui__app_known_backdrop(cui_window_backdrop role) {
    return role >= CUI_BACKDROP_NONE && role <= CUI_BACKDROP_POPOVER;
}

/* desc.backend, in a build with one backend: that one, or the build's own. (A build with
 * several chooses in cui__plat_init: cui_platform_multi.c.) */
static bool cui__app_backend_ok(const char *want) {
#ifdef CUI_PLATFORM_MULTI
    (void)want;
    return true;
#else
    if (!want || !want[0] || !strcmp(want, "auto") || !strcmp(want, cui__plat_name())) return true;
    cui__app_set_error("this build has the %s backend, not %s", cui__plat_name(), want);
    return false;
#endif
}

static cui_app *cui__app_create(const cui_app_desc *desc, cui_window_backdrop backdrop, uint8_t opacity, bool opt_in) {
    cui__app_error[0] = 0;
    if (desc && !cui__app_backend_ok(desc->backend)) {
        fprintf(stderr, "cui: %s\n", cui__app_error);
        return NULL;
    }
    cui_app *app = calloc(1, sizeof *app);
    if (!app) { cui__app_set_error("out of memory"); return NULL; }
    if (desc) app->desc = *desc;
    app->backdrop.opt_in = opt_in && cui__app_known_backdrop(backdrop);
    app->backdrop.initial = cui__app_known_backdrop(backdrop) ? backdrop : CUI_BACKDROP_NONE;
    app->backdrop.opacity = opacity;
    cui_app_desc *d = &app->desc;
    if (!d->title) d->title = "CUI";
    snprintf(app->title, sizeof app->title, "%s", d->title);
    d->title = app->title;
    if (d->app_id && !d->app_id[0]) d->app_id = NULL;
    if (d->width <= 0) d->width = 1080;
    if (d->height <= 0) d->height = 720;
    if (d->min_width <= 0) d->min_width = 360;
    if (d->min_height <= 0) d->min_height = 280;
    if (d->placement) {
        /* backends read the size from width and height, and only a maximized state at opening */
        app->placement = *d->placement;
        d->placement = &app->placement;
        cui_window_placement *p = &app->placement;
        if (p->width > 0) d->width = p->width;
        if (p->height > 0) d->height = p->height;
        if (d->width < d->min_width) d->width = d->min_width;
        if (d->height < d->min_height) d->height = d->min_height;
        p->width = d->width;
        p->height = d->height;
        if (p->state != CUI_WINDOW_MAXIMIZED || d->fixed_size) p->state = CUI_WINDOW_NORMAL;
    }
    cui_theme_mode mode = d->theme;
    /* (with several backends this is -1 until one is chosen: asked again after cui__plat_init) */
    if (d->follow_system_theme) {
        int dark = cui__plat_system_dark();
        if (dark >= 0) mode = dark ? CUI_THEME_DARK : CUI_THEME_LIGHT;
    }
    /* CUI_THEME=dark|light and CUI_ACCENT=<name> override the app's choice
     * (handy for screenshots and for trying an app in the other theme) */
    if (cui__env_is("CUI_THEME", "dark")) mode = CUI_THEME_DARK;
    if (cui__env_is("CUI_THEME", "light")) mode = CUI_THEME_LIGHT;
    static const char *accents[CUI_ACCENT_COUNT] = { "neutral", "violet", "blue", "green", "amber", "orange", "coral", "rose" };
    for (int i = 0; i < CUI_ACCENT_COUNT; i++)
        if (cui__env_is("CUI_ACCENT", accents[i])) d->accent = (cui_accent)i;
    d->theme = mode;
    cui_ctx_desc cd;
    memset(&cd, 0, sizeof cd);
    cd.theme = mode;
    cd.accent = d->accent;
    app->ui = cui_create(&cd);
    if (!app->ui) { cui__app_set_error("could not create the UI context"); free(app); return NULL; }
    if (!cui__plat_init(app)) {
        fprintf(stderr, "cui: could not create a window (%s backend)\n", cui__plat_name());
        if (!cui__app_error[0]) cui__app_set_error("could not create a window (%s backend)", cui__plat_name());
        cui_destroy(app->ui);
        free(app);
        return NULL;
    }
    if (d->follow_system_theme && !cui__env_is("CUI_THEME", "dark") && !cui__env_is("CUI_THEME", "light")) {
        int dark = cui__plat_system_dark();
        cui_theme_mode system = dark > 0 ? CUI_THEME_DARK : dark == 0 ? CUI_THEME_LIGHT : mode;
        if (system != mode) {
            cui_set_theme(app->ui, system);
            d->theme = system;
        }
    }
#if CUI__APP_GPU
    /* the platform's GPU renderer (Direct3D 12, Vulkan or Metal), when asked for:
     * CUI_RENDERER_GPU, or CUI_RENDERER=gpu or its name (d3d12, vulkan, metal) */
    if (d->renderer == CUI_RENDERER_GPU || cui__env_is("CUI_RENDERER", "gpu") || cui__env_is("CUI_RENDERER", CUI__APP_GPU_NAME)) {
#if defined(__linux__)
        void *gpu_window = cui__plat_x11_window ? cui__plat_x11_window(app) : NULL;   /* only the X11 and Wayland backends lend their window */
#else
        void *gpu_window = cui__plat_native(app);
#endif
        const char *plat = cui__plat_name();
        if (gpu_window && (!strcmp(plat, "win32") || !strcmp(plat, "cocoa") || !strcmp(plat, "x11") || !strcmp(plat, "wayland")))
            app->gpu = cui_gpu_create(gpu_window, !d->no_vsync);
        if (!app->gpu) fprintf(stderr, "cui: the %s renderer is unavailable\n", CUI__APP_GPU_NAME);
    }
#endif
    bool want_gl = !app->gpu && !app->backdrop.software_presenter && d->renderer != CUI_RENDERER_SOFTWARE &&
                   !cui__env_is("CUI_RENDERER", "software");
    if (want_gl && cui__plat_gl_create(app, !d->no_vsync)) {
        app->gl = cui_gl_create(cui__plat_gl_proc);
        /* OpenGL drawn on the CPU (a virtual machine, a remote session) costs several times
         * what the software renderer does, as that one redraws only what changed. Where the
         * window can take a software picture as well, Auto goes software. */
        bool can_switch = !strcmp(cui__plat_name(), "x11") || !strcmp(cui__plat_name(), "wayland") || !strcmp(cui__plat_name(), "win32");
        if (app->gl && cui_gl_is_software(app->gl) && d->renderer == CUI_RENDERER_AUTO && can_switch && !cui__env_is("CUI_RENDERER", "opengl")) {
            cui_gl_destroy(app->gl);
            app->gl = NULL;
            cui__plat_gl_release(app);
        }
    }
#if CUI__APP_GPU
    if (app->gpu) {
        cui_renderer_iface iface = cui_gpu_iface(app->gpu);
        cui_set_renderer(app->ui, &iface);
    } else
#endif
    if (app->gl) {
        cui_renderer_iface iface = cui_gl_iface(app->gl);
        cui_set_renderer(app->ui, &iface);
    } else {
        if (d->renderer == CUI_RENDERER_OPENGL) fprintf(stderr, "cui: OpenGL unavailable, using the software renderer\n");
        cui__app_make_software(app);
    }
    /* Apply before showing the window, now that the backend knows the renderer. */
    (void)cui_app_set_backdrop(app, app->backdrop.initial);
    cui_platform_iface pi;
    memset(&pi, 0, sizeof pi);
    pi.user = app;
    /* merge the missing clipboard callbacks into any callbacks the app
     * already installed via cui_set_platform, rather than replacing them */
    cui_ctx *ui = app->ui;
    if (!ui->platform.set_clipboard) { pi.set_clipboard = cui__app_set_clip; pi.get_clipboard = cui__app_get_clip; }
    else { pi.set_clipboard = ui->platform.set_clipboard; pi.get_clipboard = ui->platform.get_clipboard; }
    if (ui->platform.set_cursor) pi.set_cursor = ui->platform.set_cursor;
    if (ui->platform.set_text_input_rect) pi.set_text_input_rect = ui->platform.set_text_input_rect;
    if (ui->platform.draw_emoji) pi.draw_emoji = ui->platform.draw_emoji;
    if (ui->platform.window_frame) pi.window_frame = ui->platform.window_frame;
    if (ui->platform.window_button) pi.window_button = ui->platform.window_button;
    cui_set_platform(ui, &pi);
    app->running = true;
    app->poll.fd = -1;
    app->last_time = cui__plat_now();
    app->screenshot_path = getenv("CUI_SCREENSHOT");
    if (app->screenshot_path) {
        const char *f = getenv("CUI_SCREENSHOT_FRAMES");
        app->screenshot_frames = f ? atoi(f) : 90;
        d->continuous = true;
    }
    if (!d->hidden) cui__plat_show(app);
    cui__current_app = app;
    return app;
}

cui_app *cui_app_create(const cui_app_desc *desc) {
    return cui__app_create(desc, CUI_BACKDROP_NONE, 0, false);
}

cui_app *cui_app_create_with_backdrop(const cui_app_desc *desc, cui_window_backdrop backdrop, uint8_t opacity) {
    return cui__app_create(desc, backdrop, opacity, true);
}

void cui_app_destroy(cui_app *app) {
    if (!app) return;
    cui__app_poll_disarm(app);
    if (cui__current_app == app) cui__current_app = NULL;
    if (app->in_frame) { cui_end_frame(app->ui); app->in_frame = false; }
    /* release textures while the GL context still exists */
    cui_set_renderer(app->ui, NULL);
    if (app->gl) cui_gl_destroy(app->gl);
    app->gl = NULL;
#if CUI__APP_GPU
    if (app->gpu) cui_gpu_destroy(app->gpu);   /* its textures went with cui_set_renderer above */
    app->gpu = NULL;
#endif
    /* close the window before the UI context goes away: the OS may still
     * deliver focus and size messages while the window is destroyed */
    cui__plat_shutdown(app);
    if (app->waker) cui_app_waker_release(app->waker);   /* references held elsewhere keep it */
    if (app->sw) cui_sw_destroy(app->sw);
    free(app->sw_pixels);
    cui_destroy(app->ui);
    free(app->clipboard);
    free(app);
}

/* NULL means the app that is running: a cui_app_run callback has no other way to name it */
static cui_app *cui__app_or_current(cui_app *app) { return app ? app : cui__current_app; }
/* the same, for a call that may touch the window system's connection: a prepared wait ends */
static cui_app *cui__app_touch(cui_app *app) {
    app = cui__app_or_current(app);
    if (app) cui__app_poll_disarm(app);
    return app;
}
/* the same, for a call that talks to the window system: none after the connection was lost */
static cui_app *cui__app_live(cui_app *app) {
    app = cui__app_touch(app);
    return app && !app->lost ? app : NULL;
}

cui_ctx *cui_app_ui(cui_app *app) { app = cui__app_or_current(app); return app ? app->ui : NULL; }
void cui_app_quit(cui_app *app) { app = cui__app_or_current(app); if (app) app->running = false; }

/** Turns close interception on or off; off drops a pending request. */
void cui_app_set_intercept_close(cui_app *app, bool intercept) {
    app = cui__app_or_current(app);
    if (!app) return;
    app->intercept_close = intercept;
    if (!intercept) app->close_requested = false;
}

/** Returns and clears the close request that interception kept. */
bool cui_app_close_requested(cui_app *app) {
    app = cui__app_or_current(app);
    if (!app) return false;
    bool requested = app->close_requested;
    app->close_requested = false;
    return requested;
}

/** The one place a backend's close request goes: it ends the loop, or with interception
 * sets the flag and draws a frame so the app sees it. */
void cui__app_request_close(cui_app *app) {
    if (!app->intercept_close) { app->running = false; return; }
    app->close_requested = true;
    cui_request_redraw(app->ui);
}
bool cui_app_is_software(cui_app *app) { app = cui__app_or_current(app); return app && app->software; }
void *cui_app_native_window(cui_app *app) { app = cui__app_or_current(app); return app ? cui__plat_native(app) : NULL; }
const char *cui_app_backend(cui_app *app) { (void)app; return cui__plat_name(); }

void cui_app_set_title(cui_app *app, const char *title) {
    app = cui__app_live(app);
    if (!app) return;
    snprintf(app->title, sizeof app->title, "%s", title ? title : "");
    cui__plat_set_title(app, app->title);
    app->force_present = true;   /* a layered title bar is part of the presented frame */
    cui_request_redraw(app->ui);
}

bool cui_app_custom_title_bar(cui_app *app) {
    app = cui__app_or_current(app);
    return app && app->title_bar;
}

bool cui_app_set_custom_title_bar(cui_app *app, bool custom) {
    app = cui__app_live(app);
    if (!app || !app->set_custom_title_bar || !app->set_custom_title_bar(app, custom)) return false;
    app->force_present = true;
    cui_request_redraw(app->ui);
    return true;
}

void cui__app_set_applied_backdrop(cui_app *app, cui_window_backdrop role) {
    app->backdrop.active = role;
    app->force_present = true;   /* even a failed switch can change native presentation state */
    cui_request_redraw(app->ui);
}

bool cui_app_set_backdrop(cui_app *app, cui_window_backdrop backdrop) {
    app = cui__app_live(app);
    if (!app || !cui__app_known_backdrop(backdrop)) return false;
    if (backdrop == app->backdrop.active && app->backdrop.pending == CUI_BACKDROP_NONE) return true;
    if (!app->backdrop.apply) return false;   /* an opaque-only backend starts and stays at NONE */
    app->backdrop.pending = CUI_BACKDROP_NONE;
    cui_window_backdrop applied = app->backdrop.apply(app, backdrop);
    cui__app_set_applied_backdrop(app, applied);
    return applied == backdrop;
}

cui_window_backdrop cui_app_backdrop(cui_app *app) {
    app = cui__app_or_current(app);
    return app ? app->backdrop.active : CUI_BACKDROP_NONE;
}

void cui_app_set_backdrop_opacity(cui_app *app, uint8_t opacity) {
    app = cui__app_or_current(app);
    if (!app || app->backdrop.opacity == opacity) return;
    app->backdrop.opacity = opacity;
    if (app->backdrop.active == CUI_BACKDROP_TRANSLUCENT) cui_request_redraw(app->ui);
}

uint8_t cui_app_backdrop_opacity(cui_app *app) {
    app = cui__app_or_current(app);
    return app ? app->backdrop.opacity : 0;
}

void cui_app_set_size(cui_app *app, int w, int h) { app = cui__app_live(app); if (app) cui__plat_set_size(app, w, h); }

void cui_app_follow_system_theme(cui_app *app, bool follow) {
    app = cui__app_touch(app);
    if (!app) return;
    app->desc.follow_system_theme = follow;    /* the backends read it when the OS setting changes */
    if (!follow) return;
    int dark = cui__plat_system_dark();
    if (dark >= 0) cui_set_theme(app->ui, dark ? CUI_THEME_DARK : CUI_THEME_LIGHT);
}

cui_vec2 cui_app_size(cui_app *app) {
    float w, h, s;
    int fw, fh;
    app = cui__app_touch(app);
    if (!app) { cui_vec2 none = { 0, 0 }; return none; }
    cui__plat_metrics(app, &w, &h, &s, &fw, &fh);
    cui_vec2 v = { w, h };
    return v;
}

static void cui__app_set_clip(void *user, const char *utf8) { cui__app_set_clipboard_cache(user, utf8); }
static const char *cui__app_get_clip(void *user) { cui_app *app = user; return app->clipboard; }

void cui__app_set_clipboard_cache(cui_app *app, const char *utf8) {
    free(app->clipboard);
    app->clipboard = NULL;
    if (!utf8) return;
    size_t n = strlen(utf8);
    app->clipboard = malloc(n + 1);
    if (app->clipboard) memcpy(app->clipboard, utf8, n + 1);
}

/* What the renderers draw: the backdrop decides the alpha of the background, and without one it
 * stays opaque whatever alpha the theme's background has, as before backdrops. The software and
 * OpenGL renderers clear premultiplied, so 255 draws the theme's color unchanged. */
static cui_draw_data cui__app_draw_data(const cui_app *app) {
    cui_draw_data frame = *cui_get_draw_data(app->ui);
    cui_window_backdrop role = app->backdrop.active;
    frame.clear_color.a = role == CUI_BACKDROP_NONE ? 255 : role == CUI_BACKDROP_TRANSLUCENT ? app->backdrop.opacity : 0;
    return frame;
}

void cui__app_render(cui_app *app) {
    if (app->in_frame) {
        cui_end_frame(app->ui);
        app->in_frame = false;
    }
    if (app->discard_frame) return;
    cui_draw_data frame = cui__app_draw_data(app);
    const cui_draw_data *dd = &frame;
    int w = dd->width_px, h = dd->height_px;
    if (w <= 0 || h <= 0) return;
#if CUI__APP_GPU
    if (app->gpu) {
#if defined(__linux__)
        cui__plat_x11_window(app);   /* the renderer reads the window's size from it */
        if (!cui__plat_gpu_frame || cui__plat_gpu_frame(app, w, h))
#endif
        cui_gpu_render(app->gpu, dd);
        app->force_present = false;
    } else
#endif
    if (app->gl) {
        cui_gl_render(app->gl, dd, true);
        cui__plat_gl_swap(app);
        app->force_present = false;
    } else {
        if (w != app->sw_w || h != app->sw_h) {
            free(app->sw_pixels);
            app->sw_pixels = malloc((size_t)w * (size_t)h * 4);
            app->sw_w = w; app->sw_h = h;
        }
        if (!app->sw_pixels) return;
        cui_sw_render(app->sw, dd, app->sw_pixels, w, h, w * 4, CUI_SW_BGRA);
        int dx, dy, dw, dh;
        bool changed = cui_sw_last_damage(app->sw, &dx, &dy, &dw, &dh);
        bool full = app->force_present || !app->presented_once;
        app->force_present = false;   /* the presenter can request a retry on the next redraw */
        if (full || (changed && !cui__plat_present_part(app, app->sw_pixels, w, h, w * 4, dx, dy, dw, dh)))
            cui__plat_present(app, app->sw_pixels, w, h, w * 4);
    }
    app->presented_once = true;
    app->last_present = cui__plat_now();
}

static void cui__app_begin(cui_app *app) {
    float w, h, s;
    int fw, fh;
    cui__plat_metrics(app, &w, &h, &s, &fw, &fh);
    cui_set_viewport(app->ui, w, h, s);
    double now = cui__plat_now();
    float dt = (float)(now - app->last_time);
    app->last_time = now;
    if (dt <= 0) dt = 1.0f / 120.0f;
    cui_begin_frame(app->ui, dt);
    app->discard_frame = false;
    app->in_frame = true;
    app->poll.planned = false;
}

/* Works out the wait before the next frame, once per frame: when the frame is due, and whether
 * input starts it early. Later waits for the same frame keep it, so news that does not start the
 * frame (the renderer's own events, input while paced) never postpones it. */
static void cui__app_plan(cui_app *app) {
    cui_ctx *ui = app->ui;
    double now = cui__plat_now();
    app->poll.planned = true;
    if (app->desc.continuous || cui_needs_redraw(ui) || !app->presented_once) {
        /* Animation frames come at the display's rate. With vsync the swap waits for it; the
         * software renderer, and drivers that ignore the swap interval (software GL, settings
         * that force vsync off), are paced by the clock instead of drawing frames nobody sees. */
        app->poll.animating = true;
        app->poll.until = now;
        if (app->hz <= 0 || now - app->hz_checked > 2.0) {   /* some clocks start at 0 */
            double hz = cui__plat_refresh_hz(app);
            app->hz = hz >= 24 && hz <= 1000 ? hz : 60;
            app->hz_checked = now;
        }
        if ((app->gl || app->gpu) && !app->desc.no_vsync && !app->vsync_off && !app->present_fast) {
            /* two runs of 20 frames in a row faster than the display: the swap does not wait
             * (one is not enough: after a pause a driver may queue a few frames without waiting) */
            if (app->pace_frames++ == 0) app->pace_start = app->last_present;
            else if (app->pace_frames == 21) {
                double span = app->last_present - app->pace_start;
                app->pace_fast = span > 0 && 20.0 / span > app->hz * 1.3 ? app->pace_fast + 1 : 0;
                if (app->pace_fast >= 2) app->vsync_off = true;
                app->pace_frames = 0;
            }
        }
        if ((!app->gl && !app->gpu) || app->desc.no_vsync || app->vsync_off || app->present_fast) {
            /* one frame per period, counted from when the last one began; events that come
             * in the meantime are taken in but do not start the frame early */
            app->poll.until = app->last_time + 1.0 / (app->desc.no_vsync && app->hz < 120 ? 120 : app->hz);
        }
    } else {
        app->pace_frames = 0;
        app->pace_fast = 0;
        app->poll.animating = false;
        float wake = cui_next_wakeup(ui);
        app->poll.until = wake >= 0 ? now + wake : -1;
    }
}

/* The plan for this frame, worked out if it is not yet. An idle plan gives way to a paced one
 * when the app asked for a frame during the wait (cui_request_redraw, e.g. from another task of
 * the host's): as if it had asked before the wait. A wakeup asked for during the wait
 * (cui_request_wakeup) moves an idle deadline earlier, never later: cui_next_wakeup stays
 * relative until the next frame, so each replan only finds the same or a later time. */
static void cui__app_replan(cui_app *app) {
    if (!app->poll.planned || (!app->poll.animating && cui_needs_redraw(app->ui))) {
        cui__app_plan(app);
        return;
    }
    if (!app->poll.animating) {
        float wake = cui_next_wakeup(app->ui);
        if (wake >= 0) {
            double at = cui__plat_now() + wake;
            if (app->poll.until < 0 || at < app->poll.until) app->poll.until = at;
        }
    }
}

bool cui_app_frame_present(cui_app *app) {
    cui__app_poll_disarm(app);
    if (app->lost) {   /* nothing to present to: the frame only ends */
        if (app->in_frame) { cui_end_frame(app->ui); app->in_frame = false; }
        return false;
    }
    if (app->in_frame) {
        cui__app_render(app);
        if (!app->discard_frame && app->screenshot_path && ++app->frames >= app->screenshot_frames) {
            const cui_draw_data *dd = cui_get_draw_data(app->ui);
            int w = dd->width_px, h = dd->height_px;
            unsigned char *px = malloc((size_t)w * (size_t)h * 4);
            if (px && cui_app_screenshot(app, px, w, h)) {
                bool ok = cui_write_png(app->screenshot_path, px, w, h, w * 4);
                fprintf(stderr, "cui: %s %s\n", ok ? "saved" : "could not save", app->screenshot_path);
            }
            free(px);
            app->running = false;
        }
    }
    return app->running;
}

bool cui_app_frame_wait(cui_app *app, double cap) {
    cui__app_poll_disarm(app);
    if (!app->running) return false;
    cui__app_replan(app);
    double timeout = 0;
    if (app->poll.animating) {
        for (double left = app->poll.until - cui__plat_now(); left > 0.0005 && app->running; left = app->poll.until - cui__plat_now())
            cui__plat_wait(app, cap >= 0 && cap < left ? cap : left);
    } else if (app->poll.until >= 0) {
        timeout = app->poll.until - cui__plat_now();
        if (timeout < 0) timeout = 0;
    } else {
        timeout = -1;
    }
    if (cap >= 0 && (timeout < 0 || timeout > cap)) timeout = cap;
    cui__plat_wait(app, timeout);
    return app->running;
}

void cui_app_frame_begin(cui_app *app) {
    cui__app_poll_disarm(app);
    cui__app_begin(app);
}

/** Present the previous frame and start the next one, leaving an active live frame untouched. */
bool cui_app_frame(cui_app *app) {
    if (app->in_live_resize) return app->running;   /* from a live frame: that frame stays open */
    if (!cui_app_frame_present(app)) return false;
    if (!cui_app_frame_wait(app, -1)) return false;
    cui_app_frame_begin(app);
    return true;
}

/** Sets the function that draws while a backend's resize loop holds cui_app_frame. */
void cui_app_set_live_frame(cui_app *app, void (*frame)(cui_ctx *ui, void *user), void *user) {
    if (!app) return;
    app->frame_cb = frame;
    app->frame_user = frame ? user : NULL;
}

/* ---- waiting in the host's event loop ---- */

#define CUI__APP_POLL_FALLBACK 0.05   /* seconds: the longest wait on a backend without a descriptor */

bool cui_app_poll_supported(cui_app *app) {
    app = cui__app_or_current(app);
    return app && app->poll.prepare;
}

void cui_app_poll_cancel(cui_app *app) {
    app = cui__app_or_current(app);
    if (app) cui__app_poll_disarm(app);
}

int cui_app_poll_prepare(cui_app *app, cui_app_poll *out) {
    app = cui__app_touch(app);   /* (a second prepare ends the first wait) */
    if (!out) return CUI_APP_POLL_STOPPED;
    out->fd = -1;
    out->events = 0;
    out->timeout = -1;
    if (!app || !app->running) return CUI_APP_POLL_STOPPED;
    cui__app_replan(app);
    double backend = -1;   /* when the backend's own timers are due */
    if (app->poll.prepare) {
        int fd = -1;
        unsigned events = 0;
        int r = app->poll.prepare(app, &fd, &events, &backend);
        if (r < 0) { app->running = false; return CUI_APP_POLL_STOPPED; }
        if (r > 0) return CUI_APP_POLL_BEGIN;   /* events are queued: take them in first */
        app->poll.armed = true;
        app->poll.fd = fd;
        out->fd = fd;
        out->events = events;
    } else {
        backend = cui__plat_now() + CUI__APP_POLL_FALLBACK;
    }
    double due = app->poll.until;
    if (backend >= 0 && (due < 0 || backend < due)) due = backend;
    double now = cui__plat_now();
    if (due >= 0 && due - now <= 0.0005) {   /* due now: no wait */
        cui__app_poll_disarm(app);
        out->fd = -1;
        out->events = 0;
        return CUI_APP_POLL_BEGIN;
    }
    out->timeout = due < 0 ? -1 : due - now;
    return CUI_APP_POLL_WAIT;
}

int cui_app_poll_dispatch(cui_app *app, unsigned fired) {
    app = cui__app_or_current(app);
    if (!app) return CUI_APP_POLL_STOPPED;
    bool armed = app->poll.armed;
    int fd = armed ? app->poll.fd : -1;
    app->poll.armed = false;
    app->poll.fd = -1;
    int news = 0;   /* events for the app */
    if (app->poll.dispatch) news = app->poll.dispatch(app, armed, fired);
    else cui__plat_wait(app, 0);   /* (input asks for a frame through cui_needs_redraw) */
    /* an error or hangup on the connection's descriptor ends the app on every backend (the
     * backend has ended its armed wait); a wait without a descriptor cannot report one */
    if ((fired & CUI_APP_POLL_ERROR) && fd >= 0 && !app->lost)
        news = cui__app_lost(app, "the connection reported an error or hung up");
    if (news < 0) app->running = false;
    if (!app->running) return CUI_APP_POLL_STOPPED;
    if (!app->poll.planned) cui__app_plan(app);
    if (!app->poll.animating && news > 0) return CUI_APP_POLL_BEGIN;   /* idle: input starts the frame */
    cui__app_replan(app);
    if (app->poll.until >= 0 && app->poll.until - cui__plat_now() <= 0.0005) return CUI_APP_POLL_BEGIN;
    return CUI_APP_POLL_WAIT;
}

void cui__app_live_frame(cui_app *app) {
    /* called by backends while the OS runs a modal resize loop */
    if (!app->frame_cb || app->in_live_resize) {
        if (!app->in_frame) {
            const cui_draw_data *dd = cui_get_draw_data(app->ui);
            if (dd->vertex_count) cui__app_render(app);
        }
        return;
    }
    app->in_live_resize = true;
    if (app->in_frame) { cui_end_frame(app->ui); app->in_frame = false; }
    cui__app_begin(app);
    app->frame_cb(app->ui, app->frame_user);
    cui__app_render(app);
    app->in_live_resize = false;
}

/** Use the same callback for ordinary and live frames, then destroy the app on exit. */
static int cui__app_run(cui_app *app, void (*frame)(cui_ctx *ui, void *user), void *user) {
    if (!app) return 1;
    cui_app_set_live_frame(app, frame, user);
    while (cui_app_frame(app)) {
        if (frame) frame(app->ui, user);
    }
    cui_app_destroy(app);
    return 0;
}

int cui_app_run(const cui_app_desc *desc, void (*frame)(cui_ctx *ui, void *user), void *user) {
    return cui__app_run(cui_app_create(desc), frame, user);
}

int cui_app_run_with_backdrop(const cui_app_desc *desc, cui_window_backdrop backdrop, uint8_t opacity,
                              void (*frame)(cui_ctx *ui, void *user), void *user) {
    return cui__app_run(cui_app_create_with_backdrop(desc, backdrop, opacity), frame, user);
}

/** Renders a complete screenshot of the current UI. */
bool cui_app_screenshot(cui_app *app, void *rgba, int width, int height) {
    cui__app_poll_disarm(app);
    if (app->lost || app->discard_frame) return false;
    const cui_draw_data *dd = cui_get_draw_data(app->ui);
    if (width < dd->width_px || height < dd->height_px || !rgba) return false;
#if CUI__APP_GPU
    if (app->gpu) {   /* the capture draws and presents the frame itself: once, not twice */
        if (app->in_frame) {
            cui_end_frame(app->ui);
            app->in_frame = false;
        }
        dd = cui_get_draw_data(app->ui);
#if defined(__linux__)
        cui__plat_x11_window(app);   /* the renderer reads the window's size from it */
#endif
        if (dd->width_px <= 0 || dd->height_px <= 0 || !cui_gpu_render_capture(app->gpu, dd, rgba)) return false;
        app->presented_once = true;
        app->last_present = cui__plat_now();
        return true;
    }
#endif
    if (app->in_frame) cui__app_render(app);
    cui_draw_data frame = cui__app_draw_data(app);
    dd = &frame;
    int w = dd->width_px, h = dd->height_px;
    if (app->gl) {
        /* re-render without swapping so the back buffer holds the frame */
        cui_gl_render(app->gl, dd, true);
        cui_gl_read_pixels(app->gl, w, h, rgba);
    } else {
        /* The caller may have cleared or reallocated the buffer at the same address. */
        cui__sw_render_screenshot(app->sw, dd, rgba, width * 4);
    }
    return true;
}

bool cui_app_file_dialog(cui_app *app, const cui_file_dialog_opts *opts, char *out, size_t cap) {
    cui_file_dialog_opts d;
    memset(&d, 0, sizeof d);
    if (!opts) opts = &d;
    app = cui__app_live(app);
    if (!out || cap == 0 || !app) return false;
    out[0] = 0;
    bool ok = cui__plat_file_dialog(app, opts, out, cap);
    /* the dialog ran its own loop: input state is stale, and time jumped */
    cui_input_focus(app->ui, false);   /* releases keys, buttons and modifiers */
    cui_input_focus(app->ui, true);
    cui_input_mouse_leave(app->ui);
    app->last_time = cui__plat_now();
    cui_request_redraw(app->ui);
    return ok && out[0];
}

bool cui_app_open_url(const char *url) { return url && *url && cui__plat_open_url(url); }

void cui_app_maximize(cui_app *app) {
    app = cui__app_live(app);
    /* a fixed-size window has no maximized state: on Win32 its borders are gone, and other
     * backends would still grow it */
    if (app && !app->desc.fixed_size) cui__plat_maximize(app);
}

void cui_app_minimize(cui_app *app) { app = cui__app_live(app); if (app) cui__plat_minimize(app); }
void cui_app_restore(cui_app *app) { app = cui__app_live(app); if (app) cui__plat_restore(app); }
void cui_app_set_position(cui_app *app, int x, int y) { app = cui__app_live(app); if (app) cui__plat_set_position(app, x, y); }

bool cui__app_window_frame(void *user, cui_window_frame *frame) {
    cui_app *app = user;
    if (!app->title_bar || app->lost) return false;
    frame->maximized = cui__plat_window_state(app) == CUI_WINDOW_MAXIMIZED;
    frame->resizable = !app->desc.fixed_size;
    return true;
}

/** Route title bar buttons through the same window operations as native controls. */
void cui__app_window_button(void *user, cui_window_button button) {
    cui_app *app = user;
    switch (button) {
    case CUI_WINDOW_BUTTON_MINIMIZE: cui_app_minimize(app); break;
    case CUI_WINDOW_BUTTON_MAXIMIZE: cui_app_maximize(app); break;
    case CUI_WINDOW_BUTTON_RESTORE: cui_app_restore(app); break;
    case CUI_WINDOW_BUTTON_CLOSE: cui__app_request_close(app); break;   /* as the system's close button */
    }
}

cui_window_state cui_app_window_state(cui_app *app) {
    app = cui__app_live(app);
    return app ? cui__plat_window_state(app) : CUI_WINDOW_NORMAL;
}

bool cui_app_placement(cui_app *app, cui_window_placement *out) {
    app = cui__app_live(app);
    if (!app || !out) return false;
    memset(out, 0, sizeof *out);
    cui__plat_placement(app, out);
    return true;
}
