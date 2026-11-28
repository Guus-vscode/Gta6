// =====================================================================
//  NEON PALMS - base.h
//  Basic types, math (vectors, quaternions, matrices), random numbers
//  and procedural noise. No external dependencies.
// =====================================================================
#pragma once

#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>
#include <math.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int8_t i8;
typedef int16_t i16;
typedef int32_t i32;
typedef int64_t i64;
typedef float f32;
typedef double f64;

#define ARRAY_COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))
#define PI 3.14159265358979f
#define TAU 6.28318530717958f
#define DEG2RAD (PI / 180.0f)
#define RAD2DEG (180.0f / PI)

// ---------------------------------------------------------------------
//  Logging
// ---------------------------------------------------------------------
static FILE* g_logFile = 0;
static void log_msg(const char* fmt, ...) {
    char buf[2048];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    fprintf(stderr, "%s\n", buf);
    if (g_logFile) {
        fprintf(g_logFile, "%s\n", buf);
        fflush(g_logFile);
    }
}

// ---------------------------------------------------------------------
//  Scalars
// ---------------------------------------------------------------------
static inline float minf(float a, float b) { return a < b ? a : b; }
static inline float maxf(float a, float b) { return a > b ? a : b; }
static inline int mini(int a, int b) { return a < b ? a : b; }
static inline int maxi(int a, int b) { return a > b ? a : b; }
static inline float clampf(float x, float a, float b) { return x < a ? a : (x > b ? b : x); }
static inline int clampi(int x, int a, int b) { return x < a ? a : (x > b ? b : x); }
static inline float saturate(float x) { return clampf(x, 0.0f, 1.0f); }
static inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
static inline float signf(float x) { return x < 0.0f ? -1.0f : 1.0f; }
static inline float sqr(float x) { return x * x; }
static inline float smoothstepf(float a, float b, float x) {
    float t = saturate((x - a) / (b - a));
    return t * t * (3.0f - 2.0f * t);
}
static inline float linstep(float a, float b, float x) { return saturate((x - a) / (b - a)); }
static inline float wrap_angle(float a) {
    while (a > PI) a -= TAU;
    while (a < -PI) a += TAU;
    return a;
}
// frame-rate independent exponential approach
static inline float approach_exp(float cur, float target, float rate, float dt) {
    return target + (cur - target) * expf(-rate * dt);
}
static inline float fract_f(float x) { return x - floorf(x); }
static inline float move_towards(float cur, float target, float maxDelta) {
    if (fabsf(target - cur) <= maxDelta) return target;
    return cur + signf(target - cur) * maxDelta;
}

// ---------------------------------------------------------------------
//  Vectors
// ---------------------------------------------------------------------
struct v2 { float x, y; };
struct v3 { float x, y, z; };
struct v4 { float x, y, z, w; };

static inline v2 V2(float x, float y) { v2 r = {x, y}; return r; }
static inline v3 V3(float x, float y, float z) { v3 r = {x, y, z}; return r; }
static inline v4 V4(float x, float y, float z, float w) { v4 r = {x, y, z, w}; return r; }
static inline v4 V4(v3 v, float w) { v4 r = {v.x, v.y, v.z, w}; return r; }

static inline v2 operator+(v2 a, v2 b) { return V2(a.x + b.x, a.y + b.y); }
static inline v2 operator-(v2 a, v2 b) { return V2(a.x - b.x, a.y - b.y); }
static inline v2 operator*(v2 a, float s) { return V2(a.x * s, a.y * s); }
static inline v2 operator*(float s, v2 a) { return V2(a.x * s, a.y * s); }
static inline v2 operator-(v2 a) { return V2(-a.x, -a.y); }
static inline v2& operator+=(v2& a, v2 b) { a.x += b.x; a.y += b.y; return a; }
static inline v2& operator-=(v2& a, v2 b) { a.x -= b.x; a.y -= b.y; return a; }
static inline float dot(v2 a, v2 b) { return a.x * b.x + a.y * b.y; }
static inline float len(v2 a) { return sqrtf(a.x * a.x + a.y * a.y); }
static inline v2 norm(v2 a) { float l = len(a); return l > 1e-8f ? a * (1.0f / l) : V2(0, 0); }
static inline float cross2(v2 a, v2 b) { return a.x * b.y - a.y * b.x; }

