// =====================================================================
//  NEON PALMS - renderer.cpp
//  Frame orchestration: shadow cascades, HDR scene, sky, water, clouds,
//  sprites, bloom, tone mapping, FXAA. Dynamic objects are submitted
//  per frame into instance batches.
// =====================================================================

#define MAX_MESHES 128
#define SHADOW_RES 2048

struct SpriteInst {
    v4 posSize;
    v4 color;
    v4 params;   // x rotation, y type, z stretch, w unused
};

struct RenderParams {
    v3 camPos;
    m4 view, proj;
    float fov, nearZ, farZ;
    float time;
    float hours;
    float cloudCover, cloudDark;
    v2 cloudOffset;
    float rain, wetness, wind, waveScale;
    float lightning;
    float underwater;
    float damageFlash;
    float speedFx;
    float fogExtra;
    float exposureBias;
    bool shadows;
    float resScale;
    float lightPollution;
    float bloom;          // bloom strength multiplier
    float grain;
    bool fxaa;
};

struct Renderer {
    Shader terrain, road, object, objectShadow, sky, water, clouds, sprite;
    Shader bloomDown, bloomUp, composite, fxaa, ui;
    RenderTarget hdr;          // RGBA16F + depth
    RenderTarget hdrNoDepth;   // same color texture, no depth (for passes sampling depth)
    RenderTarget bloom[6];
    RenderTarget ldr;
    GLuint shadowFbo, shadowTex;
    int w, h;                  // scene resolution
    int sw, sh;                // screen
    InstanceSet dyn[MAX_MESHES];
    Array<SpriteInst> sprites;
    GLuint spriteVao, spriteVbo;
    int spriteCap;
    m4 shadowVP[2];
    float exposure;
    int frame;
};
static Renderer R;

