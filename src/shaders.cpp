// =====================================================================
//  NEON PALMS - shaders.cpp
//  All GLSL code. A shared preamble (frame uniforms, sky lookup, fog,
//  shadows, cloud shadows, Gerstner waves) is prepended to every stage.
// =====================================================================

static const char* PREAMBLE = R"GLSL(
layout(std140) uniform Frame {
    mat4 uView;
    mat4 uProj;
    mat4 uViewProj;
    mat4 uInvViewProj;
    mat4 uShadowMat0;
    mat4 uShadowMat1;
    vec4 uCamPos;
    vec4 uSunDir;
    vec4 uSunColor;
    vec4 uMoonDir;
    vec4 uMoonColor;
    vec4 uSkyAmbient;
    vec4 uGroundAmbient;
    vec4 uFogParams;
    vec4 uWind;
    vec4 uScreen;
    vec4 uClouds;
    vec4 uMisc;
    vec4 uMisc2;
    vec4 uCloudSun;
};
#define uTime uCamPos.w
#define uNight uSkyAmbient.w
uniform sampler2D uNoiseTex;
uniform sampler2D uCloudTex;
uniform sampler2DShadow uShadowMap;
uniform sampler2D uSkyLut;
uniform sampler2D uHeightTex;
uniform sampler2D uLightTex;
const float PI = 3.14159265;

vec2 skyUV(vec3 d) {
    float az = atan(d.x, -d.z);
    float u = az * (0.5 / PI) + 0.5;
    float el = asin(clamp(d.y, -1.0, 1.0));
    float v = 0.5 + 0.5 * sign(el) * sqrt(abs(el) / (0.5 * PI));
    return vec2(u, v);
}
vec3 skyRadiance(vec3 d) { return textureLod(uSkyLut, skyUV(d), 0.0).rgb; }

float hash12(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}
float hash13(vec3 p3) {
    p3 = fract(p3 * 0.1031);
    p3 += dot(p3, p3.zyx + 31.32);
    return fract((p3.x + p3.y) * p3.z);
}

float cloudCoverage(vec2 p) {
    vec2 uv = (p + uClouds.zw) / 7000.0;
    float n = texture(uCloudTex, uv).r * 0.62 + texture(uCloudTex, uv * 2.7 + vec2(0.37, 0.71)).g * 0.38;
    float c = uClouds.x;
    return smoothstep(1.0 - c, 1.0 - c + 0.28, n);
}
float cloudShadow(vec3 wp) {
    if (uSunColor.w <= 0.0) return 1.0;
    float base = uMisc2.x + uMisc2.y * 0.5;
    vec2 p = wp.xz + uSunDir.xz / max(uSunDir.y, 0.15) * (base - wp.y);
    return 1.0 - cloudCoverage(p) * uSunColor.w;
}

float shadowPCF(vec3 p, vec2 texel) {
    float s = texture(uShadowMap, vec3(p.xy + vec2(-0.5, -0.5) * texel, p.z));
    s += texture(uShadowMap, vec3(p.xy + vec2(0.5, -0.5) * texel, p.z));
    s += texture(uShadowMap, vec3(p.xy + vec2(-0.5, 0.5) * texel, p.z));
    s += texture(uShadowMap, vec3(p.xy + vec2(0.5, 0.5) * texel, p.z));
    return s * 0.25;
}
float shadowAt(vec3 wp, vec3 n) {
    if (uMisc.z < 0.5 || uSunDir.w <= 0.001) return 1.0;
    float NdotL = clamp(dot(n, uSunDir.xyz), 0.0, 1.0);
    vec3 off = n * (0.06 + 0.12 * (1.0 - NdotL));
    vec2 texel = vec2(1.0 / 4096.0, 1.0 / 2048.0);
    vec3 p0 = (uShadowMat0 * vec4(wp + off, 1.0)).xyz;
    if (p0.x > 0.004 && p0.x < 0.496 && p0.y > 0.008 && p0.y < 0.992 && p0.z < 1.0) {
        return shadowPCF(p0 - vec3(0.0, 0.0, 0.0004), texel);
    }
    vec3 p1 = (uShadowMat1 * vec4(wp + off * 3.0, 1.0)).xyz;
    if (p1.x > 0.504 && p1.x < 0.996 && p1.y > 0.008 && p1.y < 0.992 && p1.z < 1.0) {
        float s = shadowPCF(p1 - vec3(0.0, 0.0, 0.0008), texel);
        vec2 e = min(p1.xy - vec2(0.5, 0.0), vec2(1.0) - p1.xy);
        float edge = clamp(min(e.x, e.y) * 30.0, 0.0, 1.0);
        return mix(1.0, s, edge);
    }
    return 1.0;
}

vec3 applyFog(vec3 col, vec3 wp) {
    vec3 v = wp - uCamPos.xyz;
    float d = length(v);
    vec3 dir = v / max(d, 1e-3);
    float k = uFogParams.y;
    float h0 = max(uCamPos.y, 0.0), h1 = max(wp.y, 0.0);
    float dh = h1 - h0;
    float avgDens = abs(dh) > 0.5 ? (exp(-k * h0) - exp(-k * h1)) / (k * dh) : exp(-k * h0);
    float amount = 1.0 - exp(-uFogParams.x * d * avgDens);
    amount = min(amount, uFogParams.z);
    amount = max(amount, 1.0 - exp(-uFogParams.w * d));
    vec3 fdir = normalize(vec3(dir.x, max(dir.y, 0.0) * 0.6 + 0.09, dir.z));
    vec3 fogCol = skyRadiance(fdir);
    float sunAmt = pow(max(dot(dir, uSunDir.xyz), 0.0), 8.0);
    fogCol += uSunColor.rgb * sunAmt * 0.06;
    fogCol = mix(fogCol, vec3(dot(fogCol, vec3(0.33))) * 1.1, clamp(uFogParams.w * 40.0, 0.0, 0.8));
    return mix(col, fogCol, amount);
}

// hemispherical ambient + sun + moon
vec3 lightDiffuse(vec3 n, float shadow, float ao) {
    float NdotL = max(dot(n, uSunDir.xyz), 0.0);
    vec3 sun = uSunColor.rgb * NdotL * shadow;
    float NdotM = max(dot(n, uMoonDir.xyz), 0.0);
    vec3 moon = uMoonColor.rgb * NdotM * (0.4 + 0.6 * shadow);
    vec3 amb = mix(uGroundAmbient.rgb, uSkyAmbient.rgb, n.y * 0.5 + 0.5) * ao;
    return sun + moon + amb;
}
// street lamps / neon light baked into a world-space light map (night only)
vec3 cityLight(vec3 wp, vec3 n) {
    if (uNight < 0.01) return vec3(0.0);
    vec2 uv = (wp.xz + 2048.0) / 4096.0;
    vec3 l = texture(uLightTex, uv).rgb;
    float ground = textureLod(uHeightTex, (wp.xz + 2050.0) / 4100.0, 0.0).r;
    float hAbove = wp.y - ground;
    float fall = clamp(1.0 - hAbove / 9.0, 0.0, 1.0);
    float facing = 0.35 + 0.65 * clamp(n.y, 0.0, 1.0);
    return l * l * 2.2 * fall * facing * uNight;
}

