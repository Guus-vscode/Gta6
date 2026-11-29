// =====================================================================
//  NEON PALMS - platform_macos.cpp
//  macOS window, OpenGL 4.1 core context, keyboard/mouse and audio.
//  Written in plain C++: AppKit is driven through the Objective-C
//  runtime (objc_msgSend), and every framework is loaded with dlopen,
//  so the binary only links libSystem and can be cross compiled.
// =====================================================================
#include "platform.h"
#include <dlfcn.h>
#include <time.h>
#include <unistd.h>
#include <pthread.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <errno.h>

Input g_in;

// ---------------------------------------------------------------------
//  Objective-C runtime glue
// ---------------------------------------------------------------------
typedef void* id;
typedef void* SEL;
typedef void* Class;
typedef signed char BOOL_;
struct NSPointD { double x, y; };
struct NSSizeD { double w, h; };
struct NSRectD { double x, y, w, h; };

static id (*p_objc_getClass)(const char*);
static SEL (*p_sel_registerName)(const char*);
static void* p_objc_msgSend;
static void* p_objc_msgSend_stret;

static inline Class cls(const char* n) { return p_objc_getClass(n); }
static inline SEL sel(const char* n) { return p_sel_registerName(n); }

// typed message sends (exact prototypes matter on arm64)
static inline id msg(id o, const char* s) { return ((id(*)(id, SEL))p_objc_msgSend)(o, sel(s)); }
static inline id msg_id(id o, const char* s, id a) { return ((id(*)(id, SEL, id))p_objc_msgSend)(o, sel(s), a); }
static inline id msg_ptr(id o, const char* s, const void* a) { return ((id(*)(id, SEL, const void*))p_objc_msgSend)(o, sel(s), a); }
static inline void msg_v_bool(id o, const char* s, BOOL_ a) { ((void(*)(id, SEL, BOOL_))p_objc_msgSend)(o, sel(s), a); }
static inline void msg_v_long(id o, const char* s, long a) { ((void(*)(id, SEL, long))p_objc_msgSend)(o, sel(s), a); }
static inline BOOL_ msg_bool(id o, const char* s) { return ((BOOL_(*)(id, SEL))p_objc_msgSend)(o, sel(s)); }
static inline unsigned long msg_ulong(id o, const char* s) { return ((unsigned long(*)(id, SEL))p_objc_msgSend)(o, sel(s)); }
static inline unsigned short msg_ushort(id o, const char* s) { return ((unsigned short(*)(id, SEL))p_objc_msgSend)(o, sel(s)); }
static inline double msg_double(id o, const char* s) { return ((double(*)(id, SEL))p_objc_msgSend)(o, sel(s)); }
static inline NSPointD msg_point(id o, const char* s) { return ((NSPointD(*)(id, SEL))p_objc_msgSend)(o, sel(s)); }
static inline NSRectD msg_rect(id o, const char* s) {
#if defined(__x86_64__)
    NSRectD r;
    ((void(*)(NSRectD*, id, SEL))p_objc_msgSend_stret)(&r, o, sel(s));
    return r;
#else
    return ((NSRectD(*)(id, SEL))p_objc_msgSend)(o, sel(s));
#endif
}
static id nsstring(const char* utf8) {
    return ((id(*)(id, SEL, const char*))p_objc_msgSend)(cls("NSString"), sel("stringWithUTF8String:"), utf8);
}

// CoreGraphics (cursor capture)
static int (*p_CGAssociateMouseAndMouseCursorPosition)(int);
static int (*p_CGDisplayHideCursor)(unsigned);
static int (*p_CGDisplayShowCursor)(unsigned);
static unsigned (*p_CGMainDisplayID)(void);

static void* g_glLib;
static id g_app, g_window, g_view, g_glctx, g_pool, g_runLoopMode;
static bool g_fullscreen;
static bool g_mouseCaptured;
static double g_t0;
static float g_scale = 1.0f;