static void renderer_create_targets(int sw, int sh, float scale) {
    rt_destroy(&R.hdr);
    if (R.hdrNoDepth.fbo) glDeleteFramebuffers(1, &R.hdrNoDepth.fbo);
    memset(&R.hdrNoDepth, 0, sizeof(R.hdrNoDepth));
    for (int i = 0; i < 6; i++) rt_destroy(&R.bloom[i]);
    rt_destroy(&R.ldr);
    R.sw = sw;
    R.sh = sh;
    R.w = maxi(64, (int)(sw * scale));
    R.h = maxi(64, (int)(sh * scale));
    R.hdr = rt_create(R.w, R.h, GL_RGBA16F, true);
    // color-only fbo sharing the hdr color texture
    R.hdrNoDepth.w = R.w;
    R.hdrNoDepth.h = R.h;
    R.hdrNoDepth.color = R.hdr.color;
    glGenFramebuffers(1, &R.hdrNoDepth.fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, R.hdrNoDepth.fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, R.hdr.color, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    int bw = R.w / 2, bh = R.h / 2;
    for (int i = 0; i < 6; i++) {
        R.bloom[i] = rt_create(maxi(bw, 4), maxi(bh, 4), GL_R11F_G11F_B10F, false);
        bw /= 2;
        bh /= 2;
    }
    R.ldr = rt_create(sw, sh, GL_RGBA8, false);
}

static void renderer_init() {
    memset(&R, 0, sizeof(R));
    g_shaderPreamble = PREAMBLE;
    R.terrain = shader_create("terrain", TERRAIN_VS, TERRAIN_FS);
    R.road = shader_create("road", ROAD_VS, ROAD_FS);
    R.object = shader_create("object", OBJECT_VS, OBJECT_FS);
    {
        // shadow variant: prepend define
        static char vs[32768];
        snprintf(vs, sizeof(vs), "#define SHADOW_PASS\n%s", OBJECT_VS);
        R.objectShadow = shader_create("objectShadow", vs, SHADOW_FS);
    }
    R.sky = shader_create("sky", FULLSCREEN_VS, SKY_FS);
    R.water = shader_create("water", WATER_VS, WATER_FS);
    R.clouds = shader_create("clouds", POST_VS, CLOUDS_FS);
    R.sprite = shader_create("sprite", SPRITE_VS, SPRITE_FS);
    R.bloomDown = shader_create("bloomDown", POST_VS, BLOOM_DOWN_FS);
    R.bloomUp = shader_create("bloomUp", POST_VS, BLOOM_UP_FS);
    R.composite = shader_create("composite", POST_VS, COMPOSITE_FS);
    R.fxaa = shader_create("fxaa", POST_VS, FXAA_FS);
    R.ui = shader_create("ui", UI_VS, UI_FS);
    if (g_shaderErrors) log_msg("WARNING: %d shader errors", g_shaderErrors);

    glGenVertexArrays(1, &g_emptyVao);
    frame_ubo_init();

    // shadow map atlas (2 cascades side by side)
    glGenTextures(1, &R.shadowTex);
    glBindTexture(GL_TEXTURE_2D, R.shadowTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, SHADOW_RES * 2, SHADOW_RES, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, 0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    glGenFramebuffers(1, &R.shadowFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, R.shadowFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, R.shadowTex, 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) log_msg("shadow fbo incomplete");
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    for (int i = 0; i < MAX_MESHES; i++) iset_init(&R.dyn[i], &g_mesh[i]);

    // sprite VAO: quad mesh + instance stream
    glGenVertexArrays(1, &R.spriteVao);
    glBindVertexArray(R.spriteVao);
    Mesh& q = g_mesh[MESH_QUAD_SPRITE];
    glBindBuffer(GL_ARRAY_BUFFER, q.vbo);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vtx), (void*)offsetof(Vtx, p));
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, q.ibo);
    glGenBuffers(1, &R.spriteVbo);
    glBindBuffer(GL_ARRAY_BUFFER, R.spriteVbo);
    R.spriteCap = 8192;
    glBufferData(GL_ARRAY_BUFFER, sizeof(SpriteInst) * R.spriteCap, 0, GL_STREAM_DRAW);
    glEnableVertexAttribArray(4);
    glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, sizeof(SpriteInst), (void*)0);
    glVertexAttribDivisor(4, 1);
    glEnableVertexAttribArray(7);
    glVertexAttribPointer(7, 4, GL_FLOAT, GL_FALSE, sizeof(SpriteInst), (void*)16);
    glVertexAttribDivisor(7, 1);
    glEnableVertexAttribArray(8);
    glVertexAttribPointer(8, 4, GL_FLOAT, GL_FALSE, sizeof(SpriteInst), (void*)32);
    glVertexAttribDivisor(8, 1);
    glBindVertexArray(0);
    R.exposure = 1.0f;
}

// --- dynamic submission API ---
static inline void dyn_add(int meshId, const Inst& in) {
    R.dyn[meshId].inst.push(in);
    R.dyn[meshId].dirty = true;
}
static inline void sprite_add(v3 p, float size, v4 color, int type, float rot = 0, float stretch = 0) {
    SpriteInst s;
    s.posSize = V4(p, size);
    s.color = color;
    s.params = V4(rot, (float)type, stretch, 0);
    R.sprites.push(s);
}
static void dyn_clear() {
    for (int i = 0; i < MAX_MESHES; i++) R.dyn[i].inst.clear();
    R.sprites.clear();
}

static void bind_global_textures() {
    tex_bind(4, WG.noiseTex);
    tex_bind(5, WG.cloudTex);
    tex_bind(6, R.shadowTex);
    tex_bind(7, g_sky.tex);
    tex_bind(8, WG.heightTex);
    tex_bind(9, WG.mapTex);
    tex_bind(10, WG.lightTex);
}

static m4 shadow_cascade(v3 center, float radius, v3 L, int index) {
    v3 up = fabsf(L.y) > 0.95f ? V3(0, 0, 1) : V3(0, 1, 0);
    m4 view = m4_lookat(center + L * 1200.0f, center, up);
    // snap to texels
    v3 lc = m4_point(view, center);
    float texel = (2.0f * radius) / SHADOW_RES;
    float sx = floorf(lc.x / texel) * texel - lc.x;
    float sy = floorf(lc.y / texel) * texel - lc.y;
    m4 proj = m4_ortho(-radius + sx, radius + sx, -radius + sy, radius + sy, 1.0f, 2600.0f);
    m4 vp = proj * view;
    // bias into atlas
    m4 bias = m4_identity();
    bias.m[0] = 0.25f;  bias.m[12] = 0.25f + 0.5f * index;
    bias.m[5] = 0.5f;   bias.m[13] = 0.5f;
    bias.m[10] = 0.5f;  bias.m[14] = 0.5f;
    if (index == 0) g_frame.shadowMat0 = bias * vp;
    else g_frame.shadowMat1 = bias * vp;
    return vp;
}