// ---- Gerstner waves (must match water.cpp) ----
const int NWAVES = 6;
const vec4 WAVES[6] = vec4[6](
    vec4(-0.94, 0.34, 42.0, 0.30),
    vec4(-0.77, -0.64, 23.0, 0.17),
    vec4(-0.99, 0.12, 14.0, 0.10),
    vec4(-0.50, 0.86, 9.0, 0.055),
    vec4(-0.86, -0.50, 5.3, 0.032),
    vec4(0.20, -0.98, 3.1, 0.018));
const float WAVE_Q = 0.42;
// returns displacement; normal written to nrm. ampScale scales all waves.
vec3 gerstner(vec2 xz, float t, float ampScale, out vec3 nrm) {
    vec3 disp = vec3(0.0);
    vec3 nsum = vec3(0.0, 1.0, 0.0);
    for (int i = 0; i < NWAVES; i++) {
        vec2 D = WAVES[i].xy;
        float L = WAVES[i].z;
        float A = WAVES[i].w * ampScale;
        float k = 2.0 * PI / L;
        float w = sqrt(9.81 * k);
        float ph = k * dot(D, xz) - w * t;
        float c = cos(ph), s = sin(ph);
        float qa = WAVE_Q * ampScale / (k * float(NWAVES));
        disp.x += qa * D.x * c;
        disp.z += qa * D.y * c;
        disp.y += A * s;
        nsum.x -= D.x * k * A * c;
        nsum.z -= D.y * k * A * c;
        nsum.y -= qa * k * s;
    }
    nrm = normalize(nsum);
    return disp;
}
float terrainHeightAt(vec2 xz) {
    vec2 uv = (xz + 2050.0) / 4100.0;   // texel centers on heightmap vertices
    return textureLod(uHeightTex, uv, 0.0).r;
}
)GLSL";

// ---------------------------------------------------------------------
//  Terrain
// ---------------------------------------------------------------------
static const char* TERRAIN_VS = R"GLSL(
layout(location=0) in vec3 aPos;
layout(location=1) in vec4 aNormal;
layout(location=2) in vec4 aColor;
layout(location=3) in vec4 aExtra;
out vec3 vWP;
out vec3 vN;
out vec4 vMat;
out vec4 vExtra;
void main() {
    vWP = aPos;
    vN = aNormal.xyz;
    vMat = aColor;
    vExtra = aExtra;
    gl_Position = uViewProj * vec4(aPos, 1.0);
}
)GLSL";

static const char* TERRAIN_FS = R"GLSL(
in vec3 vWP;
in vec3 vN;
in vec4 vMat;
in vec4 vExtra;
out vec4 oColor;
void main() {
    vec3 n = normalize(vN);
    vec2 uv = vWP.xz;
    vec4 nA = texture(uNoiseTex, uv / 61.0);
    vec4 nB = texture(uNoiseTex, uv / 9.7);
    vec4 nC = texture(uNoiseTex, uv / 1.9);
    // bump: perturb the normal with noise, stronger on rock
    float rockW = vMat.b / max(dot(vMat, vec4(1.0)), 0.001);
    vec2 bump = (vec2(nB.r, nB.b) - 0.5) * (0.35 + 0.9 * rockW) + (vec2(nC.g, nC.b) - 0.5) * 0.25;
    n = normalize(n + vec3(bump.x, 0.0, bump.y));
    vec4 m = vMat / max(dot(vMat, vec4(1.0)), 0.001);
    // sand: wet near the waterline
    vec3 sand = vec3(0.86, 0.77, 0.58) * (0.92 + 0.16 * nB.r);
    float wet = smoothstep(1.3, 0.15, vWP.y + (nB.g - 0.5) * 0.4);
    sand = mix(sand, sand * vec3(0.58, 0.56, 0.55), wet);
    vec3 lush = vec3(0.10, 0.19, 0.045);
    vec3 dry = vec3(0.30, 0.28, 0.13);
    float dryness = clamp(vExtra.y + (nA.r - 0.5) * 0.9 + (nB.b - 0.5) * 0.3, 0.0, 1.0);
    vec3 grass = mix(lush, dry, dryness) * (0.72 + 0.5 * nB.g) * (0.85 + 0.3 * nC.g);
    grass = mix(grass, vec3(0.10, 0.17, 0.06), vExtra.z * 0.85);
    float strata = sin(vWP.y * 0.9 + nA.b * 6.0) * 0.5 + 0.5;
    vec3 rock = mix(vec3(0.30, 0.28, 0.26), vec3(0.47, 0.43, 0.38), nA.g * 0.6 + strata * 0.4) * (0.7 + 0.5 * nB.b);
    vec3 urban = vec3(0.47, 0.46, 0.44) * (0.88 + 0.2 * nA.b);
    vec3 albedo = sand * m.x + grass * m.y + rock * m.z + urban * m.w;
    albedo = mix(albedo, vec3(0.20, 0.19, 0.12) * (0.8 + 0.4 * nB.r), vExtra.w);
    albedo *= 0.86 + 0.28 * nC.r;
    float ao = vExtra.x;
    float sh = shadowAt(vWP, n) * cloudShadow(vWP);
    vec3 col = albedo * (lightDiffuse(n, sh, ao) + cityLight(vWP, n));
    // wet roads/grounds after rain: subtle sky reflection
    float wetness = uWind.w * (0.4 + 0.6 * m.w);
    if (wetness > 0.01) {
        vec3 V = normalize(uCamPos.xyz - vWP);
        vec3 R = reflect(-V, n);
        float F = 0.04 + 0.96 * pow(1.0 - max(dot(n, V), 0.0), 5.0);
        col = mix(col, skyRadiance(R) * 0.8, F * wetness * 0.6);
        col *= 1.0 - wetness * 0.25;
    }
    // underwater caustics
    if (vWP.y < 0.0) {
        float d = -vWP.y;
        float c1 = texture(uNoiseTex, uv / 7.0 + vec2(uTime * 0.03, uTime * 0.02)).a;
        float c2 = texture(uNoiseTex, uv / 5.3 - vec2(uTime * 0.025, -uTime * 0.03)).a;
        float caus = pow(1.0 - abs(c1 - c2), 6.0);
        col += uSunColor.rgb * albedo * caus * 0.5 * exp(-d * 0.3) * sh;
        col *= mix(vec3(1.0), vec3(0.35, 0.75, 0.8), clamp(d * 0.25, 0.0, 1.0));
    }
    oColor = vec4(applyFog(col, vWP), 1.0);
}
)GLSL";

// ---------------------------------------------------------------------
//  Roads
// ---------------------------------------------------------------------
static const char* ROAD_VS = R"GLSL(
layout(location=0) in vec3 aPos;
layout(location=1) in vec2 aUV;
layout(location=2) in vec4 aInfo;
out vec3 vWP;
out vec2 vUV;
out vec4 vInfo;
void main() {
    vWP = aPos;
    vUV = aUV;
    vInfo = aInfo;
    gl_Position = uViewProj * vec4(aPos, 1.0);
}
)GLSL";