// ---------------------------------------------------------------------
//  Key mapping (macOS virtual key codes)
// ---------------------------------------------------------------------
static int map_mac_key(unsigned short kc) {
    static const unsigned char letters[] = {
        // 0x00 ...
        'A', 'S', 'D', 'F', 'H', 'G', 'Z', 'X', 'C', 'V', 0, 'B', 'Q', 'W', 'E', 'R', 'Y', 'T', '1', '2', '3', '4', '6', '5', 0, '9', '7', 0, '8', '0', 0, 'O', 'U', 0, 'I', 'P', 0, 'L', 'J', 0, 'K', 0, 0, 0, 0, 'N', 'M'};
    if (kc < sizeof(letters) && letters[kc]) return letters[kc];
    switch (kc) {
        case 0x18: return KEY_EQUALS;
        case 0x1B: return KEY_MINUS;
        case 0x24: return KEY_ENTER;
        case 0x4C: return KEY_ENTER;
        case 0x2B: return KEY_COMMA;
        case 0x2C: return KEY_SLASH;
        case 0x2F: return KEY_PERIOD;
        case 0x30: return KEY_TAB;
        case 0x31: return KEY_SPACE;
        case 0x32: return KEY_GRAVE;
        case 0x33: return KEY_BACKSPACE;
        case 0x35: return KEY_ESCAPE;
        case 0x38: return KEY_LSHIFT;
        case 0x3C: return KEY_RSHIFT;
        case 0x3B: return KEY_LCTRL;
        case 0x3E: return KEY_RCTRL;
        case 0x3A: return KEY_LALT;
        case 0x3D: return KEY_RALT;
        case 0x7A: return KEY_F1;
        case 0x78: return KEY_F2;
        case 0x63: return KEY_F3;
        case 0x76: return KEY_F4;
        case 0x60: return KEY_F5;
        case 0x61: return KEY_F6;
        case 0x62: return KEY_F7;
        case 0x64: return KEY_F8;
        case 0x65: return KEY_F9;
        case 0x6D: return KEY_F10;
        case 0x67: return KEY_F11;
        case 0x6F: return KEY_F12;
        case 0x73: return KEY_HOME;
        case 0x74: return KEY_PAGEUP;
        case 0x75: return KEY_DELETE;
        case 0x77: return KEY_END;
        case 0x79: return KEY_PAGEDOWN;
        case 0x7B: return KEY_LEFT;
        case 0x7C: return KEY_RIGHT;
        case 0x7D: return KEY_DOWN;
        case 0x7E: return KEY_UP;
        case 0x45: return KEY_KP_ADD;
        case 0x4E: return KEY_KP_SUB;
        default: return KEY_NONE;
    }
}

// ---------------------------------------------------------------------
//  Window + GL
// ---------------------------------------------------------------------
static void update_size() {
    if (!g_view) return;
    NSRectD b = msg_rect(g_view, "bounds");
    double sc = g_window ? msg_double(g_window, "backingScaleFactor") : 1.0;
    if (sc <= 0) sc = 1.0;
    g_scale = (float)sc;
    int w = (int)(b.w * sc + 0.5), h = (int)(b.h * sc + 0.5);
    if (w != g_in.width || h != g_in.height) {
        g_in.width = w > 0 ? w : 1;
        g_in.height = h > 0 ? h : 1;
        if (g_glctx) msg(g_glctx, "update");
    }
}

