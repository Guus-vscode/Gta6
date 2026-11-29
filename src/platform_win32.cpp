// =====================================================================
//  NEON PALMS - platform_win32.cpp
//  Win32 window + WGL OpenGL 3.3 core context, raw mouse input,
//  keyboard, XInput gamepad (loaded at runtime) and waveOut audio.
//  Only links against system DLLs that ship with every Windows.
// =====================================================================
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#include "platform.h"

Input g_in;

typedef HGLRC(WINAPI* PFN_wglCreateContext)(HDC);
typedef BOOL(WINAPI* PFN_wglMakeCurrent)(HDC, HGLRC);
typedef BOOL(WINAPI* PFN_wglDeleteContext)(HGLRC);
typedef PROC(WINAPI* PFN_wglGetProcAddress)(LPCSTR);
typedef HGLRC(WINAPI* PFN_wglCreateContextAttribsARB)(HDC, HGLRC, const int*);
typedef BOOL(WINAPI* PFN_wglSwapIntervalEXT)(int);

static HMODULE g_gl32;
static PFN_wglCreateContext p_wglCreateContext;
static PFN_wglMakeCurrent p_wglMakeCurrent;
static PFN_wglDeleteContext p_wglDeleteContext;
static PFN_wglGetProcAddress p_wglGetProcAddress;
static PFN_wglSwapIntervalEXT p_wglSwapIntervalEXT;

static HINSTANCE g_hinst;
static HWND g_hwnd;
static HDC g_hdc;
static HGLRC g_hglrc;
static bool g_captured, g_wantCapture, g_fullscreen, g_cursorHidden;
static WINDOWPLACEMENT g_prevPlacement = {sizeof(WINDOWPLACEMENT)};
static LARGE_INTEGER g_qpcFreq, g_qpcStart;

// --- XInput (declared locally to avoid header/lib dependencies) ---
struct XPadState { WORD wButtons; BYTE bLeftTrigger, bRightTrigger; SHORT sThumbLX, sThumbLY, sThumbRX, sThumbRY; };
struct XState { DWORD dwPacketNumber; XPadState Gamepad; };
typedef DWORD(WINAPI* PFN_XInputGetState)(DWORD, XState*);
static PFN_XInputGetState p_XInputGetState;
static double g_padRetry;

static int map_vk(WPARAM vk, LPARAM lp) {
    if (vk >= 'A' && vk <= 'Z') return (int)vk;
    if (vk >= '0' && vk <= '9') return (int)vk;
    if (vk >= VK_F1 && vk <= VK_F12) return KEY_F1 + (int)(vk - VK_F1);
    bool ext = (lp & (1 << 24)) != 0;
    switch (vk) {
        case VK_SPACE: return KEY_SPACE;
        case VK_ESCAPE: return KEY_ESCAPE;
        case VK_RETURN: return KEY_ENTER;
        case VK_TAB: return KEY_TAB;
        case VK_BACK: return KEY_BACKSPACE;
        case VK_SHIFT: {
            UINT sc = (UINT)((lp >> 16) & 0xFF);
            return MapVirtualKeyW(sc, MAPVK_VSC_TO_VK_EX) == VK_RSHIFT ? KEY_RSHIFT : KEY_LSHIFT;
        }
        case VK_LSHIFT: return KEY_LSHIFT;
        case VK_RSHIFT: return KEY_RSHIFT;
        case VK_CONTROL: return ext ? KEY_RCTRL : KEY_LCTRL;
        case VK_MENU: return ext ? KEY_RALT : KEY_LALT;
        case VK_LEFT: return KEY_LEFT;
        case VK_RIGHT: return KEY_RIGHT;
        case VK_UP: return KEY_UP;
        case VK_DOWN: return KEY_DOWN;
        case VK_PRIOR: return KEY_PAGEUP;
        case VK_NEXT: return KEY_PAGEDOWN;
        case VK_HOME: return KEY_HOME;
        case VK_END: return KEY_END;
        case VK_INSERT: return KEY_INSERT;
        case VK_DELETE: return KEY_DELETE;
        case VK_OEM_MINUS: return KEY_MINUS;
        case VK_OEM_PLUS: return KEY_EQUALS;
        case VK_OEM_COMMA: return KEY_COMMA;
        case VK_OEM_PERIOD: return KEY_PERIOD;
        case VK_OEM_2: return KEY_SLASH;
        case VK_OEM_3: return KEY_GRAVE;
        case VK_ADD: return KEY_KP_ADD;
        case VK_SUBTRACT: return KEY_KP_SUB;
        default: return KEY_NONE;
    }
}

