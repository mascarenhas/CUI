/*
 * CUI app layer: a window, an event loop and a renderer in a few lines.
 *
 * Native backends: Win32 (Windows), Cocoa (macOS), X11 (Linux/BSD).
 * Optional backends: SDL2 and GLFW (Wayland, consoles, anything SDL runs on).
 * Rendering uses OpenGL 3.3 when available and falls back to the built-in
 * software renderer, so apps also run in VMs and on remote desktops.
 *
 * Loop style:
 *
 *     cui_app *app = cui_app_create(&(cui_app_desc){ .title = "Notes" });
 *     while (cui_app_frame(app)) {
 *         cui_ctx *ui = cui_app_ui(app);
 *         ... components ...
 *     }
 *     cui_app_destroy(app);
 *
 * Callback style (also gives smooth live window resizing on Windows/macOS):
 *
 *     static void frame(cui_ctx *ui, void *user) { ... }
 *     int main(void) { return cui_app_run(&(cui_app_desc){ .title = "Notes" }, frame, NULL); }
 *
 * The loop is event driven: when nothing animates and no input arrives the
 * app sleeps and uses no CPU.
 */
#ifndef CUI_APP_H
#define CUI_APP_H

#include "cui.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cui_app cui_app;

typedef enum cui_renderer_kind {
    CUI_RENDERER_AUTO = 0,     /* OpenGL, or software when there is no GPU (CPU-drawn OpenGL, X11 and Win32) */
    CUI_RENDERER_OPENGL,
    CUI_RENDERER_SOFTWARE,
    CUI_RENDERER_GPU           /* the platform's GPU renderer, in builds that have it: Direct3D 12 on Windows (CUI_D3D12), Vulkan on Linux (CUI_VULKAN), Metal on macOS (CUI_METAL). Also CUI_RENDERER=gpu, or its name */
} cui_renderer_kind;

/* How the window is shown. */
typedef enum cui_window_state {
    CUI_WINDOW_NORMAL = 0,
    CUI_WINDOW_MAXIMIZED,
    CUI_WINDOW_MINIMIZED
} cui_window_state;

/* The material behind the window. A backend maps these roles to its native
 * material: a window, sidebar or popover material, a blur behind the window, or
 * a translucent background. A backend that cannot provide one leaves the window
 * opaque. The background is transparent where the material shows; the components
 * stay opaque. On Win32, the software composition path keeps the native frame.
 * On the layered fallback, translucency and always-on blur have no system
 * title bar, border or shadow. Set custom_title_bar and draw cui_title_bar
 * for a title bar there. */
typedef enum cui_window_backdrop {
    CUI_BACKDROP_NONE = 0,         /* an opaque window, the default */
    CUI_BACKDROP_TRANSLUCENT = 1,  /* the desktop shows through the background; cui_app_set_backdrop_opacity sets how much */
    CUI_BACKDROP_BLUR = 2,         /* a blur behind the window, following window focus */
    CUI_BACKDROP_BLUR_ALWAYS = 3,  /* a blur that stays when the window is not focused */
    CUI_BACKDROP_WINDOW = 4,      /* the window material: Mica, or window vibrancy */
    CUI_BACKDROP_SIDEBAR = 5,     /* the sidebar or tabbed variant: Mica Alt, or sidebar vibrancy */
    CUI_BACKDROP_POPOVER = 6      /* the transient variant: desktop Acrylic, or popover vibrancy */
} cui_window_backdrop;

/* Where the window is when it is neither maximized nor minimized, and whether it is maximized:
 * what an app saves when it closes (cui_app_placement) and hands back as cui_app_desc.placement
 * to open where it was. x and y are the top-left corner of the window's content in desktop
 * coordinates, y growing down: pixels on Windows and X11, points on macOS. Keep them only to
 * pass back. width and height are logical points, the units of cui_app_size. state is
 * CUI_WINDOW_NORMAL or CUI_WINDOW_MAXIMIZED; for a minimized window it is the state it comes
 * back in, so a window closed from the taskbar reopens as it was. */
typedef struct cui_window_placement {
    int x, y;
    int width, height;
    cui_window_state state;
    bool has_position;   /* false: the system picks the place (Wayland tells a window nothing about it) */
} cui_window_placement;

