// =====================================================================
//  NEON PALMS - platform_linux.cpp
//  X11 + GLX + ALSA, all loaded at runtime with dlopen, so building
//  needs no X11/GL/ALSA development packages - only a C++ compiler.
// =====================================================================
#include "platform.h"
#include <dlfcn.h>
#include <time.h>
#include <unistd.h>
#include <pthread.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <errno.h>

Input g_in;

// ---------------------------------------------------------------------
//  Minimal Xlib / GLX declarations (ABI compatible with libX11/libGL)
// ---------------------------------------------------------------------
typedef unsigned long XID;
typedef XID Window;
typedef XID Colormap;
typedef XID Cursor;
typedef XID Pixmap;
typedef XID Drawable;
typedef XID KeySym;
typedef unsigned long Atom;
typedef unsigned long XTime;
typedef unsigned long VisualID;
typedef int XBool;
typedef int XStatus;
struct Display;
struct Visual;

struct XVisualInfo {
    Visual* visual;
    VisualID visualid;
    int screen;
    int depth;
    int c_class;
    unsigned long red_mask, green_mask, blue_mask;
    int colormap_size;
    int bits_per_rgb;
};
struct XSetWindowAttributes {
    Pixmap background_pixmap;
    unsigned long background_pixel;
    Pixmap border_pixmap;
    unsigned long border_pixel;
    int bit_gravity;
    int win_gravity;
    int backing_store;
    unsigned long backing_planes;
    unsigned long backing_pixel;
    XBool save_under;
    long event_mask;
    long do_not_propagate_mask;
    XBool override_redirect;
    Colormap colormap;
    Cursor cursor;
};
struct XKeyEvent {
    int type; unsigned long serial; XBool send_event; Display* display; Window window;
    Window root; Window subwindow; XTime time; int x, y; int x_root, y_root;
    unsigned int state; unsigned int keycode; XBool same_screen;
};
struct XButtonEvent {
    int type; unsigned long serial; XBool send_event; Display* display; Window window;
    Window root; Window subwindow; XTime time; int x, y; int x_root, y_root;
    unsigned int state; unsigned int button; XBool same_screen;
};
struct XMotionEvent {
    int type; unsigned long serial; XBool send_event; Display* display; Window window;
    Window root; Window subwindow; XTime time; int x, y; int x_root, y_root;
    unsigned int state; char is_hint; XBool same_screen;
};
struct XConfigureEvent {
    int type; unsigned long serial; XBool send_event; Display* display; Window event;
    Window window; int x, y; int width, height; int border_width; Window above; XBool override_redirect;
};
struct XClientMessageEvent {
    int type; unsigned long serial; XBool send_event; Display* display; Window window;
    Atom message_type; int format;
    union { char b[20]; short s[10]; long l[5]; } data;
};
struct XFocusChangeEvent {
    int type; unsigned long serial; XBool send_event; Display* display; Window window;
    int mode; int detail;
};
union XEvent {
    int type;
    XKeyEvent xkey;
    XButtonEvent xbutton;
    XMotionEvent xmotion;
    XConfigureEvent xconfigure;
    XClientMessageEvent xclient;
    XFocusChangeEvent xfocus;
    long pad[24];
};
struct XColor {
    unsigned long pixel;
    unsigned short red, green, blue;
    char flags;
    char pad;
};

enum {
    X_KeyPress = 2, X_KeyRelease = 3, X_ButtonPress = 4, X_ButtonRelease = 5, X_MotionNotify = 6,
    X_FocusIn = 9, X_FocusOut = 10, X_ConfigureNotify = 22, X_ClientMessage = 33
};
#define X_KeyPressMask (1L << 0)
#define X_KeyReleaseMask (1L << 1)
#define X_ButtonPressMask (1L << 2)
#define X_ButtonReleaseMask (1L << 3)
#define X_PointerMotionMask (1L << 6)
#define X_ExposureMask (1L << 15)
#define X_StructureNotifyMask (1L << 17)
#define X_SubstructureNotifyMask (1L << 19)
#define X_SubstructureRedirectMask (1L << 20)
#define X_FocusChangeMask (1L << 21)
#define X_CWBackPixel (1L << 1)
#define X_CWBorderPixel (1L << 3)
#define X_CWEventMask (1L << 11)
#define X_CWColormap (1L << 13)

typedef struct GLXContextRec* GLXContext;
typedef struct GLXFBConfigRec* GLXFBConfig;