static void set_cursor_hidden(bool hide) {
    if (hide == g_cursorHidden) return;
    ShowCursor(hide ? FALSE : TRUE);
    g_cursorHidden = hide;
}

static void clip_to_window() {
    RECT r;
    GetClientRect(g_hwnd, &r);
    POINT a = {r.left, r.top}, b = {r.right, r.bottom};
    ClientToScreen(g_hwnd, &a);
    ClientToScreen(g_hwnd, &b);
    RECT s = {a.x, a.y, b.x, b.y};
    ClipCursor(&s);
}

static void apply_capture(bool on) {
    if (on) {
        clip_to_window();
        set_cursor_hidden(true);
        g_captured = true;
    } else {
        ClipCursor(0);
        set_cursor_hidden(false);
        g_captured = false;
    }
}

void plat_capture_mouse(bool on) {
    g_wantCapture = on;
    if (g_hwnd) apply_capture(on && g_in.focused);
}
bool plat_mouse_captured() { return g_wantCapture; }

void plat_set_fullscreen(bool on) {
    DWORD style = (DWORD)GetWindowLongW(g_hwnd, GWL_STYLE);
    if (on && !g_fullscreen) {
        MONITORINFO mi = {sizeof(mi)};
        if (GetWindowPlacement(g_hwnd, &g_prevPlacement) &&
            GetMonitorInfoW(MonitorFromWindow(g_hwnd, MONITOR_DEFAULTTOPRIMARY), &mi)) {
            SetWindowLongW(g_hwnd, GWL_STYLE, (LONG)(style & ~WS_OVERLAPPEDWINDOW));
            SetWindowPos(g_hwnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top,
                         mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top,
                         SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        }
        g_fullscreen = true;
    } else if (!on && g_fullscreen) {
        SetWindowLongW(g_hwnd, GWL_STYLE, (LONG)(style | WS_OVERLAPPEDWINDOW));
        SetWindowPlacement(g_hwnd, &g_prevPlacement);
        SetWindowPos(g_hwnd, 0, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        g_fullscreen = false;
    }
    if (g_captured) clip_to_window();
}
bool plat_is_fullscreen() { return g_fullscreen; }

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CLOSE:
            g_in.quit = true;
            return 0;
        case WM_SIZE:
            g_in.width = LOWORD(lp);
            g_in.height = HIWORD(lp);
            if (g_captured) clip_to_window();
            return 0;
        case WM_MOVE:
            if (g_captured) clip_to_window();
            return 0;
        case WM_SETFOCUS:
            g_in.focused = true;
            if (g_wantCapture) apply_capture(true);
            return 0;
        case WM_KILLFOCUS:
            g_in.focused = false;
            input_clear_all(&g_in);
            apply_capture(false);
            return 0;
        case WM_ACTIVATEAPP:
            if (!wp) { g_in.focused = false; input_clear_all(&g_in); apply_capture(false); }
            return 0;
        case WM_INPUT: {
            UINT size = 0;
            GetRawInputData((HRAWINPUT)lp, RID_INPUT, 0, &size, sizeof(RAWINPUTHEADER));
            if (size > 0 && size <= 256) {
                BYTE buf[256];
                if (GetRawInputData((HRAWINPUT)lp, RID_INPUT, buf, &size, sizeof(RAWINPUTHEADER)) == size) {
                    RAWINPUT* ri = (RAWINPUT*)buf;
                    if (ri->header.dwType == RIM_TYPEMOUSE) {
                        if (!(ri->data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE)) {
                            g_in.mdx += (float)ri->data.mouse.lLastX;
                            g_in.mdy += (float)ri->data.mouse.lLastY;
                        } else {
                            static LONG lastX = 0, lastY = 0; static bool have = false;
                            if (have) {
                                // absolute devices (remote desktop / tablets): scale 0..65535
                                g_in.mdx += (float)(ri->data.mouse.lLastX - lastX) * (float)GetSystemMetrics(SM_CXSCREEN) / 65535.0f;
                                g_in.mdy += (float)(ri->data.mouse.lLastY - lastY) * (float)GetSystemMetrics(SM_CYSCREEN) / 65535.0f;
                            }
                            lastX = ri->data.mouse.lLastX; lastY = ri->data.mouse.lLastY; have = true;
                        }
                    }
                }
            }
        } break;
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN: {
            int k = map_vk(wp, lp);
            input_key_event(&g_in, k, true);
            if (k == KEY_ENTER && (lp & (1 << 29))) { plat_set_fullscreen(!g_fullscreen); return 0; }
            if (msg == WM_SYSKEYDOWN && wp == VK_F4) break;  // allow Alt+F4
            if (msg == WM_SYSKEYDOWN) return 0;
            return 0;
        }
        case WM_KEYUP:
        case WM_SYSKEYUP:
            input_key_event(&g_in, map_vk(wp, lp), false);
            return 0;
        case WM_SYSCOMMAND:
            if ((wp & 0xFFF0) == SC_KEYMENU) return 0;  // no menu beep on Alt / F10
            break;
        case WM_LBUTTONDOWN: input_mouse_event(&g_in, 0, true); SetCapture(hwnd); return 0;
        case WM_LBUTTONUP: input_mouse_event(&g_in, 0, false); ReleaseCapture(); return 0;
        case WM_RBUTTONDOWN: input_mouse_event(&g_in, 1, true); return 0;
        case WM_RBUTTONUP: input_mouse_event(&g_in, 1, false); return 0;
        case WM_MBUTTONDOWN: input_mouse_event(&g_in, 2, true); return 0;
        case WM_MBUTTONUP: input_mouse_event(&g_in, 2, false); return 0;
        case WM_MOUSEMOVE:
            g_in.mx = (short)LOWORD(lp);
            g_in.my = (short)HIWORD(lp);
            return 0;
        case WM_MOUSEWHEEL:
            g_in.wheel += (float)GET_WHEEL_DELTA_WPARAM(wp) / (float)WHEEL_DELTA;
            return 0;
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT && g_captured) { SetCursor(0); return TRUE; }
            if (LOWORD(lp) == HTCLIENT) { SetCursor(LoadCursorW(0, (LPCWSTR)IDC_ARROW)); return TRUE; }
            break;
        case WM_ERASEBKGND:
            return 1;
        default: break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

double plat_time() {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return (double)(t.QuadPart - g_qpcStart.QuadPart) / (double)g_qpcFreq.QuadPart;
}

void plat_sleep_ms(int ms) {
    if (ms > 0) Sleep((DWORD)ms);
}

void plat_fatal(const char* msg) {
    log_msg("FATAL: %s", msg);
    MessageBoxA(g_hwnd, msg, "NEON PALMS - error", MB_OK | MB_ICONERROR);
    ExitProcess(1);
}

static char g_dataDir[MAX_PATH * 2];
const char* plat_data_dir() {
    if (g_dataDir[0]) return g_dataDir;
    const char* appdata = getenv("APPDATA");
    if (appdata && appdata[0]) {
        snprintf(g_dataDir, sizeof(g_dataDir), "%s\\NeonPalms\\", appdata);
        CreateDirectoryA(g_dataDir, 0);
        DWORD attr = GetFileAttributesA(g_dataDir);
        if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) return g_dataDir;
    }
    snprintf(g_dataDir, sizeof(g_dataDir), ".\\");
    return g_dataDir;
}

