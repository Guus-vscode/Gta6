// =====================================================================
//  NEON PALMS - sky.cpp
//  CPU single-scattering atmosphere (Rayleigh + Mie). Produces a small
//  lat-long sky radiance texture used for the sky, fog, reflections and
//  ambient light, so everything shares one consistent sky.
// =====================================================================

#define ATM_RP 6360e3f
#define ATM_RA 6420e3f
#define ATM_HR 7994.0f
#define ATM_HM 1200.0f
#define ATM_G 0.76f
static const v3 ATM_BETA_R = {5.8e-6f, 13.5e-6f, 33.1e-6f};
static const float ATM_BETA_M = 12e-6f;

#define TR_NH 32
#define TR_NMU 128
static float g_trR[TR_NH][TR_NMU];  // optical depth (rayleigh) toward the light
static float g_trM[TR_NH][TR_NMU];

#define SKY_W 64
#define SKY_H 32

struct SkyState {
    float lut[SKY_H][SKY_W][4];   // rgb radiance (float)
    GLuint tex;
    v3 sunDir, moonDir;
    v3 sunColor, moonColor;
    v3 skyAmbient, groundAmbient;
    v3 cloudSun;
    float sunVis, moonVis, night;
    int nextRow;
    float sunIntensity;
};
static SkyState g_sky;

static bool ray_sphere(v3 o, v3 d, float R, float* t0, float* t1) {
    float b = dot(o, d);
    float c = dot(o, o) - R * R;
    float disc = b * b - c;
    if (disc < 0) return false;
    float s = sqrtf(disc);
    *t0 = -b - s;
    *t1 = -b + s;
    return true;
}

static void sky_precompute() {
    for (int i = 0; i < TR_NH; i++) {
        float hf = (float)i / (TR_NH - 1);
        float h = hf * hf * 60000.0f;
        for (int j = 0; j < TR_NMU; j++) {
            float mu = -1.0f + 2.0f * j / (TR_NMU - 1);
            v3 o = V3(0, ATM_RP + h, 0);
            v3 d = V3(sqrtf(maxf(0.0f, 1 - mu * mu)), mu, 0);
            float t0, t1;
            // blocked by the planet?
            if (ray_sphere(o, d, ATM_RP - 200.0f, &t0, &t1) && t0 > 0) {
                g_trR[i][j] = 1e9f;
                g_trM[i][j] = 1e9f;
                continue;
            }
            ray_sphere(o, d, ATM_RA, &t0, &t1);
            float tmax = t1;
            const int N = 48;
            float ds = tmax / N, odR = 0, odM = 0;
            for (int k = 0; k < N; k++) {
                v3 p = o + d * ((k + 0.5f) * ds);
                float hh = len(p) - ATM_RP;
                odR += expf(-hh / ATM_HR) * ds;
                odM += expf(-hh / ATM_HM) * ds;
            }
            g_trR[i][j] = odR;
            g_trM[i][j] = odM;
        }
    }
}

static void sky_light_depth(float h, float mu, float* odR, float* odM) {
    float hf = sqrtf(clampf(h, 0, 60000.0f) / 60000.0f) * (TR_NH - 1);
    float mf = (clampf(mu, -1, 1) + 1.0f) * 0.5f * (TR_NMU - 1);
    int hi = (int)hf, mi = (int)mf;
    if (hi >= TR_NH - 1) hi = TR_NH - 2;
    if (mi >= TR_NMU - 1) mi = TR_NMU - 2;
    float fh = hf - hi, fm = mf - mi;
    float r00 = g_trR[hi][mi], r01 = g_trR[hi][mi + 1], r10 = g_trR[hi + 1][mi], r11 = g_trR[hi + 1][mi + 1];
    float m00 = g_trM[hi][mi], m01 = g_trM[hi][mi + 1], m10 = g_trM[hi + 1][mi], m11 = g_trM[hi + 1][mi + 1];
    // avoid blending with the "blocked" sentinel: use nearest when any is blocked
    if (r00 > 1e8f || r01 > 1e8f || r10 > 1e8f || r11 > 1e8f) {
        int ii = fh < 0.5f ? hi : hi + 1, jj = fm < 0.5f ? mi : mi + 1;
        *odR = g_trR[ii][jj];
        *odM = g_trM[ii][jj];
        return;
    }
    *odR = lerpf(lerpf(r00, r01, fm), lerpf(r10, r11, fm), fh);
    *odM = lerpf(lerpf(m00, m01, fm), lerpf(m10, m11, fm), fh);
}