#define XFN(ret, name, args) typedef ret(*PFN_##name) args; static PFN_##name p##name;
XFN(Display*, XOpenDisplay, (const char*))
XFN(int, XCloseDisplay, (Display*))
XFN(int, XDefaultScreen, (Display*))
XFN(Window, XRootWindow, (Display*, int))
XFN(Colormap, XCreateColormap, (Display*, Window, Visual*, int))
XFN(Window, XCreateWindow, (Display*, Window, int, int, unsigned int, unsigned int, unsigned int, int, unsigned int, Visual*, unsigned long, XSetWindowAttributes*))
XFN(int, XMapWindow, (Display*, Window))
XFN(int, XStoreName, (Display*, Window, const char*))
XFN(Atom, XInternAtom, (Display*, const char*, XBool))
XFN(XStatus, XSetWMProtocols, (Display*, Window, Atom*, int))
XFN(int, XPending, (Display*))
XFN(int, XNextEvent, (Display*, XEvent*))
XFN(KeySym, XLookupKeysym, (XKeyEvent*, int))
XFN(int, XFlush, (Display*))
XFN(int, XFree, (void*))
XFN(int, XDestroyWindow, (Display*, Window))
XFN(int, XGrabPointer, (Display*, Window, XBool, unsigned int, int, int, Window, Cursor, XTime))
XFN(int, XUngrabPointer, (Display*, XTime))
XFN(int, XWarpPointer, (Display*, Window, Window, int, int, unsigned int, unsigned int, int, int))
XFN(int, XDefineCursor, (Display*, Window, Cursor))
XFN(int, XUndefineCursor, (Display*, Window))
XFN(Pixmap, XCreateBitmapFromData, (Display*, Drawable, const char*, unsigned int, unsigned int))
XFN(Cursor, XCreatePixmapCursor, (Display*, Pixmap, Pixmap, XColor*, XColor*, unsigned int, unsigned int))
XFN(int, XFreePixmap, (Display*, Pixmap))
XFN(XStatus, XSendEvent, (Display*, Window, XBool, long, XEvent*))
XFN(XBool, XkbSetDetectableAutoRepeat, (Display*, XBool, XBool*))
XFN(int, XSync, (Display*, XBool))

XFN(GLXFBConfig*, glXChooseFBConfig, (Display*, int, const int*, int*))
XFN(XVisualInfo*, glXGetVisualFromFBConfig, (Display*, GLXFBConfig))
XFN(XBool, glXMakeCurrent, (Display*, Drawable, GLXContext))
XFN(void, glXSwapBuffers, (Display*, Drawable))
XFN(void*, glXGetProcAddressARB, (const unsigned char*))
XFN(void, glXDestroyContext, (Display*, GLXContext))
typedef GLXContext (*PFN_glXCreateContextAttribsARB)(Display*, GLXFBConfig, GLXContext, XBool, const int*);
typedef void (*PFN_glXSwapIntervalEXT)(Display*, Drawable, int);
typedef int (*PFN_glXSwapIntervalMESA)(unsigned int);

static void* g_libX11;
static void* g_libGL;
static Display* g_dpy;
static Window g_win;
static GLXContext g_ctx;
static Atom g_wmDelete, g_netWmState, g_netWmStateFullscreen;
static Cursor g_hiddenCursor;
static bool g_captured, g_wantCapture, g_fullscreen;
static int g_lastMX, g_lastMY;
static bool g_warped;
static double g_t0;
static PFN_glXSwapIntervalEXT pglXSwapIntervalEXT;
static PFN_glXSwapIntervalMESA pglXSwapIntervalMESA;

static void* load_sym(void* lib, const char* name, bool required) {
    void* p = dlsym(lib, name);
    if (!p && required) {
        char msg[256];
        snprintf(msg, sizeof(msg), "Missing symbol: %s", name);
        plat_fatal(msg);
    }
    return p;
}
#define LOADX(lib, name) p##name = (PFN_##name)load_sym(lib, #name, true)