void* plat_gl_proc(const char* name) {
    void* p = (void*)p_wglGetProcAddress(name);
    if (p == 0 || p == (void*)1 || p == (void*)2 || p == (void*)3 || p == (void*)-1)
        p = (void*)GetProcAddress(g_gl32, name);
    return p;
}

void plat_set_title(const char* title) {
    if (g_hwnd) SetWindowTextA(g_hwnd, title);
}

static void enable_dpi_awareness() {
    HMODULE user32 = GetModuleHandleA("user32.dll");
    typedef BOOL(WINAPI * PFN_SetCtx)(HANDLE);
    typedef BOOL(WINAPI * PFN_SetAware)(void);
    PFN_SetCtx setCtx = (PFN_SetCtx)GetProcAddress(user32, "SetProcessDpiAwarenessContext");
    if (setCtx && setCtx((HANDLE)-4 /*PER_MONITOR_AWARE_V2*/)) return;
    PFN_SetAware setAware = (PFN_SetAware)GetProcAddress(user32, "SetProcessDPIAware");
    if (setAware) setAware();
}

bool plat_init(const char* title, int w, int h, bool fullscreen) {
    QueryPerformanceFrequency(&g_qpcFreq);
    QueryPerformanceCounter(&g_qpcStart);
    timeBeginPeriod(1);
    enable_dpi_awareness();
    g_hinst = GetModuleHandleW(0);

    g_gl32 = LoadLibraryA("opengl32.dll");
    if (!g_gl32) plat_fatal("Could not load opengl32.dll");
    p_wglCreateContext = (PFN_wglCreateContext)GetProcAddress(g_gl32, "wglCreateContext");
    p_wglMakeCurrent = (PFN_wglMakeCurrent)GetProcAddress(g_gl32, "wglMakeCurrent");
    p_wglDeleteContext = (PFN_wglDeleteContext)GetProcAddress(g_gl32, "wglDeleteContext");
    p_wglGetProcAddress = (PFN_wglGetProcAddress)GetProcAddress(g_gl32, "wglGetProcAddress");
    if (!p_wglCreateContext || !p_wglMakeCurrent || !p_wglGetProcAddress) plat_fatal("opengl32.dll is missing WGL functions");

    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.style = CS_OWNDC | CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = g_hinst;
    wc.hCursor = LoadCursorW(0, (LPCWSTR)IDC_ARROW);
    wc.hIcon = LoadIconW(g_hinst, MAKEINTRESOURCEW(1));
    if (!wc.hIcon) wc.hIcon = LoadIconW(0, (LPCWSTR)IDI_APPLICATION);
    wc.lpszClassName = L"NeonPalmsWindow";
    if (!RegisterClassExW(&wc)) plat_fatal("RegisterClassEx failed");

    // size the window so the client area is w x h, clamped to the work area
    RECT work;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int maxW = work.right - work.left, maxH = work.bottom - work.top;
    RECT r = {0, 0, w, h};
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    int ww = r.right - r.left, wh = r.bottom - r.top;
    if (ww > maxW || wh > maxH) {
        float s = minf((float)maxW / ww, (float)maxH / wh) * 0.95f;
        ww = (int)(ww * s);
        wh = (int)(wh * s);
    }
    int x = work.left + (maxW - ww) / 2, y = work.top + (maxH - wh) / 2;

    wchar_t wtitle[256];
    MultiByteToWideChar(CP_UTF8, 0, title, -1, wtitle, 256);
    g_hwnd = CreateWindowExW(0, wc.lpszClassName, wtitle, WS_OVERLAPPEDWINDOW, x, y, ww, wh, 0, 0, g_hinst, 0);
    if (!g_hwnd) plat_fatal("CreateWindowEx failed");
    g_hdc = GetDC(g_hwnd);

    PIXELFORMATDESCRIPTOR pfd;
    memset(&pfd, 0, sizeof(pfd));
    pfd.nSize = sizeof(pfd);
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32;
    pfd.cAlphaBits = 8;
    pfd.cDepthBits = 24;
    pfd.cStencilBits = 8;
    pfd.iLayerType = PFD_MAIN_PLANE;
    int pf = ChoosePixelFormat(g_hdc, &pfd);
    if (!pf || !SetPixelFormat(g_hdc, pf, &pfd)) plat_fatal("Could not set an OpenGL pixel format");

    HGLRC dummy = p_wglCreateContext(g_hdc);
    if (!dummy || !p_wglMakeCurrent(g_hdc, dummy)) plat_fatal("Could not create an OpenGL context. Please install graphics drivers.");
    PFN_wglCreateContextAttribsARB createAttribs = (PFN_wglCreateContextAttribsARB)p_wglGetProcAddress("wglCreateContextAttribsARB");
    if (createAttribs) {
        const int attribs[] = {
            0x2091 /*MAJOR*/, 3, 0x2092 /*MINOR*/, 3,
            0x9126 /*PROFILE_MASK*/, 0x1 /*CORE*/,
            0
        };
        g_hglrc = createAttribs(g_hdc, 0, attribs);
        if (!g_hglrc) {
            const int attribs2[] = { 0x2091, 3, 0x2092, 3, 0x9126, 0x2 /*COMPAT*/, 0 };
            g_hglrc = createAttribs(g_hdc, 0, attribs2);
        }
    }
    if (g_hglrc) {
        p_wglMakeCurrent(g_hdc, g_hglrc);
        p_wglDeleteContext(dummy);
    } else {
        log_msg("wglCreateContextAttribsARB unavailable, using legacy context");
        g_hglrc = dummy;
    }
    p_wglSwapIntervalEXT = (PFN_wglSwapIntervalEXT)p_wglGetProcAddress("wglSwapIntervalEXT");

    RAWINPUTDEVICE rid;
    rid.usUsagePage = 0x01;
    rid.usUsage = 0x02;
    rid.dwFlags = 0;
    rid.hwndTarget = g_hwnd;
    RegisterRawInputDevices(&rid, 1, sizeof(rid));

    const char* xinputDlls[] = {"xinput1_4.dll", "xinput1_3.dll", "xinput9_1_0.dll"};
    for (int i = 0; i < 3 && !p_XInputGetState; i++) {
        HMODULE m = LoadLibraryA(xinputDlls[i]);
        if (m) p_XInputGetState = (PFN_XInputGetState)GetProcAddress(m, "XInputGetState");
    }

    memset(&g_in, 0, sizeof(g_in));
    RECT cr;
    GetClientRect(g_hwnd, &cr);
    g_in.width = cr.right - cr.left;
    g_in.height = cr.bottom - cr.top;
    g_in.focused = true;
    ShowWindow(g_hwnd, SW_SHOW);
    SetForegroundWindow(g_hwnd);
    SetFocus(g_hwnd);
    if (fullscreen) plat_set_fullscreen(true);
    return true;
}