bool plat_init(const char* title, int w, int h, bool fullscreen) {
    void* objc = dlopen("/usr/lib/libobjc.A.dylib", RTLD_NOW);
    dlopen("/System/Library/Frameworks/Foundation.framework/Foundation", RTLD_NOW);
    void* appkit = dlopen("/System/Library/Frameworks/AppKit.framework/AppKit", RTLD_NOW);
    g_glLib = dlopen("/System/Library/Frameworks/OpenGL.framework/OpenGL", RTLD_NOW);
    void* cg = dlopen("/System/Library/Frameworks/CoreGraphics.framework/CoreGraphics", RTLD_NOW);
    if (!cg) cg = dlopen("/System/Library/Frameworks/ApplicationServices.framework/ApplicationServices", RTLD_NOW);
    if (!objc || !appkit || !g_glLib) { fprintf(stderr, "NEON PALMS: could not load macOS frameworks\n"); return false; }
    p_objc_getClass = (id(*)(const char*))dlsym(objc, "objc_getClass");
    p_sel_registerName = (SEL(*)(const char*))dlsym(objc, "sel_registerName");
    p_objc_msgSend = dlsym(objc, "objc_msgSend");
    p_objc_msgSend_stret = dlsym(objc, "objc_msgSend_stret");
    if (cg) {
        p_CGAssociateMouseAndMouseCursorPosition = (int(*)(int))dlsym(cg, "CGAssociateMouseAndMouseCursorPosition");
        p_CGDisplayHideCursor = (int(*)(unsigned))dlsym(cg, "CGDisplayHideCursor");
        p_CGDisplayShowCursor = (int(*)(unsigned))dlsym(cg, "CGDisplayShowCursor");
        p_CGMainDisplayID = (unsigned(*)(void))dlsym(cg, "CGMainDisplayID");
    }
    void* foundation = dlopen("/System/Library/Frameworks/Foundation.framework/Foundation", RTLD_NOW);
    id* modePtr = foundation ? (id*)dlsym(foundation, "NSDefaultRunLoopMode") : 0;
    g_runLoopMode = modePtr ? *modePtr : nsstring("kCFRunLoopDefaultMode");

    g_pool = msg(msg(cls("NSAutoreleasePool"), "alloc"), "init");
    g_app = msg(cls("NSApplication"), "sharedApplication");
    msg_v_long(g_app, "setActivationPolicy:", 0);   // regular app with a Dock icon

    // minimal menu bar so Cmd+Q works
    id menubar = msg(msg(cls("NSMenu"), "alloc"), "init");
    id appItem = msg(msg(cls("NSMenuItem"), "alloc"), "init");
    msg_id(menubar, "addItem:", appItem);
    msg_id(g_app, "setMainMenu:", menubar);
    id appMenu = msg(msg(cls("NSMenu"), "alloc"), "init");
    id quit = ((id(*)(id, SEL, id, SEL, id))p_objc_msgSend)(msg(cls("NSMenuItem"), "alloc"), sel("initWithTitle:action:keyEquivalent:"),
                                                          nsstring("Quit NEON PALMS"), sel("terminate:"), nsstring("q"));
    msg_id(appMenu, "addItem:", quit);
    msg_id(appItem, "setSubmenu:", appMenu);

    NSRectD rect = {0, 0, (double)w, (double)h};
    unsigned long style = 1 | 2 | 4 | 8;   // titled | closable | miniaturizable | resizable
    id win = msg(cls("NSWindow"), "alloc");
    g_window = ((id(*)(id, SEL, NSRectD, unsigned long, unsigned long, BOOL_))p_objc_msgSend)(win, sel("initWithContentRect:styleMask:backing:defer:"), rect, style, 2, 0);
    if (!g_window) return false;
    msg_id(g_window, "setTitle:", nsstring(title));
    msg_v_bool(g_window, "setReleasedWhenClosed:", 0);
    msg_v_bool(g_window, "setAcceptsMouseMovedEvents:", 1);
    msg(g_window, "center");
    g_view = msg(g_window, "contentView");
    msg_v_bool(g_view, "setWantsBestResolutionOpenGLSurface:", 1);

    unsigned int attrs[] = {
        99, 0x4100,   // NSOpenGLPFAOpenGLProfile, NSOpenGLProfileVersion4_1Core
        8, 24,        // color size
        11, 8,        // alpha size
        12, 24,       // depth size
        13, 8,        // stencil size
        5,            // double buffer
        73,           // accelerated
        0};
    id pf = msg_ptr(msg(cls("NSOpenGLPixelFormat"), "alloc"), "initWithAttributes:", attrs);
    if (!pf) {
        attrs[1] = 0x3200;   // fall back to the 3.2 core profile request
        pf = msg_ptr(msg(cls("NSOpenGLPixelFormat"), "alloc"), "initWithAttributes:", attrs);
    }
    if (!pf) { fprintf(stderr, "NEON PALMS: no OpenGL pixel format\n"); return false; }
    g_glctx = ((id(*)(id, SEL, id, id))p_objc_msgSend)(msg(cls("NSOpenGLContext"), "alloc"), sel("initWithFormat:shareContext:"), pf, (id)0);
    if (!g_glctx) return false;
    msg_id(g_glctx, "setView:", g_view);
    msg(g_glctx, "makeCurrentContext");

    msg_id(g_window, "makeKeyAndOrderFront:", (id)0);
    msg_v_bool(g_app, "activateIgnoringOtherApps:", 1);
    msg(g_app, "finishLaunching");

    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    g_t0 = ts.tv_sec + ts.tv_nsec * 1e-9;
    g_in.focused = true;
    update_size();
    if (fullscreen) plat_set_fullscreen(true);
    return true;
}

void plat_set_title(const char* title) { if (g_window) msg_id(g_window, "setTitle:", nsstring(title)); }