static int map_keysym(KeySym ks) {
    if (ks >= 'a' && ks <= 'z') return (int)(ks - 'a' + 'A');
    if (ks >= 'A' && ks <= 'Z') return (int)ks;
    if (ks >= '0' && ks <= '9') return (int)ks;
    switch (ks) {
        case 0x20: return KEY_SPACE;
        case 0xff1b: return KEY_ESCAPE;
        case 0xff0d: case 0xff8d: return KEY_ENTER;
        case 0xff09: return KEY_TAB;
        case 0xff08: return KEY_BACKSPACE;
        case 0xffe1: return KEY_LSHIFT;
        case 0xffe2: return KEY_RSHIFT;
        case 0xffe3: return KEY_LCTRL;
        case 0xffe4: return KEY_RCTRL;
        case 0xffe9: return KEY_LALT;
        case 0xffea: case 0xfe03: return KEY_RALT;
        case 0xff51: return KEY_LEFT;
        case 0xff52: return KEY_UP;
        case 0xff53: return KEY_RIGHT;
        case 0xff54: return KEY_DOWN;
        case 0xff55: return KEY_PAGEUP;
        case 0xff56: return KEY_PAGEDOWN;
        case 0xff50: return KEY_HOME;
        case 0xff57: return KEY_END;
        case 0xff63: return KEY_INSERT;
        case 0xffff: return KEY_DELETE;
        case 0x2d: return KEY_MINUS;
        case 0x3d: return KEY_EQUALS;
        case 0x2c: return KEY_COMMA;
        case 0x2e: return KEY_PERIOD;
        case 0x2f: return KEY_SLASH;
        case 0x60: return KEY_GRAVE;
        case 0xffab: return KEY_KP_ADD;
        case 0xffad: return KEY_KP_SUB;
        default: break;
    }
    if (ks >= 0xffbe && ks <= 0xffc9) return KEY_F1 + (int)(ks - 0xffbe);
    return KEY_NONE;
}

double plat_time() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + ts.tv_nsec * 1e-9 - g_t0;
}

void plat_sleep_ms(int ms) {
    if (ms <= 0) return;
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (ms % 1000) * 1000000L;
    nanosleep(&ts, 0);
}

void plat_fatal(const char* msg) {
    log_msg("FATAL: %s", msg);
    fprintf(stderr, "\n*** NEON PALMS fatal error ***\n%s\n", msg);
    exit(1);
}

static char g_dataDir[1024];
const char* plat_data_dir() {
    if (g_dataDir[0]) return g_dataDir;
    const char* xdg = getenv("XDG_DATA_HOME");
    const char* home = getenv("HOME");
    if (xdg && xdg[0]) snprintf(g_dataDir, sizeof(g_dataDir), "%s/neonpalms/", xdg);
    else if (home && home[0]) {
        char tmp[1024];
        snprintf(tmp, sizeof(tmp), "%s/.local", home); mkdir(tmp, 0755);
        snprintf(tmp, sizeof(tmp), "%s/.local/share", home); mkdir(tmp, 0755);
        snprintf(g_dataDir, sizeof(g_dataDir), "%s/.local/share/neonpalms/", home);
    } else snprintf(g_dataDir, sizeof(g_dataDir), "./");
    mkdir(g_dataDir, 0755);
    return g_dataDir;
}

void* plat_gl_proc(const char* name) {
    void* p = 0;
    if (pglXGetProcAddressARB) p = pglXGetProcAddressARB((const unsigned char*)name);
    if (!p) p = dlsym(g_libGL, name);
    return p;
}

void plat_set_title(const char* title) {
    if (g_dpy && g_win) pXStoreName(g_dpy, g_win, title);
}

