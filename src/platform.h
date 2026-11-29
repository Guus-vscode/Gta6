// =====================================================================
//  NEON PALMS - platform.h
//  Thin OS abstraction: window + OpenGL context, input, timing, audio.
//  Implementations: platform_win32.cpp, platform_linux.cpp
// =====================================================================
#pragma once
#include "base.h"

enum Key {
    KEY_NONE = 0,
    KEY_SPACE = 32,
    KEY_0 = '0', KEY_1, KEY_2, KEY_3, KEY_4, KEY_5, KEY_6, KEY_7, KEY_8, KEY_9,
    KEY_A = 'A', KEY_B, KEY_C, KEY_D, KEY_E, KEY_F, KEY_G, KEY_H, KEY_I, KEY_J, KEY_K, KEY_L, KEY_M,
    KEY_N, KEY_O, KEY_P, KEY_Q, KEY_R, KEY_S, KEY_T, KEY_U, KEY_V, KEY_W, KEY_X, KEY_Y, KEY_Z,
    KEY_ESCAPE = 128, KEY_ENTER, KEY_TAB, KEY_BACKSPACE,
    KEY_LSHIFT, KEY_RSHIFT, KEY_LCTRL, KEY_RCTRL, KEY_LALT, KEY_RALT,
    KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT,
    KEY_F1, KEY_F2, KEY_F3, KEY_F4, KEY_F5, KEY_F6, KEY_F7, KEY_F8, KEY_F9, KEY_F10, KEY_F11, KEY_F12,
    KEY_PAGEUP, KEY_PAGEDOWN, KEY_HOME, KEY_END, KEY_INSERT, KEY_DELETE,
    KEY_MINUS, KEY_EQUALS, KEY_COMMA, KEY_PERIOD, KEY_SLASH, KEY_GRAVE,
    KEY_KP_ADD, KEY_KP_SUB,
    KEY_COUNT = 256
};

enum PadButton {
    PAD_A, PAD_B, PAD_X, PAD_Y, PAD_LB, PAD_RB, PAD_BACK, PAD_START, PAD_LS, PAD_RS,
    PAD_UP, PAD_DOWN, PAD_LEFT, PAD_RIGHT, PAD_BUTTON_COUNT
};

struct Input {
    u8 down[KEY_COUNT];
    u8 pressed[KEY_COUNT];
    u8 released[KEY_COUNT];
    float mdx, mdy;    // relative mouse motion (pixels) this frame
    float wheel;       // wheel notches this frame
    int mx, my;        // cursor position in window pixels
    u8 mdown[3], mpressed[3], mreleased[3];
    // gamepad
    bool pad;
    float lx, ly, rx, ry;  // sticks, -1..1, y up positive
    float lt, rt;          // triggers 0..1
    u8 pdown[PAD_BUTTON_COUNT], ppressed[PAD_BUTTON_COUNT];
    // window
    bool focused;
    bool quit;
    int width, height;
};

extern Input g_in;

typedef void (*AudioCallback)(float* stereoOut, int frames);

bool plat_init(const char* title, int w, int h, bool fullscreen);
void plat_poll();                    // pump events, fill g_in
void plat_swap();
void plat_capture_mouse(bool on);    // hide + lock cursor, relative motion
bool plat_mouse_captured();
double plat_time();                  // seconds since start
void plat_sleep_ms(int ms);
void plat_set_vsync(bool on);
void plat_set_fullscreen(bool on);
bool plat_is_fullscreen();
void* plat_gl_proc(const char* name);
bool plat_audio_start(AudioCallback cb, int sampleRate);
void plat_audio_stop();
void plat_shutdown();
void plat_fatal(const char* msg);    // show message and exit
const char* plat_data_dir();         // writable dir for saves/logs (with trailing slash)
void plat_set_title(const char* title);

// background work + self-update support
typedef void (*ThreadFn)(void* arg);
bool plat_thread(ThreadFn fn, void* arg);
// blocking HTTPS download of url into path; bytesDone is updated while it runs
bool plat_download(const char* url, const char* path, volatile long long* bytesDone);
bool plat_exe_path(char* out, int n);
// replace the running executable with newFile (old copy kept as exe.old)
bool plat_install_update(const char* newFile);
// start the (new) executable again and quit this process
void plat_restart(int argc, char** argv);
void plat_delete_file(const char* path);

// helpers implemented once (common)
static inline void input_begin_frame(Input* in) {
    memset(in->pressed, 0, sizeof(in->pressed));
    memset(in->released, 0, sizeof(in->released));
    memset(in->mpressed, 0, sizeof(in->mpressed));
    memset(in->mreleased, 0, sizeof(in->mreleased));
    memset(in->ppressed, 0, sizeof(in->ppressed));
    in->mdx = in->mdy = 0;
    in->wheel = 0;
}
static inline void input_key_event(Input* in, int key, bool down) {
    if (key <= 0 || key >= KEY_COUNT) return;
    if (down) {
        if (!in->down[key]) in->pressed[key] = 1;
        in->down[key] = 1;
    } else {
        if (in->down[key]) in->released[key] = 1;
        in->down[key] = 0;
    }
}
static inline void input_mouse_event(Input* in, int button, bool down) {
    if (button < 0 || button > 2) return;
    if (down) {
        if (!in->mdown[button]) in->mpressed[button] = 1;
        in->mdown[button] = 1;
    } else {
        if (in->mdown[button]) in->mreleased[button] = 1;
        in->mdown[button] = 0;
    }
}
static inline void input_pad_button(Input* in, int b, bool down) {
    if (down && !in->pdown[b]) in->ppressed[b] = 1;
    in->pdown[b] = down ? 1 : 0;
}
static inline void input_clear_all(Input* in) {
    memset(in->down, 0, sizeof(in->down));
    memset(in->mdown, 0, sizeof(in->mdown));
}