static void draw_dynamic(bool shadowPass) {
    for (int i = 0; i < MAX_MESHES; i++) {
        InstanceSet& s = R.dyn[i];
        if (s.inst.count == 0 || !s.mesh || !s.mesh->vao) continue;
        if (s.dirty) iset_upload(&s, true);
        iset_draw_range(&s, 0, s.inst.count);
        g_drawCalls++;
    }
    (void)shadowPass;
}

static void render_shadows(const RenderParams& rp, v3 camFwd) {
    if (!rp.shadows || g_sky.sunVis <= 0.001f) return;
    v3 L = g_sky.sunDir;
    v3 f = norm(V3(camFwd.x, 0, camFwd.z));
    float altBoost = clampf((rp.camPos.y - terrain_height(rp.camPos.x, rp.camPos.z)) / 200.0f, 0.0f, 3.0f);
    v3 c0 = rp.camPos + f * (55.0f + altBoost * 40.0f);
    v3 c1 = rp.camPos + f * (300.0f + altBoost * 150.0f);
    c0.y = terrain_height(c0.x, c0.z) + 20;
    c1.y = terrain_height(c1.x, c1.z) + 40;
    float r0 = 95.0f + altBoost * 60.0f, r1 = 480.0f + altBoost * 250.0f;
    R.shadowVP[0] = shadow_cascade(c0, r0, L, 0);
    R.shadowVP[1] = shadow_cascade(c1, r1, L, 1);
    frame_ubo_upload();

    glBindFramebuffer(GL_FRAMEBUFFER, R.shadowFbo);
    glViewport(0, 0, SHADOW_RES * 2, SHADOW_RES);
    glDepthMask(GL_TRUE);
    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDisable(GL_CULL_FACE);
    glEnable(GL_DEPTH_CLAMP);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1.5f, 3.0f);
    glUseProgram(R.objectShadow.prog);
    GLint loc = uloc(R.objectShadow, "uShadowVP");
    for (int c = 0; c < 2; c++) {
        glViewport(c * SHADOW_RES, 0, SHADOW_RES, SHADOW_RES);
        glUniformMatrix4fv(loc, 1, GL_FALSE, R.shadowVP[c].m);
        Frustum fr = frustum_from(R.shadowVP[c]);
        v3 center = c == 0 ? c0 : c1;
        float dscale = c == 0 ? 0.35f : 1.0f;
        for (int s = 0; s < SS_COUNT; s++) {
            if (c == 0 && s >= SS_TREE0 && s < SS_TREE0 + TREE_TYPE_COUNT) {
                draw_static_set(WG.sets[s], fr, center, true, dscale);
            } else {
                draw_static_set(WG.sets[s], fr, center, true, dscale);
            }
        }
        draw_dynamic(true);
    }
    glDisable(GL_POLYGON_OFFSET_FILL);
    glDisable(GL_DEPTH_CLAMP);
}