bool plat_init(const char* title, int w, int h, bool fullscreen) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    g_t0 = (double)ts.tv_sec + ts.tv_nsec * 1e-9;

    g_libX11 = dlopen("libX11.so.6", RTLD_NOW | RTLD_GLOBAL);
    if (!g_libX11) g_libX11 = dlopen("libX11.so", RTLD_NOW | RTLD_GLOBAL);
    if (!g_libX11) plat_fatal("Could not load libX11.so.6 - is an X11 (or XWayland) display available?");
    g_libGL = dlopen("libGL.so.1", RTLD_NOW | RTLD_GLOBAL);
    if (!g_libGL) g_libGL = dlopen("libGL.so", RTLD_NOW | RTLD_GLOBAL);
    if (!g_libGL) plat_fatal("Could not load libGL.so.1 - please install OpenGL drivers (mesa).");

    LOADX(g_libX11, XOpenDisplay); LOADX(g_libX11, XCloseDisplay); LOADX(g_libX11, XDefaultScreen);
    LOADX(g_libX11, XRootWindow); LOADX(g_libX11, XCreateColormap); LOADX(g_libX11, XCreateWindow);
    LOADX(g_libX11, XMapWindow); LOADX(g_libX11, XStoreName); LOADX(g_libX11, XInternAtom);
    LOADX(g_libX11, XSetWMProtocols); LOADX(g_libX11, XPending); LOADX(g_libX11, XNextEvent);
    LOADX(g_libX11, XLookupKeysym); LOADX(g_libX11, XFlush); LOADX(g_libX11, XFree);
    LOADX(g_libX11, XDestroyWindow); LOADX(g_libX11, XGrabPointer); LOADX(g_libX11, XUngrabPointer);
    LOADX(g_libX11, XWarpPointer); LOADX(g_libX11, XDefineCursor); LOADX(g_libX11, XUndefineCursor);
    LOADX(g_libX11, XCreateBitmapFromData); LOADX(g_libX11, XCreatePixmapCursor); LOADX(g_libX11, XFreePixmap);
    LOADX(g_libX11, XSendEvent); LOADX(g_libX11, XSync);
    pXkbSetDetectableAutoRepeat = (PFN_XkbSetDetectableAutoRepeat)load_sym(g_libX11, "XkbSetDetectableAutoRepeat", false);

    LOADX(g_libGL, glXChooseFBConfig); LOADX(g_libGL, glXGetVisualFromFBConfig);
    LOADX(g_libGL, glXMakeCurrent); LOADX(g_libGL, glXSwapBuffers); LOADX(g_libGL, glXDestroyContext);
    pglXGetProcAddressARB = (PFN_glXGetProcAddressARB)load_sym(g_libGL, "glXGetProcAddressARB", false);
    if (!pglXGetProcAddressARB) pglXGetProcAddressARB = (PFN_glXGetProcAddressARB)load_sym(g_libGL, "glXGetProcAddress", true);

    g_dpy = pXOpenDisplay(0);
    if (!g_dpy) plat_fatal("Cannot open X display. Run from a graphical desktop session.");
    int screen = pXDefaultScreen(g_dpy);
    Window root = pXRootWindow(g_dpy, screen);

    const int fbAttribs[] = {
        0x8012 /*GLX_X_RENDERABLE*/, 1,
        0x8010 /*GLX_DRAWABLE_TYPE*/, 0x1 /*GLX_WINDOW_BIT*/,
        0x8011 /*GLX_RENDER_TYPE*/, 0x1 /*GLX_RGBA_BIT*/,
        0x22 /*GLX_X_VISUAL_TYPE*/, 0x8002 /*GLX_TRUE_COLOR*/,
        8 /*RED*/, 8, 9 /*GREEN*/, 8, 10 /*BLUE*/, 8, 11 /*ALPHA*/, 8,
        12 /*DEPTH*/, 24, 13 /*STENCIL*/, 8,
        5 /*GLX_DOUBLEBUFFER*/, 1,
        0
    };
    int fbCount = 0;
    GLXFBConfig* fbc = pglXChooseFBConfig(g_dpy, screen, fbAttribs, &fbCount);
    if (!fbc || fbCount == 0) {
        const int fbAttribs2[] = { 0x8010, 0x1, 0x8011, 0x1, 8, 8, 9, 8, 10, 8, 12, 24, 5, 1, 0 };
        fbc = pglXChooseFBConfig(g_dpy, screen, fbAttribs2, &fbCount);
    }
    if (!fbc || fbCount == 0) plat_fatal("No suitable GLX framebuffer config found.");
    GLXFBConfig cfg = fbc[0];
    XVisualInfo* vi = pglXGetVisualFromFBConfig(g_dpy, cfg);
    if (!vi) plat_fatal("glXGetVisualFromFBConfig failed.");

    XSetWindowAttributes swa;
    memset(&swa, 0, sizeof(swa));
    swa.colormap = pXCreateColormap(g_dpy, root, vi->visual, 0);
    swa.border_pixel = 0;
    swa.background_pixel = 0;
    swa.event_mask = X_KeyPressMask | X_KeyReleaseMask | X_ButtonPressMask | X_ButtonReleaseMask |
                     X_PointerMotionMask | X_ExposureMask | X_StructureNotifyMask | X_FocusChangeMask;
    g_win = pXCreateWindow(g_dpy, root, 0, 0, (unsigned)w, (unsigned)h, 0, vi->depth, 1 /*InputOutput*/,
                           vi->visual, X_CWBorderPixel | X_CWColormap | X_CWEventMask | X_CWBackPixel, &swa);
    if (!g_win) plat_fatal("XCreateWindow failed.");
    pXFree(vi);
    pXStoreName(g_dpy, g_win, title);
    g_wmDelete = pXInternAtom(g_dpy, "WM_DELETE_WINDOW", 0);
    pXSetWMProtocols(g_dpy, g_win, &g_wmDelete, 1);
    g_netWmState = pXInternAtom(g_dpy, "_NET_WM_STATE", 0);
    g_netWmStateFullscreen = pXInternAtom(g_dpy, "_NET_WM_STATE_FULLSCREEN", 0);
    if (pXkbSetDetectableAutoRepeat) pXkbSetDetectableAutoRepeat(g_dpy, 1, 0);
    pXMapWindow(g_dpy, g_win);

    static const char blank[8] = {0};
    Pixmap bm = pXCreateBitmapFromData(g_dpy, g_win, blank, 8, 8);
    XColor black;
    memset(&black, 0, sizeof(black));
    g_hiddenCursor = pXCreatePixmapCursor(g_dpy, bm, bm, &black, &black, 0, 0);
    pXFreePixmap(g_dpy, bm);

    PFN_glXCreateContextAttribsARB createCtx =
        (PFN_glXCreateContextAttribsARB)pglXGetProcAddressARB((const unsigned char*)"glXCreateContextAttribsARB");
    if (!createCtx) plat_fatal("glXCreateContextAttribsARB not available (OpenGL 3.3 required).");
    const int ctxAttribs[] = {
        0x2091 /*MAJOR*/, 3, 0x2092 /*MINOR*/, 3,
        0x9126 /*PROFILE_MASK*/, 0x1 /*CORE*/,
        0
    };
    g_ctx = createCtx(g_dpy, cfg, 0, 1, ctxAttribs);
    if (!g_ctx) {
        const int ctxAttribs2[] = { 0x2091, 3, 0x2092, 3, 0x9126, 0x2 /*COMPAT*/, 0 };
        g_ctx = createCtx(g_dpy, cfg, 0, 1, ctxAttribs2);
    }
    pXFree(fbc);
    if (!g_ctx) plat_fatal("Could not create an OpenGL 3.3 context. Please update your graphics drivers.");
    pXSync(g_dpy, 0);
    if (!pglXMakeCurrent(g_dpy, g_win, g_ctx)) plat_fatal("glXMakeCurrent failed.");

    pglXSwapIntervalEXT = (PFN_glXSwapIntervalEXT)pglXGetProcAddressARB((const unsigned char*)"glXSwapIntervalEXT");
    pglXSwapIntervalMESA = (PFN_glXSwapIntervalMESA)pglXGetProcAddressARB((const unsigned char*)"glXSwapIntervalMESA");

    memset(&g_in, 0, sizeof(g_in));
    g_in.width = w;
    g_in.height = h;
    g_in.focused = true;
    if (fullscreen) plat_set_fullscreen(true);
    return true;
}