void plat_set_vsync(bool on) {
    if (p_wglSwapIntervalEXT) p_wglSwapIntervalEXT(on ? 1 : 0);
}

static void poll_gamepad() {
    if (!p_XInputGetState) return;
    double t = plat_time();
    if (!g_in.pad && t < g_padRetry) return;
    XState st;
    memset(&st, 0, sizeof(st));
    if (p_XInputGetState(0, &st) != 0) {
        g_in.pad = false;
        g_padRetry = t + 2.0;
        return;
    }
    g_in.pad = true;
    XPadState& p = st.Gamepad;
    g_in.lx = p.sThumbLX / 32767.0f;
    g_in.ly = p.sThumbLY / 32767.0f;
    g_in.rx = p.sThumbRX / 32767.0f;
    g_in.ry = p.sThumbRY / 32767.0f;
    g_in.lt = p.bLeftTrigger / 255.0f;
    g_in.rt = p.bRightTrigger / 255.0f;
    WORD b = p.wButtons;
    input_pad_button(&g_in, PAD_UP, (b & 0x0001) != 0);
    input_pad_button(&g_in, PAD_DOWN, (b & 0x0002) != 0);
    input_pad_button(&g_in, PAD_LEFT, (b & 0x0004) != 0);
    input_pad_button(&g_in, PAD_RIGHT, (b & 0x0008) != 0);
    input_pad_button(&g_in, PAD_START, (b & 0x0010) != 0);
    input_pad_button(&g_in, PAD_BACK, (b & 0x0020) != 0);
    input_pad_button(&g_in, PAD_LS, (b & 0x0040) != 0);
    input_pad_button(&g_in, PAD_RS, (b & 0x0080) != 0);
    input_pad_button(&g_in, PAD_LB, (b & 0x0100) != 0);
    input_pad_button(&g_in, PAD_RB, (b & 0x0200) != 0);
    input_pad_button(&g_in, PAD_A, (b & 0x1000) != 0);
    input_pad_button(&g_in, PAD_B, (b & 0x2000) != 0);
    input_pad_button(&g_in, PAD_X, (b & 0x4000) != 0);
    input_pad_button(&g_in, PAD_Y, (b & 0x8000) != 0);
}