static v3 sky_transmittance(float h, float mu) {
    float odR, odM;
    sky_light_depth(h, mu, &odR, &odM);
    if (odR > 1e8f) return V3(0, 0, 0);
    v3 tau = ATM_BETA_R * odR + V3(1, 1, 1) * (ATM_BETA_M * 1.11f * odM);
    return V3(expf(-tau.x), expf(-tau.y), expf(-tau.z));
}

static inline v3 sky_dir_from_uv(float u, float v) {
    float az = (u - 0.5f) * TAU;
    float vv = (v - 0.5f) * 2.0f;
    float el = signf(vv) * vv * vv * (PI * 0.5f);
    return V3(sinf(az) * cosf(el), sinf(el), -cosf(az) * cosf(el));
}

static inline float phase_r(float mu) { return 3.0f / (16.0f * PI) * (1 + mu * mu); }
static inline float phase_m(float mu) {
    float g = ATM_G, g2 = g * g;
    return 3.0f / (8.0f * PI) * ((1 - g2) * (1 + mu * mu)) / ((2 + g2) * powf(1 + g2 - 2 * g * mu, 1.5f));
}

// single scattering along a view ray from altitude h0; returns radiance for unit light intensity
static void sky_scatter(v3 d, float h0, v3 L1, float I1, v3 L2, float I2, v3* out) {
    v3 o = V3(0, ATM_RP + h0, 0);
    float t0, t1;
    ray_sphere(o, d, ATM_RA, &t0, &t1);
    float tmax = t1;
    float g0, g1;
    if (ray_sphere(o, d, ATM_RP, &g0, &g1) && g0 > 0) tmax = g0;
    const int N = 16;
    float ds = tmax / N;
    float odR = 0, odM = 0;
    v3 sumR1 = V3(0, 0, 0), sumM1 = V3(0, 0, 0), sumR2 = V3(0, 0, 0), sumM2 = V3(0, 0, 0);
    for (int k = 0; k < N; k++) {
        v3 p = o + d * ((k + 0.5f) * ds);
        float pl = len(p);
        float h = pl - ATM_RP;
        float rR = expf(-h / ATM_HR) * ds, rM = expf(-h / ATM_HM) * ds;
        odR += rR * 0.5f;
        odM += rM * 0.5f;
        v3 up = p / pl;
        for (int li = 0; li < 2; li++) {
            float I = li == 0 ? I1 : I2;
            if (I <= 0) continue;
            v3 Ld = li == 0 ? L1 : L2;
            float lR, lM;
            sky_light_depth(h, dot(up, Ld), &lR, &lM);
            if (lR > 1e8f) continue;
            v3 tau = ATM_BETA_R * (odR + lR) + V3(1, 1, 1) * (ATM_BETA_M * 1.11f * (odM + lM));
            v3 T = V3(expf(-tau.x), expf(-tau.y), expf(-tau.z));
            if (li == 0) { sumR1 += T * rR; sumM1 += T * rM; }
            else { sumR2 += T * rR; sumM2 += T * rM; }
        }
        odR += rR * 0.5f;
        odM += rM * 0.5f;
    }
    float mu1 = dot(d, L1), mu2 = dot(d, L2);
    v3 r = V3(0, 0, 0);
    if (I1 > 0) r += (sumR1 * ATM_BETA_R * phase_r(mu1) + sumM1 * (ATM_BETA_M * phase_m(mu1))) * I1;
    if (I2 > 0) r += (sumR2 * ATM_BETA_R * phase_r(mu2) + sumM2 * (ATM_BETA_M * phase_m(mu2))) * I2;
    *out = r;
}