void plat_set_vsync(bool on) {
    if (pglXSwapIntervalEXT) pglXSwapIntervalEXT(g_dpy, g_win, on ? 1 : 0);
    else if (pglXSwapIntervalMESA) pglXSwapIntervalMESA(on ? 1 : 0);
}

void plat_set_fullscreen(bool on) {
    XEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = X_ClientMessage;
    ev.xclient.window = g_win;
    ev.xclient.message_type = g_netWmState;
    ev.xclient.format = 32;
    ev.xclient.data.l[0] = on ? 1 : 0;
    ev.xclient.data.l[1] = (long)g_netWmStateFullscreen;
    ev.xclient.data.l[2] = 0;
    ev.xclient.data.l[3] = 1;
    pXSendEvent(g_dpy, pXRootWindow(g_dpy, pXDefaultScreen(g_dpy)), 0,
                X_SubstructureNotifyMask | X_SubstructureRedirectMask, &ev);
    pXFlush(g_dpy);
    g_fullscreen = on;
}
bool plat_is_fullscreen() { return g_fullscreen; }

static void apply_capture(bool on) {
    if (on == g_captured) return;
    if (on) {
        int r = pXGrabPointer(g_dpy, g_win, 1, (unsigned)(X_ButtonPressMask | X_ButtonReleaseMask | X_PointerMotionMask),
                              1, 1, g_win, g_hiddenCursor, 0);
        pXDefineCursor(g_dpy, g_win, g_hiddenCursor);
        (void)r;
        g_captured = true;
        g_warped = false;
    } else {
        pXUngrabPointer(g_dpy, 0);
        pXUndefineCursor(g_dpy, g_win);
        g_captured = false;
    }
    pXFlush(g_dpy);
}
void plat_capture_mouse(bool on) {
    g_wantCapture = on;
    apply_capture(on && g_in.focused);
}
bool plat_mouse_captured() { return g_wantCapture; }

