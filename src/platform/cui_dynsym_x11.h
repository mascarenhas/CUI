/* The X11 backend's system library, loaded with dlopen in a build with several backends
 * (CUI_PLATFORM=linux; see cui_dynsym.c). Included by cui_app_x11.c after the Xlib headers, so
 * that every Xlib call, the ones inside Xlib's macros included, goes through the table. */
#ifndef CUI_DYNSYM_X11_H
#define CUI_DYNSYM_X11_H

#include <stdbool.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/Xresource.h>

/* libX11.so.6 */
#define CUI__DYN_X11(X) \
    X(XAllocClassHint) X(XAllocSizeHints) X(XChangeProperty) X(XCheckTypedWindowEvent) X(XCloseDisplay) \
    X(XCloseIM) X(XConvertSelection) X(XCreateColormap) X(XCreateFontCursor) X(XCreateFontSet) X(XCreateGC) \
    X(XCreateIC) X(XCreateImage) X(XCreateWindow) X(XDefineCursor) X(XDestroyIC) X(XDestroyWindow) \
    X(XEventsQueued) X(XFilterEvent) X(XFlush) X(XFree) X(XFreeColormap) X(XFreeCursor) X(XFreeFontSet) \
    X(XFreeGC) X(XFreeStringList) X(XGetICValues) X(XGetIMValues) X(XGetSelectionOwner) X(XGetWindowProperty) \
    X(XIconifyWindow) X(XInitThreads) X(XInternAtom) X(XLookupKeysym) X(XLookupString) X(XMapWindow) \
    X(XMoveWindow) X(XNextEvent) X(XOpenDisplay) X(XOpenIM) X(XPending) X(XPutImage) X(XResizeWindow) \
    X(XResourceManagerString) X(XSelectInput) X(XSendEvent) X(XSetClassHint) X(XSetErrorHandler) \
    X(XSetICFocus) X(XSetICValues) X(XSetLocaleModifiers) X(XSetSelectionOwner) X(XSetWMNormalHints) \
    X(XSetWMProtocols) X(XStoreName) X(XSync) X(XTranslateCoordinates) X(XUnsetICFocus) \
    X(XVaCreateNestedList) X(XrmDestroyDatabase) X(XrmGetResource) X(XrmGetStringDatabase) X(XrmInitialize) \
    X(Xutf8LookupString)

#define CUI__DYN_FIELD(name) __typeof__(&name) p_##name;
typedef struct { CUI__DYN_X11(CUI__DYN_FIELD) } cui__dyn_x11_table;
#undef CUI__DYN_FIELD

extern cui__dyn_x11_table cui__dyn_x11;

/* Loads libX11 (once; it stays loaded): false with the reason given to cui__app_set_error
 * when it is missing or lacks a function. */
bool cui__dyn_load_x11(void);