static void set_mods(unsigned long flags) {
    input_key_event(&g_in, KEY_LSHIFT, (flags & (1ul << 17)) != 0);
    input_key_event(&g_in, KEY_LCTRL, (flags & (1ul << 18)) != 0);
    input_key_event(&g_in, KEY_LALT, (flags & (1ul << 19)) != 0);
}

void plat_poll() {
    input_begin_frame(&g_in);
    id pool = msg(msg(cls("NSAutoreleasePool"), "alloc"), "init");
    id distantPast = msg(cls("NSDate"), "distantPast");
    for (;;) {
        id ev = ((id(*)(id, SEL, unsigned long long, id, id, BOOL_))p_objc_msgSend)(g_app, sel("nextEventMatchingMask:untilDate:inMode:dequeue:"),
                                                                                   ~0ull, distantPast, g_runLoopMode, 1);
        if (!ev) break;
        unsigned long type = msg_ulong(ev, "type");
        bool forward = true;
        switch (type) {
            case 10: case 11: {   // key down / up
                unsigned long flags = msg_ulong(ev, "modifierFlags");
                bool cmd = (flags & (1ul << 20)) != 0;
                unsigned short kc = msg_ushort(ev, "keyCode");
                if (cmd) {
                    // Cmd+Q is handled here (so the game can save) instead of by the menu
                    if (kc == 0x0C) { if (type == 10) g_in.quit = true; forward = false; }
                    if (kc == 0x03) { if (type == 10) plat_set_fullscreen(!g_fullscreen); forward = false; }   // Cmd+F
                    break;
                }
                forward = false;   // swallow game keys (no system beep)
                int k = map_mac_key(kc);
                if (k) input_key_event(&g_in, k, type == 10);
            } break;
            case 12:   // modifier flags changed
                set_mods(msg_ulong(ev, "modifierFlags"));
                break;
            case 1: input_mouse_event(&g_in, 0, true); break;
            case 2: input_mouse_event(&g_in, 0, false); break;
            case 3: input_mouse_event(&g_in, 1, true); break;
            case 4: input_mouse_event(&g_in, 1, false); break;
            case 25: input_mouse_event(&g_in, 2, true); break;
            case 26: input_mouse_event(&g_in, 2, false); break;
            case 22: {   // scroll wheel
                double dy = msg_double(ev, "scrollingDeltaY");
                if (msg_bool(ev, "hasPreciseScrollingDeltas")) dy *= 0.1;
                g_in.wheel += (float)dy;
            } break;
            default: break;
        }
        if (type == 5 || type == 6 || type == 7 || type == 27 || type == 1 || type == 3) {
            g_in.mdx += (float)msg_double(ev, "deltaX") * g_scale;
            g_in.mdy += (float)msg_double(ev, "deltaY") * g_scale;
            NSPointD p = msg_point(ev, "locationInWindow");
            NSRectD b = msg_rect(g_view, "bounds");
            g_in.mx = (int)(p.x * g_scale);
            g_in.my = (int)((b.h - p.y) * g_scale);
        }
        if (forward) msg_id(g_app, "sendEvent:", ev);
    }
    msg(g_app, "updateWindows");
    msg(pool, "drain");
    // window closed?
    if (!msg_bool(g_window, "isVisible") && !msg_bool(g_window, "isMiniaturized")) g_in.quit = true;
    bool focused = msg_bool(g_window, "isKeyWindow") != 0;
    if (!focused && g_in.focused) input_clear_all(&g_in);
    g_in.focused = focused;
    g_fullscreen = (msg_ulong(g_window, "styleMask") & (1ul << 14)) != 0;
    update_size();
    g_in.pad = false;
}

void plat_swap() { msg(g_glctx, "flushBuffer"); }

void plat_capture_mouse(bool on) {
    if (on == g_mouseCaptured) return;
    g_mouseCaptured = on;
    if (p_CGAssociateMouseAndMouseCursorPosition) p_CGAssociateMouseAndMouseCursorPosition(on ? 0 : 1);
    if (on) msg(cls("NSCursor"), "hide");
    else msg(cls("NSCursor"), "unhide");
}
bool plat_mouse_captured() { return g_mouseCaptured; }

double plat_time() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9 - g_t0;
}
void plat_sleep_ms(int ms) { if (ms > 0) usleep(ms * 1000); }