static const char* ROAD_FS = R"GLSL(
in vec3 vWP;
in vec2 vUV;
in vec4 vInfo;   // x = half width (m/32), y = lanes per dir (/8), z = type (/255), w = flags (/255)
out vec4 oColor;
void main() {
    float halfW = vInfo.x * 32.0;
    float lanes = floor(vInfo.y * 8.0 + 0.5);
    int type = int(vInfo.z * 255.0 + 0.5);
    int flags = int(vInfo.w * 255.0 + 0.5);
    float u = vUV.x;     // meters from centerline
    float v = vUV.y;     // meters along
    vec4 nA = texture(uNoiseTex, vWP.xz / 23.0);
    vec4 nB = texture(uNoiseTex, vWP.xz / 3.1);
    vec3 asphalt = vec3(0.17, 0.17, 0.18) * (0.85 + 0.25 * nA.r) * (0.9 + 0.2 * nB.g);
    if (type == 3) asphalt = vec3(0.24, 0.24, 0.25) * (0.85 + 0.25 * nA.r);   // runway concrete
    vec3 col = asphalt;
    float au = abs(u);
    float line = 0.0;
    vec3 lineCol = vec3(0.92, 0.92, 0.88);
    float w = 0.12;
    if ((flags & 1) == 0) {  // markings enabled
        if (type == 3) {
            // runway: center dashes + edge lines + threshold bars
            line = max(line, step(au, 0.45) * step(fract(v / 60.0), 0.5));
            line = max(line, step(abs(au - (halfW - 1.5)), 0.4));
        } else {
            // center line(s)
            if (lanes >= 1.0) {
                float dbl = step(abs(au - 0.18), w);
                lineCol = mix(lineCol, vec3(0.95, 0.72, 0.15), step(au, 0.4));
                line = max(line, dbl);
            }
            // lane separators (dashed)
            for (int i = 1; i < 4; i++) {
                if (float(i) >= lanes) break;
                float lu = float(i) * 3.5;
                line = max(line, step(abs(au - lu), w) * step(fract(v / 9.0), 0.45));
            }
            // edge lines
            line = max(line, step(abs(au - (halfW - 0.45)), w));
        }
    }
    // crosswalk / intersection zebra (flag 2): stripes across u
    if ((flags & 2) != 0) {
        float stripe = step(fract(u / 1.2), 0.5);
        line = max(line, stripe * step(abs(v), 2.0));
    }
    line *= 0.75 + 0.25 * nB.r;
    col = mix(col, lineCol * (0.8 + 0.2 * nA.g), line);
    vec3 n = vec3(0.0, 1.0, 0.0);
    float sh = shadowAt(vWP, n) * cloudShadow(vWP);
    vec3 lit = col * (lightDiffuse(n, sh, 1.0) + cityLight(vWP, n));
    // wet asphalt reflections
    vec3 V = normalize(uCamPos.xyz - vWP);
    float wet = clamp(uWind.w * 1.2, 0.0, 1.0) * (0.7 + 0.3 * nA.g);
    vec3 R = reflect(-V, normalize(n + vec3(nB.r - 0.5, 0.0, nB.g - 0.5) * 0.08 * (1.0 - wet)));
    float F = 0.04 + 0.96 * pow(1.0 - max(dot(n, V), 0.0), 5.0);
    lit = mix(lit, skyRadiance(R), F * (0.15 + 0.75 * wet));
    float spec = pow(max(dot(R, uSunDir.xyz), 0.0), 60.0 + 400.0 * wet) * (0.2 + 2.0 * wet);
    lit += uSunColor.rgb * spec * sh;
    // wet streets mirror the street lamps and neon (glossy smear of the city light map)
    if (wet > 0.05 && uNight > 0.01) {
        vec3 rd = normalize(vec3(R.x, 0.0, R.z) + vec3(1e-4));
        vec3 cl = cityLight(vWP + rd * 2.0, vec3(0.0, 1.0, 0.0)) * 0.5 + cityLight(vWP + rd * 5.0, vec3(0.0, 1.0, 0.0)) * 0.3 + cityLight(vWP + rd * 9.0, vec3(0.0, 1.0, 0.0)) * 0.2;
        lit += cl * wet * (0.2 + 1.3 * F) * (0.6 + 0.8 * nB.g);
    }
    oColor = vec4(applyFog(lit, vWP), 1.0);
}
)GLSL";

// ---------------------------------------------------------------------
//  Generic lit objects (instanced): buildings, props, vehicles, people
// ---------------------------------------------------------------------
static const char* OBJECT_VS = R"GLSL(
layout(location=0) in vec3 aPos;
layout(location=1) in vec3 aNormal;
layout(location=2) in vec4 aColor;
layout(location=3) in vec2 aUV;
layout(location=4) in vec4 iRow0;
layout(location=5) in vec4 iRow1;
layout(location=6) in vec4 iRow2;
layout(location=7) in vec4 iTint;
layout(location=8) in vec4 iParams;
#ifdef SHADOW_PASS
uniform mat4 uShadowVP;
#else
out vec3 vWP;
out vec3 vN;
out vec3 vLocal;
out vec3 vLocalN;
out vec3 vScale;
out vec4 vColor;
out vec2 vUV;
out vec4 vParams;
flat out int vMat;
#endif
void main() {
    mat4 M = transpose(mat4(iRow0, iRow1, iRow2, vec4(0.0, 0.0, 0.0, 1.0)));
    float matV = floor(aColor.a * 255.0 + 0.5);
    int mat = iParams.x > 0.5 ? int(iParams.x + 0.5) : int(matV);
    vec3 p = aPos;
    vec4 wp = M * vec4(p, 1.0);
    if (mat == 3 || mat == 16) {
        // wind sway for foliage, stronger higher up
        float h = max(aPos.y, 0.0);
        float phase = dot(wp.xz, vec2(0.11, 0.07)) + iParams.z * 6.28;
        float str = uWind.z * (0.03 + 0.02 * float(mat == 16)) * h;
        wp.x += sin(uTime * 1.3 + phase) * str * uWind.x + sin(uTime * 2.7 + phase * 1.7) * str * 0.3;
        wp.z += sin(uTime * 1.3 + phase) * str * uWind.y + cos(uTime * 2.3 + phase) * str * 0.3;
    }
#ifdef SHADOW_PASS
    gl_Position = uShadowVP * wp;
#else
    vec3 c0 = vec3(iRow0.x, iRow1.x, iRow2.x);
    vec3 c1 = vec3(iRow0.y, iRow1.y, iRow2.y);
    vec3 c2 = vec3(iRow0.z, iRow1.z, iRow2.z);
    vec3 s2 = vec3(dot(c0, c0), dot(c1, c1), dot(c2, c2));
    vec3 scale = sqrt(s2);
    vN = normalize(mat3(M) * (aNormal / max(s2, vec3(1e-8))));
    vLocal = aPos * scale;
    vLocalN = aNormal;
    vScale = scale;
    vWP = wp.xyz;
    // vehicles (flag 64): only the paintwork takes the body colour, not glass, lights or trim
    bool paintOnly = (int(iParams.w + 0.5) & 64) != 0;
    vec3 tint = (paintOnly && int(matV) != 5) ? vec3(1.0) : iTint.rgb;
    vColor = vec4(aColor.rgb * tint, iTint.a);
    vUV = aUV;
    vParams = iParams;
    vMat = mat;
    gl_Position = uViewProj * wp;
#endif
}
)GLSL";

static const char* SHADOW_FS = R"GLSL(
out vec4 oColor;
void main() { oColor = vec4(1.0); }
)GLSL";

static const char* OBJECT_FS = R"GLSL(
in vec3 vWP;
in vec3 vN;
in vec3 vLocal;
in vec3 vLocalN;
in vec3 vScale;
in vec4 vColor;
in vec2 vUV;
in vec4 vParams;
flat in int vMat;
out vec4 oColor;