typedef struct cui_app_desc {
    const char *title;          /* default "CUI" */
    int width, height;          /* logical size, default 1080 x 720 */
    int min_width, min_height;  /* default 360 x 280 */
    bool fixed_size;            /* not resizable */
    bool continuous;            /* render every frame even when idle (games, video) */
    bool no_vsync;              /* OpenGL: do not wait for the display; frames are capped at 120 Hz or the refresh rate */
    bool hidden;                /* create the window hidden (tests) */
    cui_renderer_kind renderer;
    cui_theme_mode theme;
    cui_accent accent;
    bool follow_system_theme;   /* use the OS light/dark setting where available */
    /* Linux: the app's ID, which is the name of its .desktop file without
     * ".desktop", e.g. "org.example.Notes". The desktop uses it to show the
     * app's name and icon for the window (taskbar, dock, Alt+Tab) and to group
     * its windows. Sets WM_CLASS on X11 and the app_id on Wayland (SDL2, and
     * GLFW 3.4). Read when the window is created; ignored on Windows and
     * macOS. Default: none (the X11 backend then sets WM_CLASS to the title
     * and "CUI"). */
    const char *app_id;
    /* Where to open, for an app that reopens where it was closed: the size and place from
     * cui_app_placement, and whether the window was maximized. Its size replaces width and
     * height. A place that is on no screen is left to the system, and a fixed-size window is
     * not maximized. Copied when the window is created.
     * Default: none, the system picks the place. */
    const cui_window_placement *placement;
    /* The app draws the title bar with cui_title_bar: the system's title bar goes, and the
     * window keeps its border, shadow and resizing. On Windows; elsewhere the system's title
     * bar stays and cui_title_bar is a bar without window buttons.
     * Default: the system's title bar. */
    bool custom_title_bar;
    /* The window backend, by its cui_app_backend name ("x11", "wayland", "headless", ...).
     * NULL, "" or "auto": the build's own (CUI_PLATFORM=linux: $CUI_BACKEND, else the first
     * of Wayland, X11 and headless that opens a window). A backend the build does not have,
     * or that cannot open a window, makes cui_app_create return NULL (cui_app_last_error). */
    const char *backend;
} cui_app_desc;

CUI_API cui_app *cui_app_create(const cui_app_desc *desc);
/* As cui_app_create, with a backdrop requested before the window is shown.
 * Pass NULL for default window options. An unsupported or unknown role does not
 * prevent creation; check cui_app_backdrop for the applied role. On Win32 this
 * opts an automatic or software window into composition where available, even
 * with CUI_BACKDROP_NONE. backdrop_opacity is for the translucent background only:
 * 0 is fully transparent, 255 is opaque. */
CUI_API cui_app *cui_app_create_with_backdrop(const cui_app_desc *desc, cui_window_backdrop backdrop, uint8_t backdrop_opacity);
CUI_API void cui_app_destroy(cui_app *app);

/* Presents the previous frame, waits for input or animation, then begins a
 * new frame. Returns false once the window was closed or cui_app_quit was
 * called. */
CUI_API bool cui_app_frame(cui_app *app);
CUI_API cui_ctx *cui_app_ui(cui_app *app);

/* cui_app_frame in three steps, for an app that waits in an event loop of its own. When a frame
 * is open, cui_app_frame(app) is cui_app_frame_present(app), cui_app_frame_wait(app, -1) and
 * cui_app_frame_begin(app); before the first frame it skips the first step. */
/* Ends the open frame, if any, and shows it. False once the window was closed or cui_app_quit
 * was called. */
CUI_API bool cui_app_frame_present(cui_app *app);
/* Waits until the next frame is due, as cui_app_frame does: until input or a wakeup when idle,
 * one display period after the last frame began when animating. Each wait inside lasts at most
 * cap seconds (< 0: no limit), so the app can do work of its own in between: an idle wait cut
 * short returns as a due frame would. False once the window was closed or cui_app_quit was
 * called. */
CUI_API bool cui_app_frame_wait(cui_app *app, double cap);
/* Begins the next frame, after which the components run. */
CUI_API void cui_app_frame_begin(cui_app *app);