static void fill_frame_uniforms(const RenderParams& rp) {
    g_frame.view = rp.view;
    g_frame.proj = rp.proj;
    g_frame.viewProj = rp.proj * rp.view;
    g_frame.invViewProj = m4_inverse(g_frame.viewProj);
    g_frame.camPos = V4(rp.camPos, rp.time);
    g_frame.sunDir = V4(g_sky.sunDir, g_sky.sunVis);
    g_frame.sunColor = V4(g_sky.sunColor, saturate(rp.cloudCover * 1.1f) * 0.75f);
    g_frame.moonDir = V4(g_sky.moonDir, g_sky.moonVis);
    g_frame.moonColor = V4(g_sky.moonColor, 0);
    g_frame.skyAmbient = V4(g_sky.skyAmbient, g_sky.night);
    g_frame.groundAmbient = V4(g_sky.groundAmbient, 0);
    float baseFog = 0.00013f + rp.rain * 0.0009f + rp.cloudDark * 0.00018f;
    g_frame.fogParams = V4(baseFog, 0.0015f, 0.97f, rp.fogExtra);
    g_frame.wind = V4(0.8f, 0.6f, rp.wind, rp.wetness);
    g_frame.screen = V4((float)R.w, (float)R.h, 1.0f / R.w, 1.0f / R.h);
    g_frame.clouds = V4(rp.cloudCover, rp.cloudDark, rp.cloudOffset.x, rp.cloudOffset.y);
    g_frame.misc = V4(rp.rain, rp.lightning, rp.shadows && g_sky.sunVis > 0.001f ? 1.0f : 0.0f, R.exposure);
    g_frame.misc2 = V4(1500.0f, 650.0f, 0.0f, 0.0f);
    g_frame.cloudSun = V4(g_sky.cloudSun, 0);
}