// --- joystick (/dev/input/js0) ---
static int g_jsFd = -1;
static double g_jsRetry = 0;
static float g_jsAxis[8];
struct JsEvent { u32 time; i16 value; u8 type; u8 number; };
static void poll_joystick() {
    if (g_jsFd < 0) {
        double t = plat_time();
        if (t < g_jsRetry) return;
        g_jsRetry = t + 3.0;
        g_jsFd = open("/dev/input/js0", O_RDONLY | O_NONBLOCK);
        if (g_jsFd < 0) { g_in.pad = false; return; }
        memset(g_jsAxis, 0, sizeof(g_jsAxis));
        g_jsAxis[2] = g_jsAxis[5] = -1;
    }
    JsEvent e;
    for (;;) {
        ssize_t n = read(g_jsFd, &e, sizeof(e));
        if (n != (ssize_t)sizeof(e)) {
            if (n < 0 && errno != EAGAIN) { close(g_jsFd); g_jsFd = -1; g_in.pad = false; }
            break;
        }
        u8 type = e.type & 0x7f;
        if (type == 1) {
            static const int map[11] = { PAD_A, PAD_B, PAD_X, PAD_Y, PAD_LB, PAD_RB, PAD_BACK, PAD_START, -1, PAD_LS, PAD_RS };
            if (e.number < 11 && map[e.number] >= 0) input_pad_button(&g_in, map[e.number], e.value != 0);
        } else if (type == 2 && e.number < 8) {
            g_jsAxis[e.number] = e.value / 32767.0f;
        }
    }
    g_in.pad = true;
    g_in.lx = g_jsAxis[0];
    g_in.ly = -g_jsAxis[1];
    g_in.lt = (g_jsAxis[2] + 1) * 0.5f;
    g_in.rx = g_jsAxis[3];
    g_in.ry = -g_jsAxis[4];
    g_in.rt = (g_jsAxis[5] + 1) * 0.5f;
    input_pad_button(&g_in, PAD_LEFT, g_jsAxis[6] < -0.5f);
    input_pad_button(&g_in, PAD_RIGHT, g_jsAxis[6] > 0.5f);
    input_pad_button(&g_in, PAD_UP, g_jsAxis[7] < -0.5f);
    input_pad_button(&g_in, PAD_DOWN, g_jsAxis[7] > 0.5f);
}

void plat_poll() {
    input_begin_frame(&g_in);
    while (pXPending(g_dpy)) {
        XEvent ev;
        pXNextEvent(g_dpy, &ev);
        switch (ev.type) {
            case X_KeyPress:
            case X_KeyRelease: {
                KeySym ks = pXLookupKeysym(&ev.xkey, 0);
                int k = map_keysym(ks);
                input_key_event(&g_in, k, ev.type == X_KeyPress);
                if (ev.type == X_KeyPress && k == KEY_ENTER && (g_in.down[KEY_LALT] || g_in.down[KEY_RALT]))
                    plat_set_fullscreen(!g_fullscreen);
            } break;
            case X_ButtonPress:
            case X_ButtonRelease: {
                unsigned b = ev.xbutton.button;
                bool down = ev.type == X_ButtonPress;
                if (b == 1) input_mouse_event(&g_in, 0, down);
                else if (b == 3) input_mouse_event(&g_in, 1, down);
                else if (b == 2) input_mouse_event(&g_in, 2, down);
                else if (b == 4 && down) g_in.wheel += 1;
                else if (b == 5 && down) g_in.wheel -= 1;
            } break;
            case X_MotionNotify: {
                int x = ev.xmotion.x, y = ev.xmotion.y;
                if (g_captured) {
                    if (g_warped && x == g_in.width / 2 && y == g_in.height / 2) {
                        g_warped = false;  // the event generated by our own warp
                    } else {
                        g_in.mdx += (float)(x - g_lastMX);
                        g_in.mdy += (float)(y - g_lastMY);
                    }
                }
                g_lastMX = x;
                g_lastMY = y;
                g_in.mx = x;
                g_in.my = y;
            } break;
            case X_ConfigureNotify:
                g_in.width = ev.xconfigure.width;
                g_in.height = ev.xconfigure.height;
                break;
            case X_FocusIn:
                g_in.focused = true;
                if (g_wantCapture) apply_capture(true);
                break;
            case X_FocusOut:
                g_in.focused = false;
                input_clear_all(&g_in);
                apply_capture(false);
                break;
            case X_ClientMessage:
                if ((Atom)ev.xclient.data.l[0] == g_wmDelete) g_in.quit = true;
                break;
            default: break;
        }
    }
    if (g_captured) {
        int cx = g_in.width / 2, cy = g_in.height / 2;
        static double warpTime = 0;
        if (g_warped && plat_time() - warpTime > 0.25) g_warped = false;
        if (!g_warped && (abs(g_lastMX - cx) > g_in.width / 4 || abs(g_lastMY - cy) > g_in.height / 4)) {
            pXWarpPointer(g_dpy, 0, g_win, 0, 0, 0, 0, cx, cy);
            g_warped = true;
            warpTime = plat_time();
            pXFlush(g_dpy);
        }
    }
    poll_joystick();
}