/* Waiting in the host's event loop instead (X11, Wayland, headless: see cui_app_poll_supported).
 * The host asks what to wait for, waits in its own loop, and hands back what happened:
 *
 *     cui_app_frame_present(app);
 *     for (;;) {
 *         cui_app_poll p;
 *         unsigned fired = 0;
 *         int st = cui_app_poll_prepare(app, &p);
 *         if (st == CUI_APP_POLL_WAIT) fired = <wait for p.events on p.fd, at most p.timeout s>;
 *         if (st != CUI_APP_POLL_STOPPED) st = cui_app_poll_dispatch(app, fired);
 *         if (st == CUI_APP_POLL_STOPPED) <the app ends>;
 *         if (st == CUI_APP_POLL_BEGIN) { cui_app_frame_begin(app); <components>; break; }
 *     }
 *
 * A WAIT is used once: end it with one cui_app_poll_dispatch, or with cui_app_poll_cancel when
 * the host stops waiting for another reason (an error, a cancelled task). Any other call on the
 * app in between (cui_app_set_title, cui_app_screenshot, ...) cancels it as well, because it may
 * read the connection: the host must then stop waiting and prepare again. A dispatch after a
 * cancel is harmless. Events reach the UI context, and its input hooks run, only during
 * cui_app_poll_dispatch; cui_app_poll_prepare never runs app code. */
typedef struct cui_app_poll {
    int fd;            /* the descriptor to wait on, or -1: wait for the timeout only */
    unsigned events;   /* CUI_APP_POLL_READABLE, and CUI_APP_POLL_WRITABLE while output waits to be sent */
    double timeout;    /* seconds until the next frame is due; < 0: no limit */
} cui_app_poll;
enum {   /* cui_app_poll.events, and what fired for cui_app_poll_dispatch: CUI's bits, not poll(2)'s */
    CUI_APP_POLL_READABLE = 1,
    CUI_APP_POLL_WRITABLE = 2,
    CUI_APP_POLL_ERROR = 4     /* the descriptor reported an error or a hangup: the connection is
                                * gone. Dispatch ends the wait, answers CUI_APP_POLL_STOPPED and
                                * cui_app_last_error says why; the app's window calls then do
                                * nothing, and cui_app_destroy releases it without the connection */
};
enum {   /* what cui_app_poll_prepare and cui_app_poll_dispatch return */
    CUI_APP_POLL_STOPPED = -1,   /* the window was closed, cui_app_quit was called or the connection is gone */
    CUI_APP_POLL_BEGIN = 0,      /* prepare: dispatch now with nothing fired; dispatch: begin the frame */
    CUI_APP_POLL_WAIT = 1        /* prepare: wait as told, then dispatch; dispatch: prepare again */
};
/* True when the backend can wait in the host's loop: X11 and Wayland with the connection's
 * descriptor, headless (fd -1, nothing can arrive) with time alone. Elsewhere prepare answers
 * with fd -1 and timeouts of at most 50 ms, and dispatch looks for events each time. */
CUI_API bool cui_app_poll_supported(cui_app *app);
CUI_API int cui_app_poll_prepare(cui_app *app, cui_app_poll *out);
CUI_API int cui_app_poll_dispatch(cui_app *app, unsigned fired);
CUI_API void cui_app_poll_cancel(cui_app *app);

/* Waking the app from another thread, e.g. when a worker has news for the UI: a wait in
 * cui_app_frame or cui_app_frame_wait ends and the next frame begins. (A host waiting in its own
 * loop wakes that loop.) X11, Wayland, headless and Win32 have wakers; elsewhere
 * cui_app_waker_acquire returns NULL. */
typedef struct cui_app_waker cui_app_waker;
/* On the window thread. The reference stays valid after cui_app_destroy, when waking it does
 * nothing. */
CUI_API cui_app_waker *cui_app_waker_acquire(cui_app *app);
/* Any thread. A wake before the wait is kept, and many become one. On X11, Wayland and
 * headless it is a single write(2), safe in a signal handler. */
CUI_API void cui_app_waker_wake(cui_app_waker *waker);
/* Any thread; ends the reference. */
CUI_API void cui_app_waker_release(cui_app_waker *waker);
/* As cui_app_waker_wake, from any thread while the caller knows the app exists; on macOS it
 * posts an application-defined event. */