vec3 reflectSky(vec3 n, vec3 V) {
    vec3 R = reflect(-V, n);
    if (R.y < 0.0) {
        vec3 g = mix(uGroundAmbient.rgb * 0.9, skyRadiance(vec3(R.x, 0.02, R.z)) * 0.6, exp(R.y * 6.0));
        return g;
    }
    return skyRadiance(R);
}

float pulseInt(float x, float a, float b) {
    float fl = floor(x);
    return fl * (b - a) + clamp(x - fl, a, b) - a;
}
float filteredPulse(float x, float a, float b, float w) {
    w = max(w, 1e-4);
    return (pulseInt(x + 0.5 * w, a, b) - pulseInt(x - 0.5 * w, a, b)) / w;
}

// procedural building facade
vec3 facade(vec3 base, vec3 n, inout float specStr, inout float refl, inout vec3 emissive) {
    int style = int(vParams.y + 0.5);
    float seed = vParams.z;
    vec3 ln = vLocalN;
    if (ln.y > 0.5) {
        vec4 nz = texture(uNoiseTex, vWP.xz / 4.0);
        return vec3(0.30, 0.29, 0.28) * (0.8 + 0.3 * nz.r);
    }
    if (ln.y < -0.5) return base * 0.5;
    float faceW = abs(ln.x) > 0.5 ? vScale.z : vScale.x;
    float u = (abs(ln.x) > 0.5 ? vLocal.z : vLocal.x) + faceW * 0.5;
    float floorH = 3.6, winW = 3.2;
    vec2 winMin = vec2(0.18, 0.28), winMax = vec2(0.82, 0.86);
    float var = fract(seed * 13.7);
    if (style == 0) { winW = 2.6 + var * 1.6; winMin = vec2(0.12 + var * 0.1, 0.25); winMax = vec2(0.88 - var * 0.1, 0.9); }
    else if (style == 1) { floorH = 3.8; winW = 1.5; winMin = vec2(0.04, 0.06); winMax = vec2(0.96, 0.94); }
    else if (style == 2) { floorH = 3.3; winW = 2.4; winMin = vec2(0.2, 0.3); winMax = vec2(0.8, 0.8); }
    else if (style == 3) { floorH = 3.0; winW = 3.0; winMin = vec2(0.3, 0.3); winMax = vec2(0.7, 0.8); }
    else if (style == 4) { floorH = 3.0; winW = 4.0; winMin = vec2(0.32, 0.32); winMax = vec2(0.68, 0.78); }
    else if (style == 5) { floorH = 6.0; winW = 9.0; winMin = vec2(0.42, 0.62); winMax = vec2(0.58, 0.82); }
    else if (style == 6) { return base * (0.85 + 0.15 * texture(uNoiseTex, vWP.xz / 7.0 + vWP.y / 9.0).r); }
    winW = faceW / max(1.0, floor(faceW / winW + 0.5));
    floorH = vScale.y / max(1.0, floor(vScale.y / floorH + 0.5));
    float yLocal = vLocal.y;
    vec2 cell = vec2(u / winW, yLocal / floorH);
    vec2 ci = floor(cell);
    vec2 cf = fract(cell);
    float h = hash13(vec3(ci, seed * 97.0 + float(style)));
    bool groundFloor = yLocal < floorH;
    vec2 wmin = winMin, wmax = winMax;
    if (groundFloor && style != 4 && style != 5) { wmin = vec2(0.08, 0.05); wmax = vec2(0.92, 0.85); }
    // anti-aliased window mask: analytically box-filtered pulse trains
    vec2 fw = fwidth(cell) * 1.25;
    float aa = smoothstep(0.25, 0.8, max(fw.x, fw.y));
    float win = filteredPulse(cell.x, wmin.x, wmax.x, fw.x) * filteredPulse(cell.y, wmin.y, wmax.y, fw.y);
    vec3 wall = base;
    if (style == 2) {
        float band = step(0.9, fract(yLocal / floorH));
        wall = mix(base, vec3(1.0), band * 0.6 * (1.0 - aa));
    }
    if (style == 5) wall *= 0.85 + 0.15 * step(0.5, fract(u / 0.8)) * (1.0 - aa);
    float dirt = texture(uNoiseTex, vec2(u, yLocal) / 13.0 + seed).r;
    wall *= 0.85 + 0.25 * dirt;
    vec3 glass = vec3(0.10, 0.13, 0.17);
    if (style == 1) glass = mix(vec3(0.09, 0.18, 0.24), vec3(0.16, 0.23, 0.20), var);
    glass *= 0.8 + 0.4 * hash12(ci + 7.0) * (1.0 - aa);
    // night lights: a minority of windows, warm/cool mix
    float litProb = 0.10 + 0.16 * uNight * (0.6 + 0.4 * var);
    float lit = mix(step(h, litProb), litProb, aa);
    if (groundFloor && style != 5) lit = mix(step(h, 0.5), 0.5, aa);
    vec3 lampCol = mix(vec3(1.0, 0.68, 0.38), vec3(0.7, 0.8, 1.0), step(0.65, fract(h * 13.1)));
    if (groundFloor) lampCol = mix(vec3(1.0, 0.62, 0.32), vec3(1.0, 0.4, 0.75), step(0.7, fract(h * 7.7))) * 0.6;
    float interior = 0.45 + 0.55 * hash12(ci * 1.37 + 3.1);
    // interior gradient: brighter near the top of the window
    interior *= mix(0.7, 1.15, smoothstep(wmin.y, wmax.y, cf.y)) * (1.0 - aa * 0.3);
    emissive += lampCol * lit * interior * uNight * 0.95 * win;
    specStr = mix(specStr, 1.0, win);
    refl = mix(0.0, style == 1 ? 0.55 : 0.32, win);
    return mix(wall, glass, win);
}