static inline v3 operator+(v3 a, v3 b) { return V3(a.x + b.x, a.y + b.y, a.z + b.z); }
static inline v3 operator-(v3 a, v3 b) { return V3(a.x - b.x, a.y - b.y, a.z - b.z); }
static inline v3 operator*(v3 a, v3 b) { return V3(a.x * b.x, a.y * b.y, a.z * b.z); }
static inline v3 operator*(v3 a, float s) { return V3(a.x * s, a.y * s, a.z * s); }
static inline v3 operator*(float s, v3 a) { return V3(a.x * s, a.y * s, a.z * s); }
static inline v3 operator/(v3 a, float s) { float i = 1.0f / s; return V3(a.x * i, a.y * i, a.z * i); }
static inline v3 operator-(v3 a) { return V3(-a.x, -a.y, -a.z); }
static inline v3& operator+=(v3& a, v3 b) { a.x += b.x; a.y += b.y; a.z += b.z; return a; }
static inline v3& operator-=(v3& a, v3 b) { a.x -= b.x; a.y -= b.y; a.z -= b.z; return a; }
static inline v3& operator*=(v3& a, float s) { a.x *= s; a.y *= s; a.z *= s; return a; }
static inline float dot(v3 a, v3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline v3 cross(v3 a, v3 b) { return V3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }
static inline float len2(v3 a) { return dot(a, a); }
static inline float len(v3 a) { return sqrtf(dot(a, a)); }
static inline v3 norm(v3 a) { float l = len(a); return l > 1e-8f ? a * (1.0f / l) : V3(0, 0, 0); }
static inline v3 lerp(v3 a, v3 b, float t) { return a + (b - a) * t; }
static inline v3 vmin(v3 a, v3 b) { return V3(minf(a.x, b.x), minf(a.y, b.y), minf(a.z, b.z)); }
static inline v3 vmax(v3 a, v3 b) { return V3(maxf(a.x, b.x), maxf(a.y, b.y), maxf(a.z, b.z)); }
static inline v3 vabs(v3 a) { return V3(fabsf(a.x), fabsf(a.y), fabsf(a.z)); }
static inline v3 vclamp(v3 a, v3 lo, v3 hi) { return vmin(vmax(a, lo), hi); }
static inline float dist(v3 a, v3 b) { return len(a - b); }
static inline float dist2(v3 a, v3 b) { return len2(a - b); }
static inline float dist_xz(v3 a, v3 b) { return sqrtf(sqr(a.x - b.x) + sqr(a.z - b.z)); }
static inline float len_xz(v3 a) { return sqrtf(a.x * a.x + a.z * a.z); }
static inline v3 flat(v3 a) { return V3(a.x, 0, a.z); }
static inline v3 project_plane(v3 v, v3 n) { return v - n * dot(v, n); }
static inline v3 approach_exp(v3 cur, v3 target, float rate, float dt) {
    return target + (cur - target) * expf(-rate * dt);
}

static inline v4 operator+(v4 a, v4 b) { return V4(a.x + b.x, a.y + b.y, a.z + b.z, a.w + b.w); }
static inline v4 operator*(v4 a, float s) { return V4(a.x * s, a.y * s, a.z * s, a.w * s); }
static inline v3 xyz(v4 a) { return V3(a.x, a.y, a.z); }

// ---------------------------------------------------------------------
//  Quaternions  (x, y, z, w)
// ---------------------------------------------------------------------
struct quat { float x, y, z, w; };
static inline quat Q(float x, float y, float z, float w) { quat q = {x, y, z, w}; return q; }
static inline quat qidentity() { return Q(0, 0, 0, 1); }
static inline quat operator*(quat a, quat b) {
    return Q(a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
             a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
             a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
             a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z);
}
static inline quat qnorm(quat q) {
    float l = sqrtf(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    if (l < 1e-12f) return qidentity();
    float i = 1.0f / l;
    return Q(q.x * i, q.y * i, q.z * i, q.w * i);
}
static inline quat qconj(quat q) { return Q(-q.x, -q.y, -q.z, q.w); }
static inline quat qaxis(v3 axis, float angle) {
    v3 a = norm(axis);
    float s = sinf(angle * 0.5f);
    return Q(a.x * s, a.y * s, a.z * s, cosf(angle * 0.5f));
}
static inline v3 qrot(quat q, v3 v) {
    v3 u = V3(q.x, q.y, q.z);
    v3 t = cross(u, v) * 2.0f;
    return v + t * q.w + cross(u, t);
}
static inline v3 qforward(quat q) { return qrot(q, V3(0, 0, -1)); }
static inline v3 qright(quat q) { return qrot(q, V3(1, 0, 0)); }
static inline v3 qup(quat q) { return qrot(q, V3(0, 1, 0)); }
static inline quat qyaw(float yaw) { return qaxis(V3(0, 1, 0), yaw); }
// integrate angular velocity w (world space) over dt
static inline quat qintegrate(quat q, v3 w, float dt) {
    quat dq = Q(w.x * dt * 0.5f, w.y * dt * 0.5f, w.z * dt * 0.5f, 0);
    dq = dq * q;
    return qnorm(Q(q.x + dq.x, q.y + dq.y, q.z + dq.z, q.w + dq.w));
}
static inline float qdot(quat a, quat b) { return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w; }
static inline quat qnlerp(quat a, quat b, float t) {
    if (qdot(a, b) < 0) b = Q(-b.x, -b.y, -b.z, -b.w);
    return qnorm(Q(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t));
}
// rotation that maps unit vector a onto unit vector b
static inline quat qfrom_to(v3 a, v3 b) {
    float d = dot(a, b);
    if (d > 0.99999f) return qidentity();
    if (d < -0.99999f) {
        v3 axis = cross(V3(1, 0, 0), a);
        if (len2(axis) < 1e-6f) axis = cross(V3(0, 1, 0), a);
        return qaxis(axis, PI);
    }
    v3 c = cross(a, b);
    return qnorm(Q(c.x, c.y, c.z, 1.0f + d));
}
// build orientation from forward (-Z) and up vectors
static inline quat qlook(v3 fwd, v3 up) {
    v3 f = norm(fwd);
    v3 r = norm(cross(f, up));
    if (len2(r) < 1e-8f) r = V3(1, 0, 0);
    v3 u = cross(r, f);
    // matrix columns: r, u, -f
    float m00 = r.x, m01 = u.x, m02 = -f.x;
    float m10 = r.y, m11 = u.y, m12 = -f.y;
    float m20 = r.z, m21 = u.z, m22 = -f.z;
    float tr = m00 + m11 + m22;
    quat q;
    if (tr > 0) {
        float s = sqrtf(tr + 1.0f) * 2.0f;
        q = Q((m21 - m12) / s, (m02 - m20) / s, (m10 - m01) / s, 0.25f * s);
    } else if (m00 > m11 && m00 > m22) {
        float s = sqrtf(1.0f + m00 - m11 - m22) * 2.0f;
        q = Q(0.25f * s, (m01 + m10) / s, (m02 + m20) / s, (m21 - m12) / s);
    } else if (m11 > m22) {
        float s = sqrtf(1.0f + m11 - m00 - m22) * 2.0f;
        q = Q((m01 + m10) / s, 0.25f * s, (m12 + m21) / s, (m02 - m20) / s);
    } else {
        float s = sqrtf(1.0f + m22 - m00 - m11) * 2.0f;
        q = Q((m02 + m20) / s, (m12 + m21) / s, 0.25f * s, (m10 - m01) / s);
    }
    return qnorm(q);
}
static inline float yaw_of(v3 fwd) { return atan2f(-fwd.x, -fwd.z); }

// ---------------------------------------------------------------------
//  3x3 matrix (row major, m[r][c])
// ---------------------------------------------------------------------
struct m3 { float m[3][3]; };
static inline m3 m3_from_quat(quat q) {
    m3 r;
    float xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
    float xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
    float wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;
    r.m[0][0] = 1 - 2 * (yy + zz); r.m[0][1] = 2 * (xy - wz);     r.m[0][2] = 2 * (xz + wy);
    r.m[1][0] = 2 * (xy + wz);     r.m[1][1] = 1 - 2 * (xx + zz); r.m[1][2] = 2 * (yz - wx);
    r.m[2][0] = 2 * (xz - wy);     r.m[2][1] = 2 * (yz + wx);     r.m[2][2] = 1 - 2 * (xx + yy);
    return r;
}
static inline v3 m3_mul(const m3& a, v3 v) {
    return V3(a.m[0][0] * v.x + a.m[0][1] * v.y + a.m[0][2] * v.z,
              a.m[1][0] * v.x + a.m[1][1] * v.y + a.m[1][2] * v.z,
              a.m[2][0] * v.x + a.m[2][1] * v.y + a.m[2][2] * v.z);
}
static inline v3 m3_mul_t(const m3& a, v3 v) {  // transpose(a) * v
    return V3(a.m[0][0] * v.x + a.m[1][0] * v.y + a.m[2][0] * v.z,
              a.m[0][1] * v.x + a.m[1][1] * v.y + a.m[2][1] * v.z,
              a.m[0][2] * v.x + a.m[1][2] * v.y + a.m[2][2] * v.z);
}
static inline m3 m3_identity() {
    m3 r;
    memset(&r, 0, sizeof(r));
    r.m[0][0] = r.m[1][1] = r.m[2][2] = 1;
    return r;
}

// ---------------------------------------------------------------------
//  4x4 matrix, column major (OpenGL): m[c*4 + r]
// ---------------------------------------------------------------------
struct m4 { float m[16]; };
static inline m4 m4_identity() {
    m4 r;
    memset(&r, 0, sizeof(r));
    r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1;
    return r;
}
static inline m4 operator*(const m4& a, const m4& b) {
    m4 r;
    for (int c = 0; c < 4; c++)
        for (int rr = 0; rr < 4; rr++) {
            float s = 0;
            for (int k = 0; k < 4; k++) s += a.m[k * 4 + rr] * b.m[c * 4 + k];
            r.m[c * 4 + rr] = s;
        }
    return r;
}
static inline v4 m4_mul(const m4& a, v4 v) {
    return V4(a.m[0] * v.x + a.m[4] * v.y + a.m[8] * v.z + a.m[12] * v.w,
              a.m[1] * v.x + a.m[5] * v.y + a.m[9] * v.z + a.m[13] * v.w,
              a.m[2] * v.x + a.m[6] * v.y + a.m[10] * v.z + a.m[14] * v.w,
              a.m[3] * v.x + a.m[7] * v.y + a.m[11] * v.z + a.m[15] * v.w);
}
static inline v3 m4_point(const m4& a, v3 p) { return xyz(m4_mul(a, V4(p, 1))); }
static inline m4 m4_perspective(float fovy, float aspect, float zn, float zf) {
    m4 r;
    memset(&r, 0, sizeof(r));
    float f = 1.0f / tanf(fovy * 0.5f);
    r.m[0] = f / aspect;
    r.m[5] = f;
    r.m[10] = (zf + zn) / (zn - zf);
    r.m[11] = -1;
    r.m[14] = 2 * zf * zn / (zn - zf);
    return r;
}
static inline m4 m4_ortho(float l, float rr, float b, float t, float n, float f) {
    m4 r = m4_identity();
    r.m[0] = 2 / (rr - l);
    r.m[5] = 2 / (t - b);
    r.m[10] = -2 / (f - n);
    r.m[12] = -(rr + l) / (rr - l);
    r.m[13] = -(t + b) / (t - b);
    r.m[14] = -(f + n) / (f - n);
    return r;
}
static inline m4 m4_lookat(v3 eye, v3 target, v3 up) {
    v3 f = norm(target - eye);
    v3 s = norm(cross(f, up));
    if (len2(s) < 1e-8f) s = V3(1, 0, 0);
    v3 u = cross(s, f);
    m4 r = m4_identity();
    r.m[0] = s.x; r.m[4] = s.y; r.m[8] = s.z;
    r.m[1] = u.x; r.m[5] = u.y; r.m[9] = u.z;
    r.m[2] = -f.x; r.m[6] = -f.y; r.m[10] = -f.z;
    r.m[12] = -dot(s, eye);
    r.m[13] = -dot(u, eye);
    r.m[14] = dot(f, eye);
    return r;
}
static inline m4 m4_trs(v3 p, quat q, v3 s) {
    m3 R = m3_from_quat(q);
    m4 r;
    for (int c = 0; c < 3; c++) {
        float sc = c == 0 ? s.x : (c == 1 ? s.y : s.z);
        r.m[c * 4 + 0] = R.m[0][c] * sc;
        r.m[c * 4 + 1] = R.m[1][c] * sc;
        r.m[c * 4 + 2] = R.m[2][c] * sc;
        r.m[c * 4 + 3] = 0;
    }
    r.m[12] = p.x; r.m[13] = p.y; r.m[14] = p.z; r.m[15] = 1;
    return r;
}
static inline m4 m4_inverse(const m4& mat) {
    const float* m = mat.m;
    float inv[16];
    inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
    inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
    inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
    inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
    inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
    inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
    inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
    inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] + m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
    inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] + m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
    inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
    inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
    inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
    inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
    inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] + m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
    inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] - m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
    inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] + m[8] * m[1] * m[6] - m[8] * m[2] * m[5];
    float det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
    m4 r;
    if (fabsf(det) < 1e-20f) return m4_identity();
    det = 1.0f / det;
    for (int i = 0; i < 16; i++) r.m[i] = inv[i] * det;
    return r;
}