CUI_API void cui_app_wake(cui_app *app);
/* Why the last cui_app_create (or cui_app_create_with_backdrop) returned NULL; "" when it
 * succeeded. Not synchronized across threads. */
CUI_API const char *cui_app_last_error(void);

/* Creates the app, calls frame() until the window closes, destroys it. */
CUI_API int cui_app_run(const cui_app_desc *desc, void (*frame)(cui_ctx *ui, void *user), void *user);
/* As cui_app_run, with the startup options of cui_app_create_with_backdrop. */
CUI_API int cui_app_run_with_backdrop(const cui_app_desc *desc, cui_window_backdrop backdrop, uint8_t backdrop_opacity,
                                      void (*frame)(cui_ctx *ui, void *user), void *user);
/* The loop form's frame function for the time the system holds the loop, as it does while
 * the user drags the window's edge on Windows and macOS (and with the SDL3 backend). CUI
 * begins a frame, calls frame(ui, user) and presents it, so the content follows the new
 * size instead of stretching the last frame. Pass the function the loop builds its
 * components with: live frames are ordinary frames, and components frame leaves out lose
 * their state during a long drag. NULL, the default, shows the last frame again;
 * cui_app_run sets its own frame function here. cui_app_frame called from frame
 * returns whether the app runs and starts no frame; frame must not destroy the app. Call
 * on the window thread. */
CUI_API void cui_app_set_live_frame(cui_app *app, void (*frame)(cui_ctx *ui, void *user), void *user);

/* The functions below take NULL for "the app that is running", which is how a
 * cui_app_run callback reaches its window: cui_app_quit(NULL). */
/* Ends the loop after the current frame: cui_app_frame returns false, cui_app_run returns. */
CUI_API void cui_app_quit(cui_app *app);
/* Lets the app ask before the window closes, for unsaved work. With intercept on, a request
 * to close (the close button, Alt+F4, Cmd-Q, cui_title_bar's close button) keeps the loop
 * running; cui_app_close_requested then returns true once, and cui_app_quit closes. Turning
 * it off drops a pending request. Call on the window thread. */
CUI_API void cui_app_set_intercept_close(cui_app *app, bool intercept);
/* True once after a close request while interception is on; requests before the call
 * count as one. */
CUI_API bool cui_app_close_requested(cui_app *app);
CUI_API void cui_app_set_title(cui_app *app, const char *title);
/* Switches between the native caption (false) and a caption drawn with
 * cui_title_bar (true) on the existing window. Call on the window thread. If
 * the client size changes during a frame, that frame is not presented. Returns
 * true on success, false if unsupported or if the current window cannot draw
 * the requested caption (for example, a layered Win32 window has no native
 * caption). Win32 only. */
CUI_API bool cui_app_set_custom_title_bar(cui_app *app, bool custom);
/* True if the app draws its own title bar. */
CUI_API bool cui_app_custom_title_bar(cui_app *app);
/* Call the backdrop functions on the window thread. Returns true if the
 * requested role is already in use or is applied immediately. On Win32 with
 * DirectComposition, always-on blur requested before a visible present may
 * return false while pending. Check cui_app_backdrop after presenting; a new
 * valid request replaces a pending one. An unknown value returns false without
 * changing the backdrop. */
CUI_API bool cui_app_set_backdrop(cui_app *app, cui_window_backdrop backdrop);
/* The role in use, after any platform fallback; CUI_BACKDROP_NONE without an app. */
CUI_API cui_window_backdrop cui_app_backdrop(cui_app *app);
/* Sets the opacity of the translucent background (not the controls), including
 * for the next switch to CUI_BACKDROP_TRANSLUCENT: 0 is transparent, 255 opaque.
 * Call on the window thread. cui_app_create and cui_app_run default it to 0, so
 * a window switched to CUI_BACKDROP_TRANSLUCENT without setting it first has a
 * fully transparent background. */