void main() {
    int mat = vMat;
    vec3 n = normalize(vN);
    if (!gl_FrontFacing) n = -n;
    vec3 V = normalize(uCamPos.xyz - vWP);
    vec3 base = vColor.rgb;
    float specStr = 0.08, gloss = 24.0, refl = 0.0, ao = 1.0;
    vec3 emissive = vec3(0.0);
    float flags = vParams.w;
    if (mat == 1) {
        base = facade(base, n, specStr, refl, emissive);
        gloss = 120.0;
    } else if (mat == 2) {
        base = base * 0.25;
        specStr = 1.0; gloss = 200.0; refl = 0.6;
    } else if (mat == 3 || mat == 16) {
        float nz = texture(uNoiseTex, vWP.xz / 3.0 + vWP.y / 5.0).r;
        base *= 0.75 + 0.5 * nz;
        // translucency when backlit
        float back = pow(max(dot(-V, uSunDir.xyz), 0.0), 3.0);
        emissive += base * uSunColor.rgb * back * 0.35;
        specStr = 0.05;
    } else if (mat == 4) {
        emissive += base * max(vParams.w, 1.0) * 2.0;
    } else if (mat == 5 || mat == 27) {
        specStr = 0.9; gloss = 90.0; refl = 0.18;
    } else if (mat == 6) {
        vec2 t = fract(vWP.xz / 1.5);
        float grout = step(0.95, max(t.x, t.y));
        vec4 nz = texture(uNoiseTex, vWP.xz / 5.0);
        base *= (0.85 + 0.25 * nz.r) * (1.0 - grout * 0.25);
        specStr = 0.05;
    } else if (mat == 7) {
        float w = sin(vWP.x * 1.3 + uTime * 2.0) * sin(vWP.z * 1.1 + uTime * 1.6);
        base = vec3(0.12, 0.55, 0.75) + w * 0.04;
        specStr = 1.0; gloss = 300.0; refl = 0.3;
        emissive += vec3(0.05, 0.25, 0.35) * uNight;
    } else if (mat == 8) {
        specStr = 0.6; gloss = 60.0; refl = 0.15;
    } else if (mat == 9) {
        float g = texture(uNoiseTex, vec2(vLocal.x * 0.1, vLocal.y * 2.0 + vLocal.z * 0.1)).r;
        base *= 0.8 + 0.35 * g;
    } else if (mat == 10) {
        base = vec3(0.04); specStr = 0.1;
    } else if (mat == 12) {
        float pulse = 0.85 + 0.15 * sin(uTime * 3.0 + vParams.z * 10.0);
        emissive += base * (0.12 + 1.9 * uNight) * pulse;
    } else if (mat == 15) {
        emissive += base * uNight * 3.0;
    } else if (mat == 19) {
        int f = int(flags + 0.5);
        float on = ((f & 2) != 0) ? 2.6 : (((f & 1) != 0) ? 0.8 : 0.0);
        emissive += base * on;
    } else if (mat == 20) {
        int f = int(flags + 0.5);
        emissive += base * (((f & 1) != 0) ? 3.0 : 0.0);
        specStr = 1.0; gloss = 200.0;
    } else if (mat == 21 || mat == 22) {
        int f = int(flags + 0.5);
        float ph = fract(uTime * 2.2);
        float on = ((f & 4) != 0) ? ((mat == 21) == (ph < 0.5) ? 4.0 : 0.15) : 0.1;
        emissive += base * on;
    } else if (mat == 25 || mat == 26) {
        // turn indicators
        int f = int(flags + 0.5);
        bool want = (mat == 25) ? ((f & 8) != 0) : ((f & 16) != 0);
        if ((f & 32) != 0) want = true;
        float on = (want && fract(uTime * 1.4 + vParams.z) < 0.5) ? 3.2 : 0.0;
        emissive += base * on;
        base *= 0.55;
    } else if (mat == 24) {
        // traffic light bulb: vertex color encodes the bulb, params.y = axis, params.z = phase
        float t = mod(uTime + vParams.z, 26.0);
        int st;
        if (vParams.y < 0.5) st = t < 10.0 ? 2 : (t < 13.0 ? 1 : 0);
        else st = t < 13.0 ? 0 : (t < 23.0 ? 2 : 1);
        int bulb = (base.g > 0.5 && base.r > 0.5) ? 1 : (base.g > 0.5 ? 2 : 0);
        emissive += base * (bulb == st ? 4.0 : 0.0);
        base *= 0.12;
    } else if (mat == 14) {
        vec4 nz = texture(uNoiseTex, vWP.xz / 2.0 + vWP.y);
        base *= 0.85 + 0.2 * nz.r;
        float tiles = step(0.88, fract(vLocal.y * 3.0 + vLocal.x * 0.0));
        base *= 1.0 - tiles * 0.2;
    }
    float sh = shadowAt(vWP, n) * cloudShadow(vWP);
    vec3 col = base * (lightDiffuse(n, sh, ao) + cityLight(vWP, n));
    if (specStr > 0.0) {
        vec3 H = normalize(uSunDir.xyz + V);
        float spec = pow(max(dot(n, H), 0.0), gloss) * specStr * (gloss + 8.0) / 40.0;
        col += uSunColor.rgb * spec * sh * step(0.0, dot(n, uSunDir.xyz));
    }
    if (refl > 0.0) {
        float F = refl * (1.0 + 1.6 * pow(1.0 - max(dot(n, V), 0.0), 5.0));
        col = mix(col, reflectSky(n, V) * (0.35 + 0.65 * sh), clamp(F, 0.0, 0.9));
    }
    col += emissive;
    oColor = vec4(applyFog(col, vWP), 1.0);
}
)GLSL";

// ---------------------------------------------------------------------
//  Sky (fullscreen at far plane)
// ---------------------------------------------------------------------
static const char* FULLSCREEN_VS = R"GLSL(
out vec2 vUV;
void main() {
    vec2 p = vec2((gl_VertexID == 1) ? 3.0 : -1.0, (gl_VertexID == 2) ? 3.0 : -1.0);
    vUV = p * 0.5 + 0.5;
    gl_Position = vec4(p, 1.0, 1.0);
}
)GLSL";

static const char* SKY_FS = R"GLSL(
in vec2 vUV;
out vec4 oColor;
void main() {
    vec4 ndc = vec4(vUV * 2.0 - 1.0, 1.0, 1.0);
    vec4 wp = uInvViewProj * ndc;
    vec3 dir = normalize(wp.xyz / wp.w - uCamPos.xyz);
    vec3 col = skyRadiance(dir);
    if (dir.y < 0.0) {
        // far ocean beyond the water mesh: shade like water and fog it the same way
        vec3 refl = skyRadiance(vec3(dir.x, -dir.y, dir.z));
        float F = 0.02 + 0.98 * pow(1.0 - min(-dir.y, 1.0), 5.0);
        vec3 ocean = mix(vec3(0.004, 0.035, 0.065) * (uSkyAmbient.rgb * 0.9 + uSunColor.rgb * 0.1), refl, min(F, 0.9));
        float t = min(max(uCamPos.y, 1.0) / max(-dir.y, 1e-4), 200000.0);
        col = applyFog(ocean, uCamPos.xyz + dir * t);
    }
    // sun disk
    float cs = dot(dir, uSunDir.xyz);
    float sunDisk = smoothstep(0.99985, 0.99993, cs);
    col += uSunColor.rgb * sunDisk * 60.0 * smoothstep(-0.02, 0.02, dir.y);
    col += uSunColor.rgb * pow(max(cs, 0.0), 900.0) * 3.0;
    // moon
    float cm = dot(dir, uMoonDir.xyz);
    float moonDisk = smoothstep(0.99955, 0.99965, cm);
    vec3 mcol = vec3(0.9, 0.92, 1.0) * (0.75 + 0.25 * texture(uNoiseTex, dir.xz * 60.0).r);
    col += mcol * moonDisk * 2.5 * uMoonDir.w;
    col += vec3(0.5, 0.6, 0.8) * pow(max(cm, 0.0), 300.0) * 0.12 * uMoonDir.w;
    // stars
    if (uNight > 0.01 && dir.y > 0.0) {
        vec3 sd = dir * 300.0;
        vec3 cell = floor(sd);
        float h = hash13(cell);
        if (h > 0.9965) {
            vec3 sp = cell + 0.5 + (vec3(hash13(cell + 1.3), hash13(cell + 2.7), hash13(cell + 4.1)) - 0.5) * 0.6;
            float d = length(sd - sp);
            float tw = 0.6 + 0.4 * sin(uTime * (2.0 + h * 50.0) + h * 100.0);
            float star = smoothstep(0.35, 0.0, d) * tw * (h - 0.9965) * 400.0;
            vec3 sc = mix(vec3(1.0, 0.85, 0.7), vec3(0.75, 0.85, 1.0), fract(h * 37.0));
            col += sc * star * uNight * smoothstep(0.0, 0.15, dir.y) * (1.0 - uClouds.x * 0.7);
        }
    }
    // lightning flash
    col += vec3(0.7, 0.75, 1.0) * uMisc.y * 2.0;
    oColor = vec4(col, 1.0);
}
)GLSL";

