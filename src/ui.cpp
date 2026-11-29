// =====================================================================
//  NEON PALMS - ui.cpp
//  2D batch renderer with signed-distance-field text (built at startup
//  from compact glyph bitmaps), shapes, and textured quads.
// =====================================================================
#include "font_data.h"

#define FONT_SDF 32          // sdf cell size
#define FONT_COLS 16
#define FONT_ROWS 6

struct UIVtx { float x, y, u, v; u32 color; u32 mode; };

struct UI {
    GLuint vao, vbo;
    Array<UIVtx> verts;
    GLuint fontTex, whiteTex;
    GLuint curTex;
    float w, h;
    float scale;     // pixels per reference unit (1080p)
    bool circleMode;
    v4 circle;
};
static UI g_ui;

// 1D squared euclidean distance transform (Felzenszwalb & Huttenlocher)
static void edt1d(const float* f, float* d, int n, int* v, float* z) {
    int k = 0;
    v[0] = 0;
    z[0] = -1e20f;
    z[1] = 1e20f;
    for (int q = 1; q < n; q++) {
        float s = ((f[q] + q * q) - (f[v[k]] + v[k] * v[k])) / (2.0f * q - 2.0f * v[k]);
        while (s <= z[k]) {
            k--;
            s = ((f[q] + q * q) - (f[v[k]] + v[k] * v[k])) / (2.0f * q - 2.0f * v[k]);
        }
        k++;
        v[k] = q;
        z[k] = s;
        z[k + 1] = 1e20f;
    }
    k = 0;
    for (int q = 0; q < n; q++) {
        while (z[k + 1] < q) k++;
        d[q] = (q - v[k]) * (q - v[k]) + f[v[k]];
    }
}
static void edt2d(float* grid, int w, int h) {
    int n = maxi(w, h);
    float* f = (float*)malloc(sizeof(float) * n);
    float* d = (float*)malloc(sizeof(float) * n);
    int* v = (int*)malloc(sizeof(int) * n);
    float* z = (float*)malloc(sizeof(float) * (n + 1));
    for (int x = 0; x < w; x++) {
        for (int y = 0; y < h; y++) f[y] = grid[y * w + x];
        edt1d(f, d, h, v, z);
        for (int y = 0; y < h; y++) grid[y * w + x] = d[y];
    }
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) f[x] = grid[y * w + x];
        edt1d(f, d, w, v, z);
        for (int x = 0; x < w; x++) grid[y * w + x] = d[x];
    }
    free(f); free(d); free(v); free(z);
}