void plat_set_vsync(bool on) {
    int v = on ? 1 : 0;
    if (g_glctx) ((void(*)(id, SEL, const int*, long))p_objc_msgSend)(g_glctx, sel("setValues:forParameter:"), &v, 222);
}

void plat_set_fullscreen(bool on) {
    bool cur = (msg_ulong(g_window, "styleMask") & (1ul << 14)) != 0;
    if (cur != on) msg_id(g_window, "toggleFullScreen:", (id)0);
    g_fullscreen = on;
}
bool plat_is_fullscreen() { return g_fullscreen; }

void* plat_gl_proc(const char* name) { return g_glLib ? dlsym(g_glLib, name) : 0; }

// ---------------------------------------------------------------------
//  Audio: AudioQueue with float stereo buffers
// ---------------------------------------------------------------------
struct AudioStreamBasicDescription_ {
    double mSampleRate;
    unsigned mFormatID, mFormatFlags, mBytesPerPacket, mFramesPerPacket, mBytesPerFrame, mChannelsPerFrame, mBitsPerChannel, mReserved;
};
struct AudioQueueBuffer_ {
    const unsigned mAudioDataBytesCapacity;
    void* const mAudioData;
    unsigned mAudioDataByteSize;
    void* mUserData;
    const unsigned mPacketDescriptionCapacity;
    void* const mPacketDescriptions;
    unsigned mPacketDescriptionCount;
};
typedef void* AudioQueueRef;
typedef AudioQueueBuffer_* AudioQueueBufferRef;
typedef void (*AQCallback)(void*, AudioQueueRef, AudioQueueBufferRef);
static int (*p_AudioQueueNewOutput)(const AudioStreamBasicDescription_*, AQCallback, void*, void*, void*, unsigned, AudioQueueRef*);
static int (*p_AudioQueueAllocateBuffer)(AudioQueueRef, unsigned, AudioQueueBufferRef*);
static int (*p_AudioQueueEnqueueBuffer)(AudioQueueRef, AudioQueueBufferRef, unsigned, const void*);
static int (*p_AudioQueueStart)(AudioQueueRef, const void*);
static int (*p_AudioQueueStop)(AudioQueueRef, unsigned char);
static int (*p_AudioQueueDispose)(AudioQueueRef, unsigned char);
static AudioQueueRef g_aq;
static AudioCallback g_audioCb;
static volatile int g_audioRun;

static void aq_callback(void*, AudioQueueRef q, AudioQueueBufferRef buf) {
    int frames = (int)(buf->mAudioDataBytesCapacity / 8);
    if (g_audioRun && g_audioCb) g_audioCb((float*)buf->mAudioData, frames);
    else memset(buf->mAudioData, 0, frames * 8);
    buf->mAudioDataByteSize = frames * 8;
    p_AudioQueueEnqueueBuffer(q, buf, 0, 0);
}

bool plat_audio_start(AudioCallback cb, int sampleRate) {
    void* at = dlopen("/System/Library/Frameworks/AudioToolbox.framework/AudioToolbox", RTLD_NOW);
    if (!at) return false;
    p_AudioQueueNewOutput = (int(*)(const AudioStreamBasicDescription_*, AQCallback, void*, void*, void*, unsigned, AudioQueueRef*))dlsym(at, "AudioQueueNewOutput");
    p_AudioQueueAllocateBuffer = (int(*)(AudioQueueRef, unsigned, AudioQueueBufferRef*))dlsym(at, "AudioQueueAllocateBuffer");
    p_AudioQueueEnqueueBuffer = (int(*)(AudioQueueRef, AudioQueueBufferRef, unsigned, const void*))dlsym(at, "AudioQueueEnqueueBuffer");
    p_AudioQueueStart = (int(*)(AudioQueueRef, const void*))dlsym(at, "AudioQueueStart");
    p_AudioQueueStop = (int(*)(AudioQueueRef, unsigned char))dlsym(at, "AudioQueueStop");
    p_AudioQueueDispose = (int(*)(AudioQueueRef, unsigned char))dlsym(at, "AudioQueueDispose");
    if (!p_AudioQueueNewOutput || !p_AudioQueueAllocateBuffer || !p_AudioQueueEnqueueBuffer || !p_AudioQueueStart) return false;
    AudioStreamBasicDescription_ f;
    memset(&f, 0, sizeof(f));
    f.mSampleRate = sampleRate;
    f.mFormatID = 0x6C70636D;   // 'lpcm'
    f.mFormatFlags = 1 | 8;     // float | packed
    f.mBytesPerPacket = 8;
    f.mFramesPerPacket = 1;
    f.mBytesPerFrame = 8;
    f.mChannelsPerFrame = 2;
    f.mBitsPerChannel = 32;
    g_audioCb = cb;
    g_audioRun = 1;
    if (p_AudioQueueNewOutput(&f, aq_callback, 0, 0, 0, 0, &g_aq) != 0) return false;
    for (int i = 0; i < 3; i++) {
        AudioQueueBufferRef b = 0;
        if (p_AudioQueueAllocateBuffer(g_aq, 1024 * 8, &b) != 0) return false;
        aq_callback(0, g_aq, b);
    }
    return p_AudioQueueStart(g_aq, 0) == 0;
}