// ---------------------------------------------------------------------
//  Water
// ---------------------------------------------------------------------
static const char* WATER_VS = R"GLSL(
layout(location=0) in vec3 aPos;
uniform vec3 uGridOrigin;
uniform float uWaveScale;
out vec3 vWP;
out vec3 vN;
out float vCrest;
out float vDepth;
void main() {
    vec2 xz = aPos.xz + uGridOrigin.xz;
    float dist = length(xz - uCamPos.xz);
    float th = terrainHeightAt(xz);
    float depth = max(-th, 0.0);
    float amp = uWaveScale * mix(0.35, 1.0, smoothstep(0.0, 6.0, depth)) * (1.0 - smoothstep(600.0, 2500.0, dist));
    vec3 nrm;
    vec3 d = gerstner(xz, uTime, amp, nrm);
    vec3 wp = vec3(xz.x, 0.0, xz.y) + d;
    vWP = wp;
    vN = nrm;
    vCrest = d.y / max(amp * 0.7, 0.05);
    vDepth = wp.y - th;
    gl_Position = uViewProj * vec4(wp, 1.0);
}
)GLSL";

static const char* WATER_FS = R"GLSL(
in vec3 vWP;
in vec3 vN;
in float vCrest;
in float vDepth;
out vec4 oColor;
void main() {
    float th = terrainHeightAt(vWP.xz);
    float depth = vWP.y - th;
    if (depth < -0.05) discard;
    vec3 V = normalize(uCamPos.xyz - vWP);
    float dist = length(uCamPos.xyz - vWP);
    // detail normals
    vec2 uv1 = vWP.xz / 9.0 + vec2(uTime * 0.021, uTime * 0.013);
    vec2 uv2 = vWP.xz / 4.3 + vec2(-uTime * 0.017, uTime * 0.026);
    vec2 d1 = texture(uNoiseTex, uv1).rg * 2.0 - 1.0;
    vec2 d2 = texture(uNoiseTex, uv2).ba * 2.0 - 1.0;
    float detailFade = exp(-dist * 0.004);
    vec3 n = normalize(vN + vec3(d1.x + d2.x, 0.0, d1.y + d2.y) * (0.10 + 0.12 * detailFade) * (0.6 + uWind.z * 0.4));
    if (dot(n, V) < 0.02) n = normalize(n + V * (0.02 - dot(n, V)));
    vec3 deep = vec3(0.004, 0.035, 0.065);
    vec3 shallow = vec3(0.03, 0.36, 0.38);
    float dd = 1.0 - exp(-max(depth, 0.0) * 0.18);
    vec3 waterCol = mix(shallow, deep, dd);
    float sh = shadowAt(vWP, vec3(0.0, 1.0, 0.0)) * cloudShadow(vWP);
    vec3 lightAmt = uSkyAmbient.rgb * 0.9 + uSunColor.rgb * max(uSunDir.y, 0.0) * 0.32 * sh + uMoonColor.rgb * 0.3;
    vec3 body = waterCol * lightAmt;
    // subsurface glow on wave crests facing the sun
    float sss = pow(max(dot(V, -uSunDir.xyz) * 0.5 + 0.5, 0.0), 4.0) * max(vCrest, 0.0);
    body += vec3(0.05, 0.35, 0.3) * uSunColor.rgb * sss * 0.25 * (1.0 - dd * 0.6);
    vec3 R = reflect(-V, n);
    R.y = abs(R.y) + 0.01;
    vec3 refl = skyRadiance(normalize(R));
    float NdotV = max(dot(n, V), 0.0);
    float F = 0.02 + 0.98 * pow(1.0 - NdotV, 5.0);
    F = min(F, 0.9);
    vec3 col = mix(body, refl, F);
    // sun glints
    float sunSpec = pow(max(dot(R, uSunDir.xyz), 0.0), 900.0) * 70.0 + pow(max(dot(R, uSunDir.xyz), 0.0), 90.0) * 0.6;
    col += uSunColor.rgb * sunSpec * sh;
    float moonSpec = pow(max(dot(R, uMoonDir.xyz), 0.0), 300.0) * 6.0;
    col += uMoonColor.rgb * moonSpec;
    // foam: shore + crests
    float fn = texture(uNoiseTex, vWP.xz / 3.7 + vec2(uTime * 0.05, 0.0)).r;
    float fn2 = texture(uNoiseTex, vWP.xz / 1.3 - vec2(0.0, uTime * 0.07)).g;
    float shoreFoam = smoothstep(1.4, 0.0, depth) * smoothstep(0.25, 0.65, fn * 0.6 + fn2 * 0.4 + 0.25 * sin(depth * 7.0 - uTime * 2.2));
    shoreFoam += smoothstep(0.25, 0.0, depth) * 0.6;
    float crestFoam = smoothstep(0.55, 1.0, vCrest) * smoothstep(0.45, 0.75, fn2) * (0.3 + 0.5 * uWind.z);
    float foam = clamp(shoreFoam + crestFoam, 0.0, 1.0);
    vec3 foamCol = vec3(0.95) * (uSkyAmbient.rgb * 1.2 + uSunColor.rgb * max(uSunDir.y, 0.0) * 0.5 * sh + uMoonColor.rgb);
    col = mix(col, foamCol, foam * 0.85);
    float alpha = clamp(depth * 0.7 + 0.15, 0.0, 1.0);
    alpha = max(alpha, F);
    alpha = max(alpha, foam);
    col = applyFog(col, vWP);
    oColor = vec4(col, alpha);
}
)GLSL";