void plat_poll() {
    input_begin_frame(&g_in);
    MSG msg;
    while (PeekMessageW(&msg, 0, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) g_in.quit = true;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (!g_captured) {
        // ignore raw motion while the cursor is free
        g_in.mdx = g_in.mdy = 0;
    }
    poll_gamepad();
}

void plat_swap() { SwapBuffers(g_hdc); }

// ---------------------------------------------------------------------
//  Audio: waveOut, 16-bit stereo, ring of buffers refilled by a thread
// ---------------------------------------------------------------------
enum { AUDIO_BUFFERS = 4, AUDIO_FRAMES = 1024 };
static HWAVEOUT g_waveOut;
static WAVEHDR g_hdr[AUDIO_BUFFERS];
static i16 g_sbuf[AUDIO_BUFFERS][AUDIO_FRAMES * 2];
static float g_fbuf[AUDIO_FRAMES * 2];
static HANDLE g_audioEvent, g_audioThread;
static volatile LONG g_audioRun;
static AudioCallback g_audioCb;

static void fill_buffer(int i) {
    g_audioCb(g_fbuf, AUDIO_FRAMES);
    for (int s = 0; s < AUDIO_FRAMES * 2; s++) {
        float v = clampf(g_fbuf[s], -1.0f, 1.0f);
        g_sbuf[i][s] = (i16)(v * 32767.0f);
    }
    g_hdr[i].dwFlags &= ~WHDR_DONE;
    waveOutWrite(g_waveOut, &g_hdr[i], sizeof(WAVEHDR));
}

static DWORD WINAPI audio_thread_fn(LPVOID) {
    for (int i = 0; i < AUDIO_BUFFERS; i++) fill_buffer(i);
    while (g_audioRun) {
        WaitForSingleObject(g_audioEvent, 100);
        for (int i = 0; i < AUDIO_BUFFERS; i++)
            if (g_hdr[i].dwFlags & WHDR_DONE) fill_buffer(i);
    }
    return 0;
}

bool plat_audio_start(AudioCallback cb, int sampleRate) {
    WAVEFORMATEX fmt;
    memset(&fmt, 0, sizeof(fmt));
    fmt.wFormatTag = WAVE_FORMAT_PCM;
    fmt.nChannels = 2;
    fmt.nSamplesPerSec = (DWORD)sampleRate;
    fmt.wBitsPerSample = 16;
    fmt.nBlockAlign = 4;
    fmt.nAvgBytesPerSec = (DWORD)sampleRate * 4;
    g_audioEvent = CreateEventW(0, FALSE, FALSE, 0);
    if (waveOutOpen(&g_waveOut, WAVE_MAPPER, &fmt, (DWORD_PTR)g_audioEvent, 0, CALLBACK_EVENT) != MMSYSERR_NOERROR) {
        log_msg("audio: waveOutOpen failed, sound disabled");
        return false;
    }
    for (int i = 0; i < AUDIO_BUFFERS; i++) {
        memset(&g_hdr[i], 0, sizeof(WAVEHDR));
        g_hdr[i].lpData = (LPSTR)g_sbuf[i];
        g_hdr[i].dwBufferLength = AUDIO_FRAMES * 4;
        waveOutPrepareHeader(g_waveOut, &g_hdr[i], sizeof(WAVEHDR));
    }
    g_audioCb = cb;
    g_audioRun = 1;
    g_audioThread = CreateThread(0, 0, audio_thread_fn, 0, 0, 0);
    if (g_audioThread) SetThreadPriority(g_audioThread, THREAD_PRIORITY_TIME_CRITICAL);
    return g_audioThread != 0;
}

void plat_audio_stop() {
    if (!g_audioRun) return;
    g_audioRun = 0;
    SetEvent(g_audioEvent);
    WaitForSingleObject(g_audioThread, 2000);
    waveOutReset(g_waveOut);
    for (int i = 0; i < AUDIO_BUFFERS; i++) waveOutUnprepareHeader(g_waveOut, &g_hdr[i], sizeof(WAVEHDR));
    waveOutClose(g_waveOut);
}

void plat_shutdown() {
    plat_audio_stop();
    apply_capture(false);
    if (g_hglrc) {
        p_wglMakeCurrent(0, 0);
        p_wglDeleteContext(g_hglrc);
    }
    if (g_hwnd) {
        ReleaseDC(g_hwnd, g_hdc);
        DestroyWindow(g_hwnd);
    }
    timeEndPeriod(1);
}

// ---------------------------------------------------------------------
//  Threads, downloads (WinINet, loaded at runtime) and self-update
// ---------------------------------------------------------------------
struct ThreadStart { ThreadFn fn; void* arg; };
static DWORD WINAPI plat_thread_entry(LPVOID p) {
    ThreadStart ts = *(ThreadStart*)p;
    free(p);
    ts.fn(ts.arg);
    return 0;
}
bool plat_thread(ThreadFn fn, void* arg) {
    ThreadStart* ts = (ThreadStart*)malloc(sizeof(ThreadStart));
    ts->fn = fn;
    ts->arg = arg;
    HANDLE h = CreateThread(0, 0, plat_thread_entry, ts, 0, 0);
    if (!h) { free(ts); return false; }
    CloseHandle(h);
    return true;
}

typedef void* HINET;
typedef HINET (WINAPI* PFN_InternetOpenA)(LPCSTR, DWORD, LPCSTR, LPCSTR, DWORD);
typedef HINET (WINAPI* PFN_InternetOpenUrlA)(HINET, LPCSTR, LPCSTR, DWORD, DWORD, DWORD_PTR);
typedef BOOL (WINAPI* PFN_InternetReadFile)(HINET, LPVOID, DWORD, LPDWORD);
typedef BOOL (WINAPI* PFN_InternetCloseHandle)(HINET);
typedef BOOL (WINAPI* PFN_HttpQueryInfoA)(HINET, DWORD, LPVOID, LPDWORD, LPDWORD);

bool plat_download(const char* url, const char* path, volatile long long* bytesDone) {
    static HMODULE wi = 0;
    if (!wi) wi = LoadLibraryA("wininet.dll");
    if (!wi) return false;
    PFN_InternetOpenA pOpen = (PFN_InternetOpenA)(void*)GetProcAddress(wi, "InternetOpenA");
    PFN_InternetOpenUrlA pOpenUrl = (PFN_InternetOpenUrlA)(void*)GetProcAddress(wi, "InternetOpenUrlA");
    PFN_InternetReadFile pRead = (PFN_InternetReadFile)(void*)GetProcAddress(wi, "InternetReadFile");
    PFN_InternetCloseHandle pClose = (PFN_InternetCloseHandle)(void*)GetProcAddress(wi, "InternetCloseHandle");
    PFN_HttpQueryInfoA pQuery = (PFN_HttpQueryInfoA)(void*)GetProcAddress(wi, "HttpQueryInfoA");
    if (!pOpen || !pOpenUrl || !pRead || !pClose) return false;
    HINET net = pOpen("NeonPalms-Updater", 0 /*PRECONFIG*/, 0, 0, 0);
    if (!net) return false;
    // RELOAD | NO_CACHE_WRITE | NO_UI | PRAGMA_NOCACHE
    DWORD flags = 0x80000000u | 0x04000000u | 0x00000200u | 0x00000100u;
    HINET req = pOpenUrl(net, url, 0, 0, flags, 0);
    if (!req) { pClose(net); return false; }
    if (pQuery) {
        DWORD status = 0, sz = sizeof(status);
        if (pQuery(req, 19 /*STATUS_CODE*/ | 0x20000000 /*FLAG_NUMBER*/, &status, &sz, 0) && status != 200) {
            pClose(req); pClose(net);
            return false;
        }
    }
    FILE* f = fopen(path, "wb");
    if (!f) { pClose(req); pClose(net); return false; }
    char buf[16384];
    bool ok = true;
    long long total = 0;
    for (;;) {
        DWORD got = 0;
        if (!pRead(req, buf, sizeof(buf), &got)) { ok = false; break; }
        if (got == 0) break;
        if (fwrite(buf, 1, got, f) != got) { ok = false; break; }
        total += got;
        if (bytesDone) *bytesDone = total;
    }
    fclose(f);
    pClose(req);
    pClose(net);
    return ok && total > 0;
}

static char g_exePath[1024];
bool plat_exe_path(char* out, int n) {
    if (!g_exePath[0]) {
        DWORD r = GetModuleFileNameA(0, g_exePath, (DWORD)sizeof(g_exePath));
        if (r == 0 || r >= sizeof(g_exePath)) { g_exePath[0] = 0; return false; }
    }
    snprintf(out, n, "%s", g_exePath);
    return true;
}

void plat_delete_file(const char* path) { DeleteFileA(path); }

bool plat_install_update(const char* newFile) {
    char exe[1024], old[1100];
    if (!plat_exe_path(exe, sizeof(exe))) return false;
    snprintf(old, sizeof(old), "%s.old", exe);
    DeleteFileA(old);
    // a running .exe can be renamed but not overwritten
    if (!MoveFileExA(exe, old, MOVEFILE_REPLACE_EXISTING)) return false;
    if (!MoveFileExA(newFile, exe, MOVEFILE_REPLACE_EXISTING)) {
        MoveFileExA(old, exe, MOVEFILE_REPLACE_EXISTING);   // roll back
        return false;
    }
    return true;
}

void plat_restart(int argc, char** argv) {
    char exe[1024];
    if (!plat_exe_path(exe, sizeof(exe))) return;
    char cmd[2048];
    snprintf(cmd, sizeof(cmd), "\"%s\"", exe);
    for (int i = 1; i < argc && strlen(cmd) + strlen(argv[i]) + 4 < sizeof(cmd); i++) {
        strcat(cmd, " ");
        strcat(cmd, argv[i]);
    }
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    memset(&pi, 0, sizeof(pi));
    if (CreateProcessA(exe, cmd, 0, 0, FALSE, 0, 0, 0, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        plat_audio_stop();
        ExitProcess(0);
    }
}

int game_main(int argc, char** argv);
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
    char tmp[1024];
    plat_exe_path(tmp, sizeof(tmp));   // remember where we were started from
    return game_main(__argc, __argv);
}