static void ui_build_font() {
    const char* alpha = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz#$";
    int lut[128];
    for (int i = 0; i < 128; i++) lut[i] = -1;
    for (int i = 0; i < 64; i++) lut[(int)alpha[i]] = i;
    const int C = FONT_CELL;
    int totalBits = 95 * C * C;
    u8* bits = (u8*)calloc(totalBits, 1);
    int pos = 0, bit = 0;
    int run = 0, shift = 0;
    for (int s = 0; FONT_RLE[s]; s++) {
        for (const char* p = FONT_RLE[s]; *p; p++) {
            int dgt = lut[(int)*p];
            if (dgt >= 32) { run |= (dgt - 32) << shift; shift += 5; continue; }
            run |= dgt << shift;
            for (int k = 0; k < run && pos < totalBits; k++) bits[pos++] = (u8)bit;
            bit ^= 1;
            run = 0;
            shift = 0;
        }
    }
    const int AW = FONT_COLS * FONT_SDF, AH = FONT_ROWS * FONT_SDF;
    u8* atlas = (u8*)calloc(AW * AH, 1);
    float* in = (float*)malloc(sizeof(float) * C * C);
    float* out = (float*)malloc(sizeof(float) * C * C);
    const float spread = 9.0f;
    for (int g = 0; g < 95; g++) {
        const u8* gb = bits + g * C * C;
        for (int i = 0; i < C * C; i++) {
            in[i] = gb[i] ? 0.0f : 1e20f;   // distance to inside pixels
            out[i] = gb[i] ? 1e20f : 0.0f;  // distance to outside pixels
        }
        edt2d(in, C, C);
        edt2d(out, C, C);
        int cx = (g % FONT_COLS) * FONT_SDF, cy = (g / FONT_COLS) * FONT_SDF;
        for (int y = 0; y < FONT_SDF; y++)
            for (int x = 0; x < FONT_SDF; x++) {
                // sample the 2x2 block center
                float best = 0;
                float acc = 0;
                for (int sy = 0; sy < 2; sy++)
                    for (int sx = 0; sx < 2; sx++) {
                        int px = x * 2 + sx, py = y * 2 + sy;
                        float di = sqrtf(in[py * C + px]), dout = sqrtf(out[py * C + px]);
                        float sd = di > 0 ? -(di - 0.5f) : (dout - 0.5f);  // >0 inside
                        acc += sd;
                    }
                best = acc * 0.25f;
                float v = clampf(0.5f + best / (2.0f * spread), 0, 1);
                atlas[(cy + y) * AW + cx + x] = (u8)(v * 255.0f + 0.5f);
            }
    }
    g_ui.fontTex = tex_create_2d(AW, AH, GL_R8, GL_RED, GL_UNSIGNED_BYTE, atlas, true, false, false);
    free(atlas);
    free(in);
    free(out);
    free(bits);
}

static void ui_init() {
    memset(&g_ui, 0, sizeof(g_ui));
    ui_build_font();
    u8 white[4] = {255, 255, 255, 255};
    g_ui.whiteTex = tex_create_2d(1, 1, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, white, false, false, false);
    glGenVertexArrays(1, &g_ui.vao);
    glBindVertexArray(g_ui.vao);
    glGenBuffers(1, &g_ui.vbo);
    glBindBuffer(GL_ARRAY_BUFFER, g_ui.vbo);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(UIVtx), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(UIVtx), (void*)8);
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(UIVtx), (void*)16);
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(UIVtx), (void*)20);
    glBindVertexArray(0);
}

static void ui_flush() {
    if (g_ui.verts.count == 0) return;
    glUseProgram(R.ui.prog);
    set_v2(R.ui, "uViewport", g_ui.w, g_ui.h);
    set_v4(R.ui, "uCircle", g_ui.circle);
    tex_bind(0, g_ui.curTex ? g_ui.curTex : g_ui.whiteTex);
    glBindVertexArray(g_ui.vao);
    glBindBuffer(GL_ARRAY_BUFFER, g_ui.vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(UIVtx) * g_ui.verts.count, g_ui.verts.data, GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, g_ui.verts.count);
    g_ui.verts.clear();
}

static void ui_set_tex(GLuint t) {
    if (t != g_ui.curTex) {
        ui_flush();
        g_ui.curTex = t;
    }
}

static void ui_begin() {
    g_ui.w = (float)g_in.width;
    g_ui.h = (float)g_in.height;
    g_ui.scale = g_ui.h / 1080.0f;
    glViewport(0, 0, g_in.width, g_in.height);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    g_ui.curTex = 0;
}
static void ui_end() {
    ui_flush();
    glDisable(GL_BLEND);
}

static inline u32 ui_mode(int mode, float soft = 0, float outline = 0) {
    return (u32)mode | ((u32)(saturate(soft) * 255) << 8) | ((u32)(saturate(outline) * 255) << 16);
}