// ---------------------------------------------------------------------
//  Clouds (fullscreen, composited over the scene using scene depth)
// ---------------------------------------------------------------------
static const char* CLOUDS_FS = R"GLSL(
in vec2 vUV;
uniform sampler2D uTex0;  // scene depth
out vec4 oColor;
float layerDensity(vec2 p, float layer) {
    float c = cloudCoverage(p + vec2(layer * 37.0, layer * 19.0));
    float core = 1.0 - abs(layer - 0.5) * 2.0;
    return clamp(c * (0.55 + 0.6 * core) - (1.0 - core) * 0.1, 0.0, 1.0);
}
void main() {
    float depth = texture(uTex0, vUV).r;
    vec4 ndc = vec4(vUV * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
    vec4 wp4 = uInvViewProj * ndc;
    vec3 wp = wp4.xyz / wp4.w;
    vec3 ro = uCamPos.xyz;
    vec3 rd = normalize(wp - ro);
    float maxT = depth >= 0.99999 ? 1e7 : length(wp - ro);
    float base = uMisc2.x, thick = uMisc2.y;
    const int N = 6;
    vec4 acc = vec4(0.0);
    bool below = ro.y < base + thick * 0.5;
    float jitter = hash12(gl_FragCoord.xy + fract(uTime) * 61.0);
    for (int k = 0; k < N; k++) {
        int i = below ? k : (N - 1 - k);
        float layer = (float(i) + 0.5) / float(N);
        float h = base + thick * layer;
        if (abs(rd.y) < 1e-4) continue;
        float t = (h - ro.y) / rd.y;
        if (t <= 0.0 || t > maxT) continue;
        vec2 p = ro.xz + rd.xz * t;
        float dens = layerDensity(p, layer);
        if (dens <= 0.001) continue;
        vec2 toSun = uSunDir.xz / max(uSunDir.y, 0.2);
        float dl = layerDensity(p + toSun * thick * (1.0 - layer) * 0.8, min(layer + 0.25, 1.0));
        float lightT = exp(-dl * 2.2);
        float sunVis = 1.0;
        vec3 sunLit = uCloudSun.rgb * (0.25 + 0.75 * lightT) * (0.45 + 0.55 * layer) * 0.32;
        float fwd = pow(max(dot(rd, uSunDir.xyz), 0.0), 8.0);
        sunLit *= 1.0 + fwd * 2.5;
        vec3 ambient = uSkyAmbient.rgb * (0.55 + 0.6 * layer) + uMoonColor.rgb * 0.6;
        vec3 c = (sunLit * sunVis + ambient) * (1.0 - uClouds.y * 0.65);
        c += vec3(0.75, 0.8, 1.0) * uMisc.y * 3.0;
        // aerial perspective
        float fogT = 1.0 - exp(-t * 0.000045);
        vec3 haze = skyRadiance(normalize(vec3(rd.x, max(rd.y, 0.0) + 0.05, rd.z)));
        c = mix(c, haze, fogT * 0.85);
        float a = dens * 0.62 * (1.0 - fogT * 0.6);
        // fade layers at grazing angles far away
        a *= smoothstep(0.0, 0.04, abs(rd.y)) * (1.0 - smoothstep(18000.0, 40000.0, t));
        acc.rgb += (1.0 - acc.a) * c * a;
        acc.a += (1.0 - acc.a) * a;
    }
    oColor = acc;
}
)GLSL";

// ---------------------------------------------------------------------
//  Particles / glow sprites (camera facing billboards)
// ---------------------------------------------------------------------
static const char* SPRITE_VS = R"GLSL(
layout(location=0) in vec3 aPos;      // quad corner (-1..1)
layout(location=4) in vec4 iPosSize;  // xyz, size
layout(location=7) in vec4 iColor;
layout(location=8) in vec4 iParams;   // x rotation, y type, z stretch, w unused
out vec2 vQ;
out vec4 vColor;
out vec4 vParams;
out vec3 vWP;
void main() {
    vec3 right = vec3(uView[0][0], uView[1][0], uView[2][0]);
    vec3 up = vec3(uView[0][1], uView[1][1], uView[2][1]);
    float r = iParams.x;
    vec2 q = aPos.xy;
    vec2 rq = vec2(q.x * cos(r) - q.y * sin(r), q.x * sin(r) + q.y * cos(r));
    vec3 wp = iPosSize.xyz + (right * rq.x + up * rq.y * (1.0 + iParams.z)) * iPosSize.w;
    vQ = q;
    vColor = iColor;
    vParams = iParams;
    vWP = wp;
    gl_Position = uViewProj * vec4(wp, 1.0);
}
)GLSL";

static const char* SPRITE_FS = R"GLSL(
in vec2 vQ;
in vec4 vColor;
in vec4 vParams;
in vec3 vWP;
out vec4 oColor;
void main() {
    float r = length(vQ);
    if (r > 1.0) discard;
    int type = int(vParams.y + 0.5);
    if (type == 0) {
        // smoke / dust (alpha, lit)
        float n = texture(uNoiseTex, vQ * 0.35 + vParams.x * 0.1).r;
        float a = smoothstep(1.0, 0.2, r) * (0.6 + 0.6 * n) * vColor.a;
        vec3 light = uSkyAmbient.rgb * 1.1 + uSunColor.rgb * 0.35 * max(uSunDir.y, 0.0) + uMoonColor.rgb;
        vec3 col = applyFog(vColor.rgb * light, vWP);
        oColor = vec4(col * a, a);
    } else if (type == 1) {
        // fire / glow (additive)
        float a = pow(smoothstep(1.0, 0.0, r), 1.6) * vColor.a;
        oColor = vec4(vColor.rgb * a, 0.0);
    } else if (type == 2) {
        // light flare (additive, sharp core)
        float core = exp(-r * r * 18.0);
        float halo = exp(-r * 3.5) * 0.25;
        float a = (core + halo) * vColor.a * smoothstep(1.0, 0.85, r);
        oColor = vec4(vColor.rgb * a, 0.0);
    } else {
        // water spray (alpha, bright)
        float a = smoothstep(1.0, 0.3, r) * vColor.a;
        vec3 light = uSkyAmbient.rgb * 1.3 + uSunColor.rgb * 0.5 * max(uSunDir.y, 0.0);
        oColor = vec4(vColor.rgb * light * a, a);
    }
}
)GLSL";

// ---------------------------------------------------------------------
//  Post processing
// ---------------------------------------------------------------------
static const char* POST_VS = R"GLSL(
out vec2 vUV;
void main() {
    vec2 p = vec2((gl_VertexID == 1) ? 3.0 : -1.0, (gl_VertexID == 2) ? 3.0 : -1.0);
    vUV = p * 0.5 + 0.5;
    gl_Position = vec4(p, 0.0, 1.0);
}
)GLSL";

static const char* BLOOM_DOWN_FS = R"GLSL(
in vec2 vUV;
uniform sampler2D uTex0;
uniform vec2 uTexel;
uniform float uPrefilter;
out vec4 oColor;
vec3 fetch(vec2 uv) { return texture(uTex0, uv).rgb; }
void main() {
    vec2 t = uTexel;
    vec3 a = fetch(vUV + t * vec2(-1.0, -1.0));
    vec3 b = fetch(vUV + t * vec2(1.0, -1.0));
    vec3 c = fetch(vUV + t * vec2(-1.0, 1.0));
    vec3 d = fetch(vUV + t * vec2(1.0, 1.0));
    vec3 e = fetch(vUV);
    vec3 col = (a + b + c + d) * 0.125 + e * 0.5;
    if (uPrefilter > 0.5) {
        col = min(col, vec3(60.0));
        float br = max(col.r, max(col.g, col.b));
        float knee = 0.6;
        float thr = 1.1;
        float soft = clamp(br - thr + knee, 0.0, 2.0 * knee);
        soft = soft * soft / (4.0 * knee + 1e-4);
        float contrib = max(soft, br - thr) / max(br, 1e-4);
        col *= contrib;
    }
    oColor = vec4(col, 1.0);
}
)GLSL";

static const char* BLOOM_UP_FS = R"GLSL(
in vec2 vUV;
uniform sampler2D uTex0;
uniform vec2 uTexel;
out vec4 oColor;
void main() {
    vec2 t = uTexel;
    vec3 s = texture(uTex0, vUV).rgb * 4.0;
    s += texture(uTex0, vUV + vec2(-t.x, 0.0)).rgb * 2.0;
    s += texture(uTex0, vUV + vec2(t.x, 0.0)).rgb * 2.0;
    s += texture(uTex0, vUV + vec2(0.0, -t.y)).rgb * 2.0;
    s += texture(uTex0, vUV + vec2(0.0, t.y)).rgb * 2.0;
    s += texture(uTex0, vUV + vec2(-t.x, -t.y)).rgb;
    s += texture(uTex0, vUV + vec2(t.x, -t.y)).rgb;
    s += texture(uTex0, vUV + vec2(-t.x, t.y)).rgb;
    s += texture(uTex0, vUV + vec2(t.x, t.y)).rgb;
    oColor = vec4(s / 16.0, 1.0);
}
)GLSL";