// ---------------------------------------------------------------------
//  Colors
// ---------------------------------------------------------------------
static inline u32 rgba8(int r, int g, int b, int a = 255) {
    return (u32)clampi(r, 0, 255) | ((u32)clampi(g, 0, 255) << 8) | ((u32)clampi(b, 0, 255) << 16) | ((u32)clampi(a, 0, 255) << 24);
}
static inline u32 rgbaf(v3 c, float a = 1.0f) {
    return rgba8((int)(saturate(c.x) * 255.0f + 0.5f), (int)(saturate(c.y) * 255.0f + 0.5f), (int)(saturate(c.z) * 255.0f + 0.5f), (int)(saturate(a) * 255.0f + 0.5f));
}
static inline v3 hex3(u32 hex) {
    return V3(((hex >> 16) & 255) / 255.0f, ((hex >> 8) & 255) / 255.0f, (hex & 255) / 255.0f);
}
static inline u32 with_alpha(u32 c, int a) { return (c & 0x00FFFFFFu) | ((u32)clampi(a, 0, 255) << 24); }

// ---------------------------------------------------------------------
//  Hashing / random numbers
// ---------------------------------------------------------------------
static inline u32 hash_u32(u32 x) {
    x ^= x >> 16; x *= 0x7feb352dU;
    x ^= x >> 15; x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}