static void render_scene(const RenderParams& rp) {
    R.frame++;
    g_drawCalls = 0;
    int sw = g_in.width, sh = g_in.height;
    if (sw <= 0 || sh <= 0) return;
    float scale = clampf(rp.resScale, 0.4f, 1.0f);
    if (sw != R.sw || sh != R.sh || R.w != maxi(64, (int)(sw * scale))) renderer_create_targets(sw, sh, scale);

    fill_frame_uniforms(rp);
    v3 camFwd = V3(-rp.view.m[2], -rp.view.m[6], -rp.view.m[10]);
    bind_global_textures();
    frame_ubo_upload();
    render_shadows(rp, camFwd);
    bind_global_textures();

    // ---- main HDR pass ----
    rt_bind(&R.hdr);
    glDepthMask(GL_TRUE);
    glClearColor(0, 0, 0, 1);
    glClearDepth(1.0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);
    glDisable(GL_BLEND);

    m4 vp = g_frame.viewProj;
    Frustum fr = frustum_from(vp);

    glUseProgram(R.terrain.prog);
    draw_terrain(fr, rp.camPos);

    glUseProgram(R.road.prog);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(-1.0f, -2.0f);
    glBindVertexArray(WG.roadVao);
    glDrawArrays(GL_TRIANGLES, 0, WG.roadVerts);
    glDisable(GL_POLYGON_OFFSET_FILL);

    glUseProgram(R.object.prog);
    {
        Inst ident = inst_make(V3(0, 0, 0), qidentity(), V3(1, 1, 1), V4(1, 1, 1, 1), V4(0, 0, 0, 0));
        mesh_draw_single(&WG.sidewalks, ident);
    }
    for (int s = 0; s < SS_COUNT; s++) {
        StaticSet& set = WG.sets[s];
        if (set.noCull) glDisable(GL_CULL_FACE);
        draw_static_set(set, fr, rp.camPos, false, 1.0f);
        if (set.noCull) glEnable(GL_CULL_FACE);
    }
    glDisable(GL_CULL_FACE);
    draw_dynamic(false);
    glEnable(GL_CULL_FACE);

    // sky
    glUseProgram(R.sky.prog);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_FALSE);
    draw_fullscreen();
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LESS);

    // water
    glUseProgram(R.water.prog);
    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
    glDisable(GL_CULL_FACE);
    float snap = 8.0f;
    v3 origin = V3(floorf(rp.camPos.x / snap) * snap, 0, floorf(rp.camPos.z / snap) * snap);
    set_v3(R.water, "uGridOrigin", origin);
    set_f(R.water, "uWaveScale", rp.waveScale);
    glBindVertexArray(WG.waterVao);
    glDrawElements(GL_TRIANGLES, WG.waterIndices, GL_UNSIGNED_INT, 0);
    glEnable(GL_CULL_FACE);

    // clouds (read depth through the color-only fbo)
    rt_bind(&R.hdrNoDepth);
    glDisable(GL_DEPTH_TEST);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(R.clouds.prog);
    tex_bind(0, R.hdr.depth);
    draw_fullscreen();

    // sprites
    rt_bind(&R.hdr);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    if (R.sprites.count) {
        glUseProgram(R.sprite.prog);
        glBindVertexArray(R.spriteVao);
        glBindBuffer(GL_ARRAY_BUFFER, R.spriteVbo);
        int n = mini(R.sprites.count, R.spriteCap);
        glBufferData(GL_ARRAY_BUFFER, sizeof(SpriteInst) * R.spriteCap, 0, GL_STREAM_DRAW);
        glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(SpriteInst) * n, R.sprites.data);
        glDisable(GL_CULL_FACE);
        glDrawElementsInstanced(GL_TRIANGLES, 6, GL_UNSIGNED_INT, 0, n);
        glEnable(GL_CULL_FACE);
    }
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);

    // ---- bloom ----
    glUseProgram(R.bloomDown.prog);
    GLuint src = R.hdr.color;
    int srcW = R.w, srcH = R.h;
    for (int i = 0; i < 6; i++) {
        rt_bind(&R.bloom[i]);
        tex_bind(0, src);
        set_v2(R.bloomDown, "uTexel", 1.0f / srcW, 1.0f / srcH);
        set_f(R.bloomDown, "uPrefilter", i == 0 ? 1.0f : 0.0f);
        draw_fullscreen();
        src = R.bloom[i].color;
        srcW = R.bloom[i].w;
        srcH = R.bloom[i].h;
    }
    glUseProgram(R.bloomUp.prog);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    for (int i = 5; i > 0; i--) {
        rt_bind(&R.bloom[i - 1]);
        tex_bind(0, R.bloom[i].color);
        set_v2(R.bloomUp, "uTexel", 1.0f / R.bloom[i].w, 1.0f / R.bloom[i].h);
        draw_fullscreen();
    }
    glDisable(GL_BLEND);

    // ---- composite to LDR ----
    rt_bind(&R.ldr);
    glUseProgram(R.composite.prog);
    tex_bind(0, R.hdr.color);
    tex_bind(1, R.bloom[0].color);
    set_v4(R.composite, "uPost", V4(R.exposure, 0.065f * rp.bloom, 1.12f, 0.55f));
    set_v4(R.composite, "uPost2", V4(rp.underwater, rp.damageFlash, rp.speedFx, rp.grain));
    set_v4(R.composite, "uTint", V4(0, 0, 0, 0));
    draw_fullscreen();

    // ---- FXAA to screen ----
    rt_bind(0);
    glUseProgram(R.fxaa.prog);
    tex_bind(0, R.ldr.color);
    set_v2(R.fxaa, "uTexel", 1.0f / R.ldr.w, 1.0f / R.ldr.h);
    set_f(R.fxaa, "uFxaaOn", rp.fxaa ? 1.0f : 0.0f);
    draw_fullscreen();
    glBindVertexArray(0);
}

static void update_exposure(float dt, float bias) {
    float lum = 0.2126f * g_sky.skyAmbient.x + 0.7152f * g_sky.skyAmbient.y + 0.0722f * g_sky.skyAmbient.z;
    float sl = 0.2126f * g_sky.sunColor.x + 0.7152f * g_sky.sunColor.y + 0.0722f * g_sky.sunColor.z;
    float est = lum * 1.0f + sl * maxf(g_sky.sunDir.y, 0.0f) * 0.55f;
    float target = clampf(0.62f / (est + 0.035f), 0.32f, 2.6f) * bias;
    if (dt <= 0) R.exposure = target;
    else R.exposure = approach_exp(R.exposure, target, 1.5f, dt);
}

static bool save_screenshot(const char* path) {
    int w = g_in.width, h = g_in.height;
    u8* px = (u8*)malloc(w * h * 3);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, px);
    FILE* f = fopen(path, "wb");
    if (!f) { free(px); return false; }
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (int y = h - 1; y >= 0; y--) fwrite(px + y * w * 3, 1, w * 3, f);
    fclose(f);
    free(px);
    return true;
}