static const char* COMPOSITE_FS = R"GLSL(
in vec2 vUV;
uniform sampler2D uTex0;  // hdr scene
uniform sampler2D uTex1;  // bloom
uniform vec4 uPost;       // x exposure, y bloom strength, z saturation, w vignette
uniform vec4 uPost2;      // x underwater, y damage flash, z speed fx, w grain
uniform vec4 uTint;       // screen tint rgb, a amount
out vec4 oColor;
vec3 aces(vec3 x) {
    const float a = 2.51, b = 0.03, c = 2.43, d = 0.59, e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}
void main() {
    vec2 uv = vUV;
    if (uPost2.x > 0.0) {
        uv += vec2(sin(uv.y * 30.0 + uTime * 3.0), cos(uv.x * 25.0 + uTime * 2.5)) * 0.003 * uPost2.x;
    }
    vec3 hdr = texture(uTex0, uv).rgb;
    if (uPost2.z > 0.0) {
        // radial speed blur
        vec2 dir = (uv - 0.5);
        vec3 acc = hdr;
        for (int i = 1; i < 6; i++) acc += texture(uTex0, uv - dir * float(i) * 0.008 * uPost2.z).rgb;
        hdr = acc / 6.0;
    }
    vec3 bloom = texture(uTex1, uv).rgb;
    vec3 col = hdr + bloom * uPost.y;
    col *= uPost.x;
    if (uPost2.x > 0.0) col = mix(col, col * vec3(0.25, 0.75, 0.85) + vec3(0.0, 0.03, 0.05), uPost2.x);
    col = aces(col);
    // color grade: teal shadows / warm highlights
    float l = dot(col, vec3(0.2126, 0.7152, 0.0722));
    col = mix(vec3(l), col, uPost.z);
    vec3 shadowTint = vec3(0.92, 1.0, 1.06);
    vec3 highTint = vec3(1.05, 1.0, 0.94);
    col *= mix(shadowTint, highTint, smoothstep(0.1, 0.8, l));
    col = mix(col, uTint.rgb, uTint.a);
    col += vec3(0.6, 0.0, 0.0) * uPost2.y;
    // vignette
    vec2 q = vUV - 0.5;
    col *= 1.0 - dot(q, q) * uPost.w;
    // film grain
    col += (hash12(gl_FragCoord.xy + fract(uTime * 7.0) * 100.0) - 0.5) * uPost2.w;
    col = pow(clamp(col, 0.0, 1.0), vec3(1.0 / 2.2));
    float luma = dot(col, vec3(0.299, 0.587, 0.114));
    oColor = vec4(col, luma);
}
)GLSL";

static const char* FXAA_FS = R"GLSL(
in vec2 vUV;
uniform sampler2D uTex0;
uniform vec2 uTexel;
uniform float uFxaaOn;
out vec4 oColor;
void main() {
    vec2 t = uTexel;
    vec3 rgbM = texture(uTex0, vUV).rgb;
    if (uFxaaOn < 0.5) { oColor = vec4(rgbM, 1.0); return; }
    float lM = texture(uTex0, vUV).a;
    float lNW = texture(uTex0, vUV + vec2(-1.0, -1.0) * t).a;
    float lNE = texture(uTex0, vUV + vec2(1.0, -1.0) * t).a;
    float lSW = texture(uTex0, vUV + vec2(-1.0, 1.0) * t).a;
    float lSE = texture(uTex0, vUV + vec2(1.0, 1.0) * t).a;
    float lMin = min(lM, min(min(lNW, lNE), min(lSW, lSE)));
    float lMax = max(lM, max(max(lNW, lNE), max(lSW, lSE)));
    if (lMax - lMin < max(0.0312, lMax * 0.125)) { oColor = vec4(rgbM, 1.0); return; }
    vec2 dir;
    dir.x = -((lNW + lNE) - (lSW + lSE));
    dir.y = ((lNW + lSW) - (lNE + lSE));
    float dirReduce = max((lNW + lNE + lSW + lSE) * 0.25 * 0.125, 1.0 / 128.0);
    float rcpDirMin = 1.0 / (min(abs(dir.x), abs(dir.y)) + dirReduce);
    dir = clamp(dir * rcpDirMin, vec2(-8.0), vec2(8.0)) * t;
    vec3 rgbA = 0.5 * (texture(uTex0, vUV + dir * (1.0 / 3.0 - 0.5)).rgb + texture(uTex0, vUV + dir * (2.0 / 3.0 - 0.5)).rgb);
    vec3 rgbB = rgbA * 0.5 + 0.25 * (texture(uTex0, vUV + dir * -0.5).rgb + texture(uTex0, vUV + dir * 0.5).rgb);
    float lB = dot(rgbB, vec3(0.299, 0.587, 0.114));
    oColor = vec4((lB < lMin || lB > lMax) ? rgbA : rgbB, 1.0);
}
)GLSL";

// ---------------------------------------------------------------------
//  UI (2D)
// ---------------------------------------------------------------------
static const char* UI_VS = R"GLSL(
layout(location=0) in vec2 aPos;
layout(location=1) in vec2 aUV;
layout(location=2) in vec4 aColor;
layout(location=3) in vec4 aMode;
uniform vec2 uViewport;
out vec2 vUV;
out vec4 vColor;
out vec4 vMode;
out vec2 vPix;
void main() {
    vUV = aUV;
    vColor = aColor;
    vMode = aMode;
    vPix = aPos;
    gl_Position = vec4(aPos.x / uViewport.x * 2.0 - 1.0, 1.0 - aPos.y / uViewport.y * 2.0, 0.0, 1.0);
}
)GLSL";

static const char* UI_FS = R"GLSL(
in vec2 vUV;
in vec4 vColor;
in vec4 vMode;   // x mode (0 solid, 1 sdf text, 2 texture, 3 circle-masked map), y softness, z outline, w misc
in vec2 vPix;
uniform sampler2D uTex0;
uniform vec4 uCircle;  // map circle: center xy, radius, unused
out vec4 oColor;
void main() {
    int mode = int(vMode.x * 255.0 + 0.5);
    if (mode == 0) {
        oColor = vColor;
    } else if (mode == 1) {
        float d = texture(uTex0, vUV).r;
        float w = max(fwidth(d), 0.02) * (0.6 + vMode.y * 4.0);
        float a = smoothstep(0.5 - w, 0.5 + w, d);
        float outline = vMode.z;
        if (outline > 0.0) {
            float ao = smoothstep(0.5 - outline - w, 0.5 - outline + w, d);
            vec3 c = mix(vec3(0.0), vColor.rgb, a);
            oColor = vec4(c, max(a, ao * 0.85) * vColor.a);
        } else {
            oColor = vec4(vColor.rgb, a * vColor.a);
        }
    } else if (mode == 2) {
        oColor = texture(uTex0, vUV) * vColor;
    } else {
        vec4 t = texture(uTex0, vUV);
        float r = length(vPix - uCircle.xy);
        float a = smoothstep(uCircle.z, uCircle.z - 1.5, r);
        oColor = vec4(t.rgb * vColor.rgb, a * vColor.a);
    }
}
)GLSL";