void plat_swap() { pglXSwapBuffers(g_dpy, g_win); }

// ---------------------------------------------------------------------
//  Audio (ALSA via dlopen)
// ---------------------------------------------------------------------
typedef struct snd_pcm snd_pcm_t;
typedef int (*PFN_snd_pcm_open)(snd_pcm_t**, const char*, int, int);
typedef int (*PFN_snd_pcm_set_params)(snd_pcm_t*, int, int, unsigned, unsigned, int, unsigned);
typedef long (*PFN_snd_pcm_writei)(snd_pcm_t*, const void*, unsigned long);
typedef int (*PFN_snd_pcm_recover)(snd_pcm_t*, int, int);
typedef int (*PFN_snd_pcm_close)(snd_pcm_t*);
static PFN_snd_pcm_open p_snd_pcm_open;
static PFN_snd_pcm_set_params p_snd_pcm_set_params;
static PFN_snd_pcm_writei p_snd_pcm_writei;
static PFN_snd_pcm_recover p_snd_pcm_recover;
static PFN_snd_pcm_close p_snd_pcm_close;
static void* g_libAsound;
static snd_pcm_t* g_pcm;
static pthread_t g_audioThread;
static volatile int g_audioRun;
static AudioCallback g_audioCb;

static void* audio_thread_fn(void*) {
    enum { FRAMES = 512 };
    static float fbuf[FRAMES * 2];
    static i16 sbuf[FRAMES * 2];
    while (g_audioRun) {
        g_audioCb(fbuf, FRAMES);
        for (int i = 0; i < FRAMES * 2; i++) {
            float s = clampf(fbuf[i], -1.0f, 1.0f);
            sbuf[i] = (i16)(s * 32767.0f);
        }
        long n = p_snd_pcm_writei(g_pcm, sbuf, FRAMES);
        if (n < 0) {
            if (p_snd_pcm_recover(g_pcm, (int)n, 1) < 0) plat_sleep_ms(20);
        }
    }
    return 0;
}

bool plat_audio_start(AudioCallback cb, int sampleRate) {
    g_libAsound = dlopen("libasound.so.2", RTLD_NOW);
    if (!g_libAsound) { log_msg("audio: libasound.so.2 not found, sound disabled"); return false; }
    p_snd_pcm_open = (PFN_snd_pcm_open)dlsym(g_libAsound, "snd_pcm_open");
    p_snd_pcm_set_params = (PFN_snd_pcm_set_params)dlsym(g_libAsound, "snd_pcm_set_params");
    p_snd_pcm_writei = (PFN_snd_pcm_writei)dlsym(g_libAsound, "snd_pcm_writei");
    p_snd_pcm_recover = (PFN_snd_pcm_recover)dlsym(g_libAsound, "snd_pcm_recover");
    p_snd_pcm_close = (PFN_snd_pcm_close)dlsym(g_libAsound, "snd_pcm_close");
    if (!p_snd_pcm_open || !p_snd_pcm_set_params || !p_snd_pcm_writei || !p_snd_pcm_recover || !p_snd_pcm_close) return false;
    if (p_snd_pcm_open(&g_pcm, "default", 0 /*PLAYBACK*/, 0) < 0) { log_msg("audio: cannot open ALSA device"); g_pcm = 0; return false; }
    if (p_snd_pcm_set_params(g_pcm, 2 /*S16_LE*/, 3 /*RW_INTERLEAVED*/, 2, (unsigned)sampleRate, 1, 60000) < 0) {
        log_msg("audio: snd_pcm_set_params failed");
        p_snd_pcm_close(g_pcm);
        g_pcm = 0;
        return false;
    }
    g_audioCb = cb;
    g_audioRun = 1;
    if (pthread_create(&g_audioThread, 0, audio_thread_fn, 0) != 0) { g_audioRun = 0; return false; }
    return true;
}

