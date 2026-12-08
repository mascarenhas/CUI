/* Interface between the shared app loop and a windowing backend. */
#ifndef CUI_PLATFORM_H
#define CUI_PLATFORM_H

#include "../cui_internal.h"
#include "cui/cui_app.h"
#include "cui/cui_render.h"

struct cui_app {
    cui_ctx *ui;
    cui_app_desc desc;
    struct {
        cui_window_backdrop initial;   /* requested at creation; the backend may choose an alpha-capable surface */
        bool opt_in;                   /* created with the explicit backdrop API, even for NONE */
        bool software_presenter;       /* the chosen native window presents software frames */
        cui_window_backdrop active;
        cui_window_backdrop pending;    /* NONE unless a backend deferred activation */
        uint8_t opacity;                /* used only by TRANSLUCENT */
        /* Optional: switch the native window and return the role actually applied (NONE on
         * opaque fallback). The shared loop sets the clear alpha and schedules presentation. */
        cui_window_backdrop (*apply)(cui_app *app, cui_window_backdrop role);
    } backdrop;
    char title[256];
    cui_gl_renderer *gl;
    cui_sw_renderer *sw;
    struct cui_gpu_renderer *gpu;       /* the platform's GPU renderer (CUI_D3D12, CUI_VULKAN or CUI_METAL builds) */
    uint8_t *sw_pixels;
    int sw_w, sw_h;
    bool software;
    bool running;
    bool intercept_close;      /* cui_app_set_intercept_close: a close request sets close_requested */
    bool close_requested;
    bool lost;                /* the window system's connection failed: nothing touches it again */
    bool in_frame;
    bool presented_once;
    bool force_present;       /* software: the window needs the whole picture again (exposed, resized) */
    bool discard_frame;       /* a native frame change invalidated this frame's viewport */
    double last_time;
    double last_present;
    double hz, hz_checked;     /* display refresh rate (60 when the backend cannot tell) and when it was asked */
    double pace_start;         /* vsync check: start of the current run of animation frames */
    int pace_frames, pace_fast;
    bool vsync_off;            /* vsync was asked for, but the swap does not wait: pace by the clock */
    bool present_fast;         /* the backend presents without vsync for a window transition: pace by the clock */
    void (*frame_cb)(cui_ctx *ui, void *user);
    void *frame_user;
    bool in_live_resize;
    void *plat;                /* backend state */
    bool title_bar;            /* the app draws the caption instead of the system */
    bool (*set_custom_title_bar)(cui_app *app, bool custom);   /* optional window-thread frame change */
    char *clipboard;           /* last clipboard string handed to CUI */
    const char *screenshot_path;  /* CUI_SCREENSHOT: save a PNG and quit */
    int screenshot_frames;
    int frames;
    cui_window_placement placement;   /* the copy desc.placement points to, when one was given */
    /* Waiting in the host's event loop (cui_app_poll_*). A backend that can sets the hooks in
     * cui__plat_init; NULL means it cannot. */
    struct {
        /* What to wait on (*fd, CUI_APP_POLL_* bits in *events), and the cui__plat_now time the
         * backend's own timers are due (a key repeat, a retry) in *deadline, or -1. Returns 0 when
         * the wait is armed, 1 when events are already queued (nothing armed: dispatch at once),
         * -1 when the connection is gone. Hands no event to the UI context. */
        int (*prepare)(cui_app *app, int *fd, unsigned *events, double *deadline);
        /* armed: ends that wait with what fired (0: the time is up, or the host woke). Not armed:
         * takes in what is there, without waiting. Returns how many events came for the app, or
         * -1 when the connection is gone. CUI_APP_POLL_ERROR in fired means the descriptor
         * failed or hung up: the backend ends any armed wait, reads nothing more from the
         * connection than that, and returns cui__app_lost. */
        int (*dispatch)(cui_app *app, bool armed, unsigned fired);
        void (*cancel)(cui_app *app);   /* optional: ends an armed wait without reading */
        bool armed;                     /* prepare armed a wait that neither dispatch nor cancel ended */
        int fd;                         /* the descriptor that wait watches, or -1 */
        bool planned;                   /* the wait for the next frame is worked out (once per frame) */
        bool animating;                 /* the next frame is paced: input does not start it early */
        double until;                   /* when it is due (cui__plat_now), or < 0: when input comes */
    } poll;
    struct cui_app_waker *waker;        /* the app's own reference; NULL when nothing can wake it */
    void (*wake)(cui_app *app);         /* a backend without a waker: ends its wait, from any thread */
};