static v3 sun_dir_for_time(float hours) {
    float a = (hours - 6.0f) / 12.0f * PI;
    float tilt = 22.0f * DEG2RAD;
    return norm(V3(cosf(a), sinf(a) * cosf(tilt), sinf(a) * sinf(tilt)));
}
static v3 moon_dir_for_time(float hours) {
    float a = (hours - 6.0f) / 12.0f * PI + PI + 0.45f;
    float tilt = 30.0f * DEG2RAD;
    return norm(V3(cosf(a) * 0.9f, sinf(a) * cosf(tilt), sinf(a) * sinf(tilt) - 0.25f));
}

static void sky_init() {
    sky_precompute();
    memset(&g_sky, 0, sizeof(g_sky));
    glGenTextures(1, &g_sky.tex);
    glBindTexture(GL_TEXTURE_2D, g_sky.tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, SKY_W, SKY_H, 0, GL_RGBA, GL_FLOAT, 0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    g_sky.sunIntensity = 22.0f;
}

// Recompute `rows` rows of the LUT (time sliced). Call with rows=SKY_H for a full update.
static void sky_update(float hours, float camAlt, float overcast, int rows, float lightPollution) {
    v3 sd = sun_dir_for_time(hours);
    v3 md = moon_dir_for_time(hours);
    g_sky.sunDir = sd;
    g_sky.moonDir = md;
    float I1 = g_sky.sunIntensity;
    float I2 = g_sky.sunIntensity * 0.0035f;
    float h0 = clampf(camAlt, 0, 3000) + 20.0f;
    // approximate multiple scattering with a soft bluish lift from last frame's ambient
    v3 msLift = g_sky.skyAmbient * 0.12f;
    msLift = V3(msLift.x * 0.75f, msLift.y * 0.9f, msLift.z * 1.15f);
    float sunsetF = smoothstepf(0.32f, 0.02f, sd.y) * smoothstepf(-0.14f, -0.01f, sd.y);
    for (int r = 0; r < rows; r++) {
        int j = g_sky.nextRow;
        g_sky.nextRow = (g_sky.nextRow + 1) % SKY_H;
        float v = (j + 0.5f) / SKY_H;
        for (int i = 0; i < SKY_W; i++) {
            float u = (i + 0.5f) / SKY_W;
            v3 d = sky_dir_from_uv(u, v);
            float below = 0;
            if (d.y < 0.0f) { below = -d.y; d.y = -d.y * 0.15f; d = norm(d); }
            v3 c;
            sky_scatter(d, h0, sd, I1, md, I2, &c);
            c += msLift * (0.6f + 0.4f * (1.0f - maxf(d.y, 0.0f)));
            // "belt of Venus": pink glow above the horizon opposite the sun at dusk
            float anti = saturate(-dot(norm(V3(d.x, 0, d.z)), norm(V3(sd.x, 0, sd.z))) * 0.5f + 0.5f);
            float band = expf(-maxf(d.y, 0.0f) * 7.0f) * (1.0f - expf(-maxf(d.y, 0.0f) * 60.0f - 0.2f));
            c += V3(1.0f, 0.45f, 0.62f) * (0.32f * sunsetF * anti * anti * band);
            // tame the saturated yellow haze near the horizon
            float lumc = c.x * 0.2126f + c.y * 0.7152f + c.z * 0.0722f;
            c = lerp(c, V3(lumc, lumc, lumc) * V3(1.0f, 0.97f, 1.05f), 0.18f * expf(-maxf(d.y, 0.0f) * 10.0f));
            // overcast: desaturate and flatten toward grey
            float lum = c.x * 0.2126f + c.y * 0.7152f + c.z * 0.0722f;
            v3 grey = V3(lum, lum * 1.02f, lum * 1.08f) * 0.85f;
            c = lerp(c, grey, overcast * 0.8f) * (1.0f - overcast * 0.45f);
            // city light pollution near the horizon at night
            float lp = lightPollution * expf(-maxf(d.y, 0.0f) * 9.0f);
            c += V3(1.0f, 0.55f, 0.32f) * lp * 0.035f;
            c += V3(0.002f, 0.003f, 0.006f);  // airglow floor
            if (below > 0) c *= 1.0f - minf(below * 1.5f, 0.6f);
            g_sky.lut[j][i][0] = c.x;
            g_sky.lut[j][i][1] = c.y;
            g_sky.lut[j][i][2] = c.z;
            g_sky.lut[j][i][3] = 1.0f;
        }
    }
    // direct light colors
    v3 tr = sky_transmittance(h0, sd.y);
    float sunAbove = smoothstepf(-0.035f, 0.05f, sd.y);
    g_sky.sunVis = sunAbove;
    g_sky.sunColor = tr * (3.1f * sunAbove) * (1.0f - overcast * 0.94f);
    v3 trm = sky_transmittance(h0, md.y);
    float moonAbove = smoothstepf(-0.03f, 0.08f, md.y);
    g_sky.moonVis = moonAbove * (1.0f - g_sky.sunVis);
    g_sky.moonColor = V3(trm.x * 0.6f, trm.y * 0.75f, trm.z * 1.0f) * (0.07f * g_sky.moonVis) * (1.0f - overcast * 0.6f);
    // ambient: cosine weighted average of the upper hemisphere
    v3 amb = V3(0, 0, 0);
    float wsum = 0;
    for (int j = SKY_H / 2; j < SKY_H; j++)
        for (int i = 0; i < SKY_W; i += 2) {
            v3 d = sky_dir_from_uv((i + 0.5f) / SKY_W, (j + 0.5f) / SKY_H);
            float w = maxf(d.y, 0.0f) * cosf(asinf(clampf(d.y, -1, 1)));
            amb += V3(g_sky.lut[j][i][0], g_sky.lut[j][i][1], g_sky.lut[j][i][2]) * w;
            wsum += w;
        }
    amb = amb / maxf(wsum, 1e-6f);
    g_sky.skyAmbient = amb * 1.4f + V3(0.004f, 0.005f, 0.009f) + g_sky.sunColor * 0.055f;
    // sunlight that still reaches the cloud layer (pink/orange clouds after sunset)
    v3 trc = sky_transmittance(1800.0f, sd.y);
    float cloudLit = smoothstepf(-0.09f, 0.02f, sd.y);
    g_sky.cloudSun = trc * (3.1f * cloudLit) * (1.0f - overcast * 0.7f) + g_sky.moonColor * 0.8f;
    v3 groundAlbedo = V3(0.32f, 0.30f, 0.25f);
    g_sky.groundAmbient = (g_sky.sunColor * maxf(sd.y, 0.0f) * 0.25f + g_sky.skyAmbient * 0.5f) * groundAlbedo + V3(0.002f, 0.002f, 0.003f);
    g_sky.night = 1.0f - smoothstepf(-0.12f, 0.06f, sd.y);
}

static void sky_upload() {
    glBindTexture(GL_TEXTURE_2D, g_sky.tex);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, SKY_W, SKY_H, GL_RGBA, GL_FLOAT, g_sky.lut);
}

static v3 sky_sample_cpu(v3 d) {
    float az = atan2f(d.x, -d.z);
    float u = az * (0.5f / PI) + 0.5f;
    float el = asinf(clampf(d.y, -1, 1));
    float v = 0.5f + 0.5f * signf(el) * sqrtf(fabsf(el) / (0.5f * PI));
    int i = clampi((int)(u * SKY_W), 0, SKY_W - 1), j = clampi((int)(v * SKY_H), 0, SKY_H - 1);
    return V3(g_sky.lut[j][i][0], g_sky.lut[j][i][1], g_sky.lut[j][i][2]);
}