#ifndef CUI_DYNSYM_NO_REDIRECT
#define XAllocClassHint (*cui__dyn_x11.p_XAllocClassHint)
#define XAllocSizeHints (*cui__dyn_x11.p_XAllocSizeHints)
#define XChangeProperty (*cui__dyn_x11.p_XChangeProperty)
#define XCheckTypedWindowEvent (*cui__dyn_x11.p_XCheckTypedWindowEvent)
#define XCloseDisplay (*cui__dyn_x11.p_XCloseDisplay)
#define XCloseIM (*cui__dyn_x11.p_XCloseIM)
#define XConvertSelection (*cui__dyn_x11.p_XConvertSelection)
#define XCreateColormap (*cui__dyn_x11.p_XCreateColormap)
#define XCreateFontCursor (*cui__dyn_x11.p_XCreateFontCursor)
#define XCreateFontSet (*cui__dyn_x11.p_XCreateFontSet)
#define XCreateGC (*cui__dyn_x11.p_XCreateGC)
#define XCreateIC (*cui__dyn_x11.p_XCreateIC)
#define XCreateImage (*cui__dyn_x11.p_XCreateImage)
#define XCreateWindow (*cui__dyn_x11.p_XCreateWindow)
#define XDefineCursor (*cui__dyn_x11.p_XDefineCursor)
#define XDestroyIC (*cui__dyn_x11.p_XDestroyIC)
#define XDestroyWindow (*cui__dyn_x11.p_XDestroyWindow)
#define XEventsQueued (*cui__dyn_x11.p_XEventsQueued)
#define XFilterEvent (*cui__dyn_x11.p_XFilterEvent)
#define XFlush (*cui__dyn_x11.p_XFlush)
#define XFree (*cui__dyn_x11.p_XFree)
#define XFreeColormap (*cui__dyn_x11.p_XFreeColormap)
#define XFreeCursor (*cui__dyn_x11.p_XFreeCursor)
#define XFreeFontSet (*cui__dyn_x11.p_XFreeFontSet)
#define XFreeGC (*cui__dyn_x11.p_XFreeGC)
#define XFreeStringList (*cui__dyn_x11.p_XFreeStringList)
#define XGetICValues (*cui__dyn_x11.p_XGetICValues)
#define XGetIMValues (*cui__dyn_x11.p_XGetIMValues)
#define XGetSelectionOwner (*cui__dyn_x11.p_XGetSelectionOwner)
#define XGetWindowProperty (*cui__dyn_x11.p_XGetWindowProperty)
#define XIconifyWindow (*cui__dyn_x11.p_XIconifyWindow)
#define XInitThreads (*cui__dyn_x11.p_XInitThreads)
#define XInternAtom (*cui__dyn_x11.p_XInternAtom)
#define XLookupKeysym (*cui__dyn_x11.p_XLookupKeysym)
#define XLookupString (*cui__dyn_x11.p_XLookupString)
#define XMapWindow (*cui__dyn_x11.p_XMapWindow)
#define XMoveWindow (*cui__dyn_x11.p_XMoveWindow)
#define XNextEvent (*cui__dyn_x11.p_XNextEvent)
#define XOpenDisplay (*cui__dyn_x11.p_XOpenDisplay)
#define XOpenIM (*cui__dyn_x11.p_XOpenIM)
#define XPending (*cui__dyn_x11.p_XPending)
#define XPutImage (*cui__dyn_x11.p_XPutImage)
#define XResizeWindow (*cui__dyn_x11.p_XResizeWindow)
#define XResourceManagerString (*cui__dyn_x11.p_XResourceManagerString)
#define XSelectInput (*cui__dyn_x11.p_XSelectInput)
#define XSendEvent (*cui__dyn_x11.p_XSendEvent)
#define XSetClassHint (*cui__dyn_x11.p_XSetClassHint)
#define XSetErrorHandler (*cui__dyn_x11.p_XSetErrorHandler)
#define XSetICFocus (*cui__dyn_x11.p_XSetICFocus)
#define XSetICValues (*cui__dyn_x11.p_XSetICValues)
#define XSetLocaleModifiers (*cui__dyn_x11.p_XSetLocaleModifiers)
#define XSetSelectionOwner (*cui__dyn_x11.p_XSetSelectionOwner)
#define XSetWMNormalHints (*cui__dyn_x11.p_XSetWMNormalHints)
#define XSetWMProtocols (*cui__dyn_x11.p_XSetWMProtocols)
#define XStoreName (*cui__dyn_x11.p_XStoreName)
#define XSync (*cui__dyn_x11.p_XSync)
#define XTranslateCoordinates (*cui__dyn_x11.p_XTranslateCoordinates)
#define XUnsetICFocus (*cui__dyn_x11.p_XUnsetICFocus)
#define XVaCreateNestedList (*cui__dyn_x11.p_XVaCreateNestedList)
#define XrmDestroyDatabase (*cui__dyn_x11.p_XrmDestroyDatabase)
#define XrmGetResource (*cui__dyn_x11.p_XrmGetResource)
#define XrmGetStringDatabase (*cui__dyn_x11.p_XrmGetStringDatabase)
#define XrmInitialize (*cui__dyn_x11.p_XrmInitialize)
#define Xutf8LookupString (*cui__dyn_x11.p_Xutf8LookupString)
#endif

#endif