CUI_API void cui_app_set_backdrop_opacity(cui_app *app, uint8_t opacity);
/* The opacity CUI_BACKDROP_TRANSLUCENT uses, or 0 without an app or in the web build. */
CUI_API uint8_t cui_app_backdrop_opacity(cui_app *app);
/* The window's size in logical points (the same units as cui_app_desc.width). */
CUI_API void cui_app_set_size(cui_app *app, int width, int height);
CUI_API cui_vec2 cui_app_size(cui_app *app);
/* Maximizes the window on its display, as the title bar's maximize button does. NULL means the
 * running app, so a cui_app_run callback can call it on its first frame; with the loop form it is
 * fine right after cui_app_create. Nothing happens for a fixed-size window or where the window
 * manager does not support it (an X11 window manager without EWMH). */
CUI_API void cui_app_maximize(cui_app *app);
/* Minimizes the window to the taskbar or the dock. Nothing happens where the window manager
 * does not support it. */
CUI_API void cui_app_minimize(cui_app *app);
/* Undoes a maximize or a minimize: a maximized window gets its normal size and place back, a
 * minimized one comes back as it was before, maximized or not. */
CUI_API void cui_app_restore(cui_app *app);
/* Normal, maximized or minimized, as the system reports it now. On X11 the window manager
 * carries out what cui_app_maximize, cui_app_minimize and cui_app_restore ask for, so the new
 * state can take a few frames to show here. */
CUI_API cui_window_state cui_app_window_state(cui_app *app);
/* Moves the window so the top-left corner of its content is at x, y, in the desktop
 * coordinates of cui_window_placement. Meant for a normal window: on Windows a maximized or
 * minimized one takes the new place when it is restored; elsewhere the window manager decides.
 * Nothing happens where windows cannot place themselves (Wayland). */
CUI_API void cui_app_set_position(cui_app *app, int x, int y);
/* Writes the window's normal size and place, and whether it is or comes back maximized, to
 * out, also while it is maximized or minimized, so an app can save them when it closes.
 * Returns false when there is no app. */
CUI_API bool cui_app_placement(cui_app *app, cui_window_placement *out);
/* Starts or stops following the OS light/dark setting, as cui_app_desc.follow_system_theme
 * does at creation, for a theme switcher with Light, Dark and System. Starting applies the
 * OS setting at once, where the platform reports one. Stopping keeps the current theme, so
 * a cui_set_theme after it lasts. Later OS changes are followed on Windows and macOS. */
CUI_API void cui_app_follow_system_theme(cui_app *app, bool follow);
/* True when the software renderer is drawing (no usable OpenGL, or it was asked for). */
CUI_API bool cui_app_is_software(cui_app *app);
/* HWND, NSWindow*, X11 Window (cast to uintptr_t), SDL_Window* or GLFWwindow*. */
CUI_API void *cui_app_native_window(cui_app *app);
/* Name of the active backend: "win32", "cocoa", "x11", "wayland", "headless", "sdl2", "glfw".
 * With several (CUI_PLATFORM=linux), the one chosen for the app. */
CUI_API const char *cui_app_backend(cui_app *app);

/* Native file dialogs. Blocking; returns true and writes the chosen path
 * (UTF-8) to out when the user confirms. On Linux this uses zenity or
 * kdialog when installed. Pass NULL as app to use the current app (handy in
 * cui_app_run callbacks). On Windows the folder chooser also works when the
 * calling thread already uses a multithreaded COM apartment. */
typedef enum cui_file_dialog_kind { CUI_FILE_OPEN = 0, CUI_FILE_SAVE, CUI_FILE_FOLDER } cui_file_dialog_kind;
typedef struct cui_file_dialog_opts {
    cui_file_dialog_kind kind;
    const char *title;
    const char *filter_name;    /* e.g. "Images" */
    const char *filter;         /* extensions separated by ';', e.g. "png;jpg" */
    const char *default_name;   /* save dialogs: suggested name, optionally with its directory on Windows */
} cui_file_dialog_opts;
CUI_API bool cui_app_file_dialog(cui_app *app, const cui_file_dialog_opts *opts, char *out, size_t cap);

/* Opens a URL or file with the system's default handler. */
CUI_API bool cui_app_open_url(const char *url);

/* Renders the entire current UI into an RGBA buffer (any backend).
 * The buffer can be empty or reused. Returns false when it is too small or
 * when a window frame change invalidated the current UI viewport. */
CUI_API bool cui_app_screenshot(cui_app *app, void *rgba, int width, int height);

#ifdef __cplusplus
}
#endif

#endif /* CUI_APP_H */