static void ui_quad(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, u32 col, u32 mode) {
    UIVtx* v = g_ui.verts.push_n(6);
    UIVtx a = {x0, y0, u0, v0, col, mode}, b = {x1, y0, u1, v0, col, mode}, c = {x1, y1, u1, v1, col, mode}, d = {x0, y1, u0, v1, col, mode};
    v[0] = a; v[1] = b; v[2] = c; v[3] = a; v[4] = c; v[5] = d;
}
static void ui_quad4(v2 p0, v2 p1, v2 p2, v2 p3, v2 t0, v2 t1, v2 t2, v2 t3, u32 col, u32 mode) {
    UIVtx* v = g_ui.verts.push_n(6);
    UIVtx a = {p0.x, p0.y, t0.x, t0.y, col, mode}, b = {p1.x, p1.y, t1.x, t1.y, col, mode}, c = {p2.x, p2.y, t2.x, t2.y, col, mode}, d = {p3.x, p3.y, t3.x, t3.y, col, mode};
    v[0] = a; v[1] = b; v[2] = c; v[3] = a; v[4] = c; v[5] = d;
}

static void ui_rect(float x, float y, float w, float h, u32 col) {
    ui_set_tex(g_ui.whiteTex);
    ui_quad(x, y, x + w, y + h, 0, 0, 1, 1, col, ui_mode(0));
}
static void ui_tri(v2 a, v2 b, v2 c, u32 col) {
    ui_set_tex(g_ui.whiteTex);
    UIVtx* v = g_ui.verts.push_n(3);
    UIVtx A = {a.x, a.y, 0, 0, col, ui_mode(0)}, B = {b.x, b.y, 0, 0, col, ui_mode(0)}, C = {c.x, c.y, 0, 0, col, ui_mode(0)};
    v[0] = A; v[1] = B; v[2] = C;
}
static void ui_circle(float cx, float cy, float r, u32 col, int seg = 24) {
    for (int i = 0; i < seg; i++) {
        float a0 = TAU * i / seg, a1 = TAU * (i + 1) / seg;
        ui_tri(V2(cx, cy), V2(cx + cosf(a0) * r, cy + sinf(a0) * r), V2(cx + cosf(a1) * r, cy + sinf(a1) * r), col);
    }
}
static void ui_ring(float cx, float cy, float r0, float r1, u32 col, int seg = 32, float a0 = 0, float a1 = TAU) {
    for (int i = 0; i < seg; i++) {
        float t0 = a0 + (a1 - a0) * i / seg, t1 = a0 + (a1 - a0) * (i + 1) / seg;
        v2 p0 = V2(cx + cosf(t0) * r0, cy + sinf(t0) * r0), p1 = V2(cx + cosf(t1) * r0, cy + sinf(t1) * r0);
        v2 p2 = V2(cx + cosf(t1) * r1, cy + sinf(t1) * r1), p3 = V2(cx + cosf(t0) * r1, cy + sinf(t0) * r1);
        ui_tri(p0, p1, p2, col);
        ui_tri(p0, p2, p3, col);
    }
}
static void ui_star(float cx, float cy, float r, u32 col) {
    v2 pts[10];
    for (int i = 0; i < 10; i++) {
        float a = -PI * 0.5f + i * PI / 5.0f;
        float rr = (i % 2 == 0) ? r : r * 0.45f;
        pts[i] = V2(cx + cosf(a) * rr, cy + sinf(a) * rr);
    }
    for (int i = 0; i < 10; i++) ui_tri(V2(cx, cy), pts[i], pts[(i + 1) % 10], col);
}

static float ui_text_width(const char* s, float size) {
    float sc = size / FONT_SIZE_PX;
    float w = 0;
    for (; *s; s++) {
        int c = (unsigned char)*s;
        if (c < 32 || c > 126) c = '?';
        w += FONT_ADVANCE[c - 32] * sc;
    }
    return w;
}

enum { ALIGN_LEFT = 0, ALIGN_CENTER = 1, ALIGN_RIGHT = 2 };