static inline u32 hash2i(int x, int y) { return hash_u32((u32)x * 0x8da6b343U ^ hash_u32((u32)y * 0xd8163841U + 0x9e3779b9U)); }
static inline u32 hash3i(int x, int y, int z) { return hash_u32(hash2i(x, y) ^ ((u32)z * 0xcb1ab31fU)); }
static inline float hash_float(u32 h) { return (float)(h >> 8) * (1.0f / 16777216.0f); }
static inline float hash2f(int x, int y) { return hash_float(hash2i(x, y)); }

struct Rng { u64 s; };
static inline u32 rng_next(Rng* r) {
    // PCG-ish xorshift64*
    r->s ^= r->s >> 12; r->s ^= r->s << 25; r->s ^= r->s >> 27;
    return (u32)((r->s * 2685821657736338717ULL) >> 32);
}
static inline Rng rng_make(u64 seed) { Rng r; r.s = seed * 0x9E3779B97F4A7C15ULL + 0x1234567ULL; if (!r.s) r.s = 1; rng_next(&r); return r; }
static inline float rng_f(Rng* r) { return (float)(rng_next(r) >> 8) * (1.0f / 16777216.0f); }
static inline float rng_range(Rng* r, float a, float b) { return a + (b - a) * rng_f(r); }
static inline int rng_int(Rng* r, int n) { return n <= 0 ? 0 : (int)(rng_next(r) % (u32)n); }
static inline bool rng_chance(Rng* r, float p) { return rng_f(r) < p; }
static inline v3 rng_unit(Rng* r) {
    for (;;) {
        v3 v = V3(rng_range(r, -1, 1), rng_range(r, -1, 1), rng_range(r, -1, 1));
        float l = len2(v);
        if (l > 0.01f && l <= 1.0f) return v / sqrtf(l);
    }
}