void plat_audio_stop() {
    if (g_audioRun) {
        g_audioRun = 0;
        pthread_join(g_audioThread, 0);
    }
    if (g_pcm) { p_snd_pcm_close(g_pcm); g_pcm = 0; }
}

void plat_shutdown() {
    plat_audio_stop();
    if (g_dpy) {
        apply_capture(false);
        pglXMakeCurrent(g_dpy, 0, 0);
        if (g_ctx) pglXDestroyContext(g_dpy, g_ctx);
        if (g_win) pXDestroyWindow(g_dpy, g_win);
        pXCloseDisplay(g_dpy);
        g_dpy = 0;
    }
}

// ---------------------------------------------------------------------
//  Threads, downloads (curl / wget) and self-update
// ---------------------------------------------------------------------
#include <sys/wait.h>
struct ThreadStart { ThreadFn fn; void* arg; };
static void* plat_thread_entry(void* p) {
    ThreadStart ts = *(ThreadStart*)p;
    free(p);
    ts.fn(ts.arg);
    return 0;
}
bool plat_thread(ThreadFn fn, void* arg) {
    ThreadStart* ts = (ThreadStart*)malloc(sizeof(ThreadStart));
    ts->fn = fn;
    ts->arg = arg;
    pthread_t t;
    if (pthread_create(&t, 0, plat_thread_entry, ts) != 0) { free(ts); return false; }
    pthread_detach(t);
    return true;
}

static int run_wait(const char* const* args, const char* path, volatile long long* bytesDone) {
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        int devnull = open("/dev/null", O_RDWR);
        if (devnull >= 0) { dup2(devnull, 1); dup2(devnull, 2); }
        execvp(args[0], (char* const*)args);
        _exit(127);
    }
    for (;;) {
        int st = 0;
        pid_t r = waitpid(pid, &st, WNOHANG);
        if (r == pid) return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
        if (r < 0) return -1;
        struct stat sb;
        if (bytesDone && stat(path, &sb) == 0) *bytesDone = (long long)sb.st_size;
        usleep(100000);
    }
}

bool plat_download(const char* url, const char* path, volatile long long* bytesDone) {
    unlink(path);
    const char* curl[] = {"curl", "-fsSL", "--retry", "2", "--max-time", "600", "-H", "Cache-Control: no-cache", "-o", path, url, 0};
    int r = run_wait(curl, path, bytesDone);
    if (r != 0) {
        const char* wget[] = {"wget", "-q", "--no-cache", "-T", "60", "-O", path, url, 0};
        r = run_wait(wget, path, bytesDone);
    }
    struct stat sb;
    if (r != 0 || stat(path, &sb) != 0 || sb.st_size <= 0) return false;
    if (bytesDone) *bytesDone = (long long)sb.st_size;
    return true;
}

static char g_exePath[1024];
bool plat_exe_path(char* out, int n) {
    // cached on first use: after the file is replaced /proc/self/exe reads "... (deleted)"
    if (!g_exePath[0]) {
        ssize_t r = readlink("/proc/self/exe", g_exePath, sizeof(g_exePath) - 1);
        if (r <= 0) return false;
        g_exePath[r] = 0;
        char* del = strstr(g_exePath, " (deleted)");
        if (del) *del = 0;
    }
    snprintf(out, n, "%s", g_exePath);
    return true;
}

void plat_delete_file(const char* path) { unlink(path); }

bool plat_install_update(const char* newFile) {
    char exe[1024], old[1100];
    if (!plat_exe_path(exe, sizeof(exe))) return false;
    snprintf(old, sizeof(old), "%s.old", exe);
    chmod(newFile, 0755);
    unlink(old);
    if (link(exe, old) != 0) { /* keeping a backup is optional */ }
    return rename(newFile, exe) == 0;   // atomic; the running process keeps the old inode
}

static char** g_argvKeep;
void plat_restart(int argc, char** argv) {
    (void)argc;
    char exe[1024];
    if (!plat_exe_path(exe, sizeof(exe))) return;
    plat_audio_stop();
    execv(exe, argv);
}

int game_main(int argc, char** argv);
int main(int argc, char** argv) {
    g_argvKeep = argv;
    char tmp[1024];
    plat_exe_path(tmp, sizeof(tmp));   // remember where we were started from
    return game_main(argc, argv);
}