void plat_audio_stop() {
    g_audioRun = 0;
    if (g_aq && p_AudioQueueStop) { p_AudioQueueStop(g_aq, 1); if (p_AudioQueueDispose) p_AudioQueueDispose(g_aq, 1); g_aq = 0; }
}

void plat_shutdown() {
    plat_audio_stop();
    plat_capture_mouse(false);
}

void plat_fatal(const char* msgText) {
    log_msg("FATAL: %s", msgText);
    fprintf(stderr, "\n*** NEON PALMS fatal error ***\n%s\n", msgText);
    exit(1);
}

static char g_dataDir[1024];
const char* plat_data_dir() {
    if (g_dataDir[0]) return g_dataDir;
    const char* home = getenv("HOME");
    if (home && home[0]) {
        char tmp[1024];
        snprintf(tmp, sizeof(tmp), "%s/Library/Application Support", home); mkdir(tmp, 0755);
        snprintf(g_dataDir, sizeof(g_dataDir), "%s/Library/Application Support/NeonPalms/", home);
    } else snprintf(g_dataDir, sizeof(g_dataDir), "./");
    mkdir(g_dataDir, 0755);
    return g_dataDir;
}

// ---------------------------------------------------------------------
//  Threads, downloads (curl ships with macOS) and self-update
// ---------------------------------------------------------------------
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

bool plat_download(const char* url, const char* path, volatile long long* bytesDone) {
    unlink(path);
    pid_t pid = fork();
    if (pid < 0) return false;
    if (pid == 0) {
        int devnull = open("/dev/null", O_RDWR);
        if (devnull >= 0) { dup2(devnull, 1); dup2(devnull, 2); }
        const char* args[] = {"/usr/bin/curl", "-fsSL", "--retry", "2", "--max-time", "600", "-H", "Cache-Control: no-cache", "-o", path, url, 0};
        execv(args[0], (char* const*)args);
        _exit(127);
    }
    for (;;) {
        int st = 0;
        pid_t r = waitpid(pid, &st, WNOHANG);
        if (r == pid) {
            struct stat sb;
            bool ok = WIFEXITED(st) && WEXITSTATUS(st) == 0 && stat(path, &sb) == 0 && sb.st_size > 0;
            if (ok && bytesDone) *bytesDone = (long long)sb.st_size;
            return ok;
        }
        if (r < 0) return false;
        struct stat sb;
        if (bytesDone && stat(path, &sb) == 0) *bytesDone = (long long)sb.st_size;
        usleep(100000);
    }
}

static char g_exePath[1024];
bool plat_exe_path(char* out, int n) {
    if (!g_exePath[0]) {
        int (*getPath)(char*, unsigned*) = (int(*)(char*, unsigned*))dlsym(RTLD_DEFAULT, "_NSGetExecutablePath");
        unsigned size = sizeof(g_exePath);
        if (!getPath || getPath(g_exePath, &size) != 0) return false;
        char real[1024];
        if (realpath(g_exePath, real)) snprintf(g_exePath, sizeof(g_exePath), "%s", real);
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
    if (link(exe, old) != 0) { /* backup is optional */ }
    return rename(newFile, exe) == 0;
}

void plat_restart(int argc, char** argv) {
    (void)argc;
    char exe[1024];
    if (!plat_exe_path(exe, sizeof(exe))) return;
    plat_audio_stop();
    execv(exe, argv);
}

int game_main(int argc, char** argv);
int main(int argc, char** argv) {
    char tmp[1024];
    plat_exe_path(tmp, sizeof(tmp));
    return game_main(argc, argv);
}