/* The object behind cui_app_waker: the app holds one reference, each cui_app_waker_acquire
 * another, and the last release frees it, so a wake after cui_app_destroy is harmless. */
struct cui_app_waker {
    long refs;                                  /* atomic */
    void (*signal)(struct cui_app_waker *w);    /* any thread */
    void (*free)(struct cui_app_waker *w);      /* when the last reference goes */
    int rfd, wfd;                               /* POSIX: an eventfd (rfd == wfd) or a pipe, nonblocking */
    void *handle;                               /* Win32: an auto-reset event */
};

/* What cui_app_last_error reports, for a backend's cui__plat_init that fails. */
void cui__app_set_error(const char *fmt, ...);
/* The window system's connection failed (why: for cui_app_last_error, after the backend's
 * name). The app stops, its window calls do nothing from then on, and cui__plat_shutdown
 * releases only what needs no connection. Returns -1, a poll dispatch's answer. */
int cui__app_lost(cui_app *app, const char *why);
/* True while someone besides the app holds a waker reference (cui_app_waker_acquire). */
bool cui__app_waker_held(cui_app *app);
#if !defined(_WIN32)
/* For POSIX backends: a waker on an eventfd (Linux) or a pipe, NULL when none can be made;
 * the descriptor their waits watch for reading, or -1; and reading the wakes off it (true when
 * one came). Only the waker's own descriptor is ever read. */
struct cui_app_waker *cui__app_waker_new(void);
int cui__app_wake_fd(cui_app *app);
bool cui__app_wake_drain(cui_app *app);
#endif

/* Implemented by each backend. */
bool cui__plat_init(cui_app *app);
void cui__plat_shutdown(cui_app *app);
bool cui__plat_gl_create(cui_app *app, bool vsync);
void *cui__plat_gl_proc(const char *name);
void cui__plat_gl_swap(cui_app *app);
double cui__plat_refresh_hz(cui_app *app);   /* refresh rate of the window's display, 0 when unknown */
void cui__plat_gl_release(cui_app *app);   /* drop the GL context: the window goes on with software pictures */
void cui__plat_present(cui_app *app, const void *bgra, int w, int h, int stride);
/* software: shows only the part (x, y, pw, ph) of the buffer that changed; false when the
 * backend cannot, and the whole buffer is shown instead */
bool cui__plat_present_part(cui_app *app, const void *bgra, int w, int h, int stride, int x, int y, int pw, int ph);
void cui__plat_wait(cui_app *app, double timeout);   /* < 0 waits for the next event */
void cui__plat_metrics(cui_app *app, float *w, float *h, float *scale, int *fb_w, int *fb_h);
void cui__plat_set_title(cui_app *app, const char *title);
void cui__plat_set_size(cui_app *app, int w, int h);
void cui__plat_show(cui_app *app);
void *cui__plat_native(cui_app *app);
const char *cui__plat_name(void);
double cui__plat_now(void);
int cui__plat_system_dark(void);                      /* -1 unknown, 0 light, 1 dark */
bool cui__plat_file_dialog(cui_app *app, const cui_file_dialog_opts *o, char *out, size_t cap);
bool cui__plat_open_url(const char *url);

/* Shared helpers for backends. */
void cui__app_set_applied_backdrop(cui_app *app, cui_window_backdrop role);
void cui__app_render(cui_app *app);                   /* end frame (if open), render, present */
void cui__app_live_frame(cui_app *app);               /* run one frame from inside a resize loop */
void cui__app_request_close(cui_app *app);            /* the user asked to close the window */
void cui__app_set_clipboard_cache(cui_app *app, const char *utf8);
/* cui_platform_iface hooks of cui_title_bar, for backends that can drop the system's title bar */
bool cui__app_window_frame(void *user, cui_window_frame *frame);
void cui__app_window_button(void *user, cui_window_button button);

void cui__plat_maximize(cui_app *app);
void cui__plat_minimize(cui_app *app);
void cui__plat_restore(cui_app *app);
cui_window_state cui__plat_window_state(cui_app *app);
void cui__plat_set_position(cui_app *app, int x, int y);
/* Fills in the normal size and place, and the state: maximized also for a minimized window that
 * comes back maximized. desc.placement, when set, has already set desc.width and desc.height;
 * cui__plat_init places the window and cui__plat_show opens it maximized. */
void cui__plat_placement(cui_app *app, cui_window_placement *out);

#endif