static void ui_text(float x, float y, float size, const char* s, u32 col, int align = ALIGN_LEFT, float outline = 0.0f, float italic = 0.0f) {
    ui_set_tex(g_ui.fontTex);
    float sc = size / FONT_SIZE_PX;
    float w = ui_text_width(s, size);
    if (align == ALIGN_CENTER) x -= w * 0.5f;
    else if (align == ALIGN_RIGHT) x -= w;
    float cellPx = FONT_CELL * sc;
    float pen = x;
    u32 mode = ui_mode(1, size < 24 ? 0.25f : 0.0f, outline);
    for (; *s; s++) {
        int c = (unsigned char)*s;
        if (c < 32 || c > 126) c = '?';
        int g = c - 32;
        if (c != ' ') {
            float u0 = (float)(g % FONT_COLS) / FONT_COLS, v0 = (float)(g / FONT_COLS) / FONT_ROWS;
            float u1 = u0 + 1.0f / FONT_COLS, v1 = v0 + 1.0f / FONT_ROWS;
            float qx = pen - FONT_OX * sc, qy = y - FONT_BASE * sc;
            float sk = italic * cellPx;
            ui_quad4(V2(qx + sk, qy), V2(qx + cellPx + sk, qy), V2(qx + cellPx, qy + cellPx), V2(qx, qy + cellPx),
                     V2(u0, v0), V2(u1, v0), V2(u1, v1), V2(u0, v1), col, mode);
        }
        pen += FONT_ADVANCE[g] * sc;
    }
}

static void ui_textf(float x, float y, float size, u32 col, int align, float outline, const char* fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    ui_text(x, y, size, buf, col, align, outline);
}

// text with a soft dark shadow (readable over any background)
static void ui_text_shadow(float x, float y, float size, const char* s, u32 col, int align = ALIGN_LEFT, float italic = 0.0f) {
    float o = maxf(1.5f, size * 0.06f);
    u32 a = (col >> 24) & 255;
    ui_text(x + o, y + o, size, s, rgba8(0, 0, 0, (int)(a * 0.6f)), align, 0, italic);
    ui_text(x, y, size, s, col, align, 0, italic);
}

// textured quad with circular mask (minimap)
static void ui_map_circle(float cx, float cy, float r, v2 centerUV, float uvRadius, float rot, u32 tint, GLuint tex = 0) {
    ui_flush();
    g_ui.circle = V4(cx, cy, r, 0);
    ui_set_tex(tex ? tex : WG.mapTex);
    v2 corners[4] = {V2(-1, -1), V2(1, -1), V2(1, 1), V2(-1, 1)};
    v2 p[4], t[4];
    float cs = cosf(rot), sn = sinf(rot);
    for (int i = 0; i < 4; i++) {
        p[i] = V2(cx + corners[i].x * r, cy + corners[i].y * r);
        v2 c = corners[i];
        v2 rc = V2(c.x * cs - c.y * sn, c.x * sn + c.y * cs);
        t[i] = V2(centerUV.x + rc.x * uvRadius, centerUV.y + rc.y * uvRadius);
    }
    ui_quad4(p[0], p[1], p[2], p[3], t[0], t[1], t[2], t[3], tint, ui_mode(3));
}

static void ui_image(GLuint tex, float x, float y, float w, float h, v2 uv0, v2 uv1, u32 tint) {
    ui_set_tex(tex);
    ui_quad(x, y, x + w, y + h, uv0.x, uv0.y, uv1.x, uv1.y, tint, ui_mode(2));
}

// thick line clipped to the current map circle (draw right after ui_map_circle, before anything else)
static void ui_line_masked(v2 a, v2 b, float w, u32 col) {
    v2 d = b - a;
    float l = len(d);
    if (l < 0.01f) return;
    v2 n = V2(-d.y / l, d.x / l) * (w * 0.5f);
    ui_set_tex(g_ui.whiteTex);
    ui_quad4(a + n, b + n, b - n, a - n, V2(0, 0), V2(0, 0), V2(0, 0), V2(0, 0), col, ui_mode(3));
}

static inline u32 rgba_hex(u32 hex, int a) {
    return rgba8((hex >> 16) & 255, (hex >> 8) & 255, hex & 255, a);
}