// ---------------------------------------------------------------------
//  Noise
// ---------------------------------------------------------------------
static inline float fade5(float t) { return t * t * t * (t * (t * 6 - 15) + 10); }
static inline float grad2(u32 h, float x, float y) {
    switch (h & 7) {
        case 0: return x + y;
        case 1: return -x + y;
        case 2: return x - y;
        case 3: return -x - y;
        case 4: return x;
        case 5: return -x;
        case 6: return y;
        default: return -y;
    }
}
// gradient noise in roughly [-1, 1]
static float noise2(float x, float y, u32 seed = 0) {
    int xi = (int)floorf(x), yi = (int)floorf(y);
    float xf = x - xi, yf = y - yi;
    float u = fade5(xf), v = fade5(yf);
    u32 s = seed * 0x27d4eb2dU;
    float n00 = grad2(hash2i(xi, yi) ^ s, xf, yf);
    float n10 = grad2(hash2i(xi + 1, yi) ^ s, xf - 1, yf);
    float n01 = grad2(hash2i(xi, yi + 1) ^ s, xf, yf - 1);
    float n11 = grad2(hash2i(xi + 1, yi + 1) ^ s, xf - 1, yf - 1);
    return lerpf(lerpf(n00, n10, u), lerpf(n01, n11, u), v) * 0.7071f;
}
static float fbm2(float x, float y, int octaves, u32 seed = 0, float lac = 2.0f, float gain = 0.5f) {
    float sum = 0, amp = 1, norm_ = 0;
    for (int i = 0; i < octaves; i++) {
        sum += noise2(x, y, seed + i * 17) * amp;
        norm_ += amp;
        amp *= gain;
        // rotate domain a bit between octaves to hide grid artifacts
        float nx = x * 1.6f - y * 1.2f, ny = x * 1.2f + y * 1.6f;
        x = nx * (lac / 2.0f) + 13.7f;
        y = ny * (lac / 2.0f) + 7.3f;
    }
    return sum / norm_;
}
static float ridged2(float x, float y, int octaves, u32 seed = 0) {
    float sum = 0, amp = 0.5f, prev = 1.0f;
    for (int i = 0; i < octaves; i++) {
        float n = 1.0f - fabsf(noise2(x, y, seed + i * 31));
        n = n * n;
        sum += n * amp * prev;
        prev = n;
        amp *= 0.5f;
        float nx = x * 1.6f - y * 1.2f, ny = x * 1.2f + y * 1.6f;
        x = nx + 5.1f;
        y = ny + 9.7f;
    }
    return sum;
}
// tileable value noise on a period-p lattice (used for textures)
static float tile_noise2(float x, float y, int period, u32 seed) {
    int xi = (int)floorf(x), yi = (int)floorf(y);
    float xf = x - xi, yf = y - yi;
    float u = fade5(xf), v = fade5(yf);
    int x0 = ((xi % period) + period) % period, y0 = ((yi % period) + period) % period;
    int x1 = (x0 + 1) % period, y1 = (y0 + 1) % period;
    u32 s = seed * 0x9E3779B9U;
    float n00 = grad2(hash2i(x0, y0) ^ s, xf, yf);
    float n10 = grad2(hash2i(x1, y0) ^ s, xf - 1, yf);
    float n01 = grad2(hash2i(x0, y1) ^ s, xf, yf - 1);
    float n11 = grad2(hash2i(x1, y1) ^ s, xf - 1, yf - 1);
    return lerpf(lerpf(n00, n10, u), lerpf(n01, n11, u), v) * 0.7071f;
}

// ---------------------------------------------------------------------
//  Small dynamic array (POD only)
// ---------------------------------------------------------------------
template <typename T>
struct Array {
    T* data = 0;
    int count = 0;
    int cap = 0;
    void reserve(int n) {
        if (n <= cap) return;
        int nc = cap ? cap : 16;
        while (nc < n) nc *= 2;
        data = (T*)realloc(data, sizeof(T) * nc);
        cap = nc;
    }
    T& push(const T& v) {
        if (count >= cap) reserve(count + 1);
        data[count] = v;
        return data[count++];
    }
    T* push_n(int n) {
        reserve(count + n);
        T* p = data + count;
        count += n;
        return p;
    }
    void clear() { count = 0; }
    void free_mem() { ::free(data); data = 0; count = cap = 0; }
    T& operator[](int i) { return data[i]; }
    const T& operator[](int i) const { return data[i]; }
    void remove_swap(int i) { data[i] = data[--count]; }
};
