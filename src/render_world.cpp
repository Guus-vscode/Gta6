// =====================================================================
//  NEON PALMS - render_world.cpp
//  GPU resources for the static world: textures, terrain chunks with
//  LOD, road + sidewalk meshes, chunked instance sets (buildings, trees,
//  props) and their draw routines (main + shadow passes).
// =====================================================================

#define TC_CELLS 32                  // terrain chunk = 32x32 cells (128 m)
#define TC_N (HM_N / TC_CELLS)       // 32 chunks per side
#define TC_V (TC_CELLS + 1)
#define TC_LODS 4

struct TerrainVtx {
    v3 p;
    i8 n[4];
    u8 m[4];
    u8 e[4];
};

struct TerrainChunk {
    v3 bmin, bmax;
    int baseVertex;
};

struct LodIndex { int first; int count; };

struct StaticSet {
    Mesh* mesh;
    Mesh* meshFar;
    GLuint vbo;
    int count;
    int chunkStart[CH_N * CH_N];
    int chunkCount[CH_N * CH_N];
    v3 chunkMin[CH_N * CH_N];
    v3 chunkMax[CH_N * CH_N];
    float nearDist, maxDist;
    bool noCull;
    bool shadow;
    float shadowDist;
};

struct WorldGfx {
    GLuint noiseTex, cloudTex, heightTex, mapTex, lightTex, radarTex;
    u8* cloudData;   // CPU copy (R,G) 512x512
    // terrain
    GLuint terrVao, terrVbo, terrIbo;
    TerrainChunk chunks[TC_N * TC_N];
    LodIndex lod[TC_LODS];
    // roads
    GLuint roadVao, roadVbo;
    int roadVerts;
    Mesh sidewalks;
    StaticSet sets[SS_COUNT];
    // water grid
    GLuint waterVao, waterVbo, waterIbo;
    int waterIndices;
};
static WorldGfx WG;

// ---------------------------------------------------------------------
//  Procedural textures
// ---------------------------------------------------------------------
static void create_noise_textures() {
    const int N = 256;
    u8* data = (u8*)malloc(N * N * 4);
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) {
            float fx = (float)x / N, fy = (float)y / N;
            float a = 0, b = 0, c = 0, d = 0, amp = 0.5f;
            for (int o = 0; o < 5; o++) {
                int per = 4 << o;
                a += tile_noise2(fx * per, fy * per, per, 11 + o) * amp;
                b += tile_noise2(fx * per, fy * per, per, 37 + o) * amp;
                amp *= 0.5f;
            }
            amp = 0.5f;
            for (int o = 0; o < 4; o++) {
                int per = 16 << o;
                c += tile_noise2(fx * per, fy * per, per, 71 + o) * amp;
                amp *= 0.5f;
            }
            // cellular-ish ridges for caustics
            float r = 1.0f - fabsf(tile_noise2(fx * 8, fy * 8, 8, 99)) * 1.6f;
            d = r * 0.6f + 0.4f * (tile_noise2(fx * 16, fy * 16, 16, 98) * 0.5f + 0.5f);
            u8* p = &data[(y * N + x) * 4];
            p[0] = (u8)(saturate(a * 0.9f + 0.5f) * 255);
            p[1] = (u8)(saturate(b * 0.9f + 0.5f) * 255);
            p[2] = (u8)(saturate(c * 0.9f + 0.5f) * 255);
            p[3] = (u8)(saturate(d) * 255);
        }
    WG.noiseTex = tex_create_2d(N, N, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, data, true, true, true);
    free(data);

    const int C = 512;
    WG.cloudData = (u8*)malloc(C * C * 2);
    u8* cd = (u8*)malloc(C * C * 4);
    for (int y = 0; y < C; y++)
        for (int x = 0; x < C; x++) {
            float fx = (float)x / C, fy = (float)y / C;
            float a = 0, b = 0, amp = 0.5f, norm_ = 0;
            for (int o = 0; o < 6; o++) {
                int per = 4 << o;
                a += tile_noise2(fx * per, fy * per, per, 201 + o) * amp;
                norm_ += amp;
                amp *= 0.55f;
            }
            a /= norm_;
            amp = 0.5f;
            norm_ = 0;
            for (int o = 0; o < 4; o++) {
                int per = 16 << o;
                b += (1.0f - fabsf(tile_noise2(fx * per, fy * per, per, 301 + o))) * amp;
                norm_ += amp;
                amp *= 0.5f;
            }
            b /= norm_;
            float va = saturate(a * 1.25f + 0.5f), vb = saturate(b);
            u8* p = &cd[(y * C + x) * 4];
            p[0] = (u8)(va * 255);
            p[1] = (u8)(vb * 255);
            p[2] = 0;
            p[3] = 255;
            WG.cloudData[(y * C + x) * 2 + 0] = p[0];
            WG.cloudData[(y * C + x) * 2 + 1] = p[1];
        }
    WG.cloudTex = tex_create_2d(C, C, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, cd, true, true, true);
    free(cd);
}

// CPU version of the shader's cloudCoverage() (for in-cloud fog, lighting)
static float cloud_coverage_cpu(float x, float z, float coverage, v2 offset) {
    const int C = 512;
    float u = (x + offset.x) / 7000.0f, v = (z + offset.y) / 7000.0f;
    auto sample = [&](float uu, float vv, int ch) {
        float fx = (uu - floorf(uu)) * C, fy = (vv - floorf(vv)) * C;
        int ix = (int)fx % C, iy = (int)fy % C;
        return WG.cloudData[(iy * C + ix) * 2 + ch] / 255.0f;
    };
    float n = sample(u, v, 0) * 0.62f + sample(u * 2.7f + 0.37f, v * 2.7f + 0.71f, 1) * 0.38f;
    return smoothstepf(1.0f - coverage, 1.0f - coverage + 0.28f, n);
}

static void splat_light(float* acc, int N, float x, float z, float radius, v3 col) {
    float cell = WORLD_SIZE / N;
    int cx = (int)((x + WORLD_HALF) / cell), cz = (int)((z + WORLD_HALF) / cell);
    int r = (int)(radius / cell) + 1;
    for (int j = cz - r; j <= cz + r; j++)
        for (int i = cx - r; i <= cx + r; i++) {
            if (i < 0 || j < 0 || i >= N || j >= N) continue;
            float px = -WORLD_HALF + (i + 0.5f) * cell, pz = -WORLD_HALF + (j + 0.5f) * cell;
            float d2 = (sqr(px - x) + sqr(pz - z)) / (radius * radius);
            if (d2 > 1.0f) continue;
            float w = expf(-d2 * 3.5f) - expf(-3.5f);
            float* a = &acc[(j * N + i) * 3];
            a[0] += col.x * w;
            a[1] += col.y * w;
            a[2] += col.z * w;
        }
}

static void create_light_map() {
    const int N = 2048;
    float* acc = (float*)calloc(N * N * 3, sizeof(float));
    for (int i = 0; i < W.lampLights.count; i++) {
        v3 p = W.lampLights[i];
        splat_light(acc, N, p.x, p.z, 12.0f, V3(1.0f, 0.74f, 0.45f) * 0.9f);
    }
    for (int i = 0; i < W.neonLights.count; i++) {
        v4 p = W.neonLights[i];
        if (p.y - terrain_height(p.x, p.z) > 14.0f) continue;
        v3 c = hex3((u32)p.w);
        splat_light(acc, N, p.x, p.z, 7.0f, c * 0.7f);
    }
    for (int i = 0; i < W.runwayLights.count; i++) {
        v3 p = W.runwayLights[i];
        splat_light(acc, N, p.x, p.z, 5.0f, V3(0.9f, 0.9f, 1.0f) * 0.25f);
    }
    u8* px = (u8*)malloc(N * N * 4);
    for (int k = 0; k < N * N; k++) {
        for (int c = 0; c < 3; c++) px[k * 4 + c] = (u8)(saturate(sqrtf(acc[k * 3 + c] / 2.2f)) * 255.0f);
        px[k * 4 + 3] = 255;
    }
    WG.lightTex = tex_create_2d(N, N, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, px, true, false, true);
    free(px);
    free(acc);
}

static void create_world_textures() {
    // heightmap as float texture for water depth
    // R16F is always filterable (R32F linear filtering is optional on some drivers)
    WG.heightTex = tex_create_2d(HM_V, HM_V, GL_R16F, GL_RED, GL_FLOAT, W.h, true, false, false);
    WG.mapTex = tex_create_2d(1024, 1024, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, W.mapRGBA, true, false, true);
    WG.radarTex = tex_create_2d(1024, 1024, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, W.radarRGBA, true, false, true);
    create_light_map();
}

// ---------------------------------------------------------------------
//  Terrain
// ---------------------------------------------------------------------
static void build_terrain_gpu() {
    int perChunk = TC_V * TC_V + 4 * TC_V;
    int total = perChunk * TC_N * TC_N;
    TerrainVtx* verts = (TerrainVtx*)malloc(sizeof(TerrainVtx) * total);
    for (int cz = 0; cz < TC_N; cz++)
        for (int cx = 0; cx < TC_N; cx++) {
            TerrainChunk& ch = WG.chunks[cz * TC_N + cx];
            ch.baseVertex = (cz * TC_N + cx) * perChunk;
            ch.bmin = V3(1e9f, 1e9f, 1e9f);
            ch.bmax = V3(-1e9f, -1e9f, -1e9f);
            TerrainVtx* v = verts + ch.baseVertex;
            for (int j = 0; j < TC_V; j++)
                for (int i = 0; i < TC_V; i++) {
                    int gi = cx * TC_CELLS + i, gj = cz * TC_CELLS + j;
                    int k = hm_index(gi, gj);
                    TerrainVtx& t = v[j * TC_V + i];
                    t.p = V3(hm_x(gi), W.h[k], hm_z(gj));
                    float hl = W.h[hm_index(maxi(gi - 1, 0), gj)], hr = W.h[hm_index(mini(gi + 1, HM_N), gj)];
                    float hd = W.h[hm_index(gi, maxi(gj - 1, 0))], hu = W.h[hm_index(gi, mini(gj + 1, HM_N))];
                    v3 n = norm(V3(hl - hr, 2 * HM_CELL, hd - hu));
                    t.n[0] = (i8)(n.x * 127); t.n[1] = (i8)(n.y * 127); t.n[2] = (i8)(n.z * 127); t.n[3] = 0;
                    memcpy(t.m, &W.mat[k * 4], 4);
                    memcpy(t.e, &W.extra[k * 4], 4);
                    ch.bmin = vmin(ch.bmin, t.p);
                    ch.bmax = vmax(ch.bmax, t.p);
                }
            // skirts: 4 borders, TC_V each
            TerrainVtx* s = v + TC_V * TC_V;
            for (int side = 0; side < 4; side++)
                for (int k = 0; k < TC_V; k++) {
                    int i = side == 0 ? k : (side == 1 ? k : (side == 2 ? 0 : TC_CELLS));
                    int j = side == 0 ? 0 : (side == 1 ? TC_CELLS : k);
                    TerrainVtx t = v[j * TC_V + i];
                    t.p.y -= 10.0f;
                    s[side * TC_V + k] = t;
                }
            ch.bmin.y -= 10.0f;
        }
    // index buffers per LOD (shared by all chunks via base vertex)
    Array<u32> idx;
    for (int l = 0; l < TC_LODS; l++) {
        int step = 1 << l;
        WG.lod[l].first = idx.count;
        for (int j = 0; j < TC_CELLS; j += step)
            for (int i = 0; i < TC_CELLS; i += step) {
                u32 v00 = j * TC_V + i, v10 = j * TC_V + i + step, v01 = (j + step) * TC_V + i, v11 = (j + step) * TC_V + i + step;
                idx.push(v00); idx.push(v11); idx.push(v10);
                idx.push(v00); idx.push(v01); idx.push(v11);
            }
        // skirts (double sided)
        u32 sb = TC_V * TC_V;
        for (int side = 0; side < 4; side++)
            for (int k = 0; k < TC_CELLS; k += step) {
                u32 a, b;
                if (side == 0) { a = k; b = k + step; }
                else if (side == 1) { a = TC_CELLS * TC_V + k; b = TC_CELLS * TC_V + k + step; }
                else if (side == 2) { a = k * TC_V; b = (k + step) * TC_V; }
                else { a = k * TC_V + TC_CELLS; b = (k + step) * TC_V + TC_CELLS; }
                u32 sa = sb + side * TC_V + k, sbb = sb + side * TC_V + k + step;
                idx.push(a); idx.push(b); idx.push(sbb);
                idx.push(a); idx.push(sbb); idx.push(sa);
                idx.push(a); idx.push(sbb); idx.push(b);
                idx.push(a); idx.push(sa); idx.push(sbb);
            }
        WG.lod[l].count = idx.count - WG.lod[l].first;
    }
    glGenVertexArrays(1, &WG.terrVao);
    glBindVertexArray(WG.terrVao);
    glGenBuffers(1, &WG.terrVbo);
    glBindBuffer(GL_ARRAY_BUFFER, WG.terrVbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(TerrainVtx) * total, verts, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(TerrainVtx), (void*)offsetof(TerrainVtx, p));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_BYTE, GL_TRUE, sizeof(TerrainVtx), (void*)offsetof(TerrainVtx, n));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(TerrainVtx), (void*)offsetof(TerrainVtx, m));
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(TerrainVtx), (void*)offsetof(TerrainVtx, e));
    glGenBuffers(1, &WG.terrIbo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, WG.terrIbo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(u32) * idx.count, idx.data, GL_STATIC_DRAW);
    glBindVertexArray(0);
    free(verts);
    idx.free_mem();
}

static void draw_terrain(const Frustum& fr, v3 cam) {
    glBindVertexArray(WG.terrVao);
    for (int c = 0; c < TC_N * TC_N; c++) {
        TerrainChunk& ch = WG.chunks[c];
        if (!frustum_aabb(fr, ch.bmin, ch.bmax)) continue;
        // skip chunks that are entirely deep underwater and far away
        v3 q = vclamp(cam, ch.bmin, ch.bmax);
        float d = len(q - cam);
        if (ch.bmax.y < -20.0f && d > 900.0f) continue;
        int l = d < 350 ? 0 : (d < 800 ? 1 : (d < 1600 ? 2 : 3));
        glDrawElementsBaseVertex(GL_TRIANGLES, WG.lod[l].count, GL_UNSIGNED_INT, (void*)(sizeof(u32) * WG.lod[l].first), ch.baseVertex);
    }
}

// ---------------------------------------------------------------------
//  Roads & sidewalks
// ---------------------------------------------------------------------
struct RoadVtx {
    v3 p;
    v2 uv;
    u8 info[4];
};

static void road_quad(Array<RoadVtx>* out, v3 a0, v3 a1, v3 b1, v3 b0, v2 ua0, v2 ua1, v2 ub1, v2 ub0, const u8* info) {
    // a0,a1: start left/right; b0,b1: end left/right. counter-clockwise from above
    RoadVtx v[4];
    v[0].p = a0; v[0].uv = ua0;
    v[1].p = a1; v[1].uv = ua1;
    v[2].p = b1; v[2].uv = ub1;
    v[3].p = b0; v[3].uv = ub0;
    for (int i = 0; i < 4; i++) memcpy(v[i].info, info, 4);
    // ensure upward facing winding
    v3 n = cross(v[1].p - v[0].p, v[2].p - v[0].p);
    if (n.y < 0) {
        out->push(v[0]); out->push(v[2]); out->push(v[1]);
        out->push(v[0]); out->push(v[3]); out->push(v[2]);
    } else {
        out->push(v[0]); out->push(v[1]); out->push(v[2]);
        out->push(v[0]); out->push(v[2]); out->push(v[3]);
    }
}

static void road_strip(Array<RoadVtx>* out, const v3* pts, int n, float halfW, float vStart, const u8* info, float lift) {
    float v = vStart;
    for (int i = 0; i < n - 1; i++) {
        v3 a = pts[i], b = pts[i + 1];
        v3 da = i > 0 ? norm(flat(pts[i + 1] - pts[i - 1])) : norm(flat(b - a));
        v3 db = i + 2 < n ? norm(flat(pts[i + 2] - pts[i])) : norm(flat(b - a));
        v3 ra = V3(-da.z, 0, da.x), rb = V3(-db.z, 0, db.x);
        float L = dist_xz(a, b);
        v3 up = V3(0, lift, 0);
        road_quad(out, a - ra * halfW + up, a + ra * halfW + up, b + rb * halfW + up, b - rb * halfW + up,
                  V2(-halfW, v), V2(halfW, v), V2(halfW, v + L), V2(-halfW, v + L), info);
        v += L;
    }
}

// sidewalk piece: hexahedron with given corners (y = top), extends down to y - depth
static void sidewalk_piece(MeshBuilder* b, v3 p0, v3 p1, v3 p2, v3 p3, u32 col) {
    // p0..p3 counter-clockwise from above (top surface corners)
    float depth = 0.45f;
    v3 c[8] = {p0 - V3(0, depth, 0), p1 - V3(0, depth, 0), p2 - V3(0, depth, 0), p3 - V3(0, depth, 0), p0, p1, p2, p3};
    // mb_hexa expects bottom 0..3 then top 4..7 in a specific orientation; build faces manually
    mb_quad(b, c[4], c[5], c[6], c[7], col);
    mb_quad(b, c[0], c[1], c[5], c[4], col);
    mb_quad(b, c[1], c[2], c[6], c[5], col);
    mb_quad(b, c[2], c[3], c[7], c[6], col);
    mb_quad(b, c[3], c[0], c[4], c[7], col);
}

static void build_roads_gpu() {
    Array<RoadVtx> rv;
    MeshBuilder sw;
    mb_reset(&sw);
    u32 swCol = vcol(0xB9B4A8, MAT_CONCRETE);
    const float lift = 0.07f;
    for (int ei = 0; ei < W.edges.count; ei++) {
        RoadEdge& e = W.edges[ei];
        RoadNode& na = W.nodes[e.a];
        RoadNode& nb = W.nodes[e.b];
        u8 info[4] = {(u8)clampi((int)(e.halfW / 32.0f * 255.0f + 0.5f), 0, 255), (u8)clampi((int)(e.lanes / 8.0f * 255.0f + 0.5f), 0, 255), (u8)e.type, 0};
        if (e.type == ROAD_APRON) info[3] = 1;
        if (e.grid) {
            v3 a = na.p, b = nb.p;
            v3 dir = norm(flat(b - a));
            float ta = e.axis == 0 ? na.hx : na.hz;
            float tb = e.axis == 0 ? nb.hx : nb.hz;
            float L = e.length;
            bool cwA = na.nEdge >= 3, cwB = nb.nEdge >= 3;
            float cw = 3.0f;
            float s0 = ta, s1 = L - tb;
            auto P = [&](float s) { return lerp(a, b, s / L); };
            if (cwA) {
                v3 seg[2] = {P(s0), P(s0 + cw)};
                u8 inf2[4] = {info[0], info[1], info[2], 3};
                road_strip(&rv, seg, 2, e.halfW, -cw * 0.5f, inf2, lift);
                s0 += cw;
            }
            if (cwB) s1 -= cw;
            if (s1 > s0) {
                v3 seg[2] = {P(s0), P(s1)};
                road_strip(&rv, seg, 2, e.halfW, s0, info, lift);
            }
            if (cwB) {
                v3 seg[2] = {P(s1), P(s1 + cw)};
                u8 inf2[4] = {info[0], info[1], info[2], 3};
                road_strip(&rv, seg, 2, e.halfW, -cw * 0.5f, inf2, lift);
            }
            // sidewalks along the edge
            if (e.sideW > 0) {
                v3 r = V3(-dir.z, 0, dir.x);
                v3 pa = P(ta), pb = P(L - tb);
                for (int side = -1; side <= 1; side += 2) {
                    v3 i0 = pa + r * (side * e.halfW), o0 = pa + r * (side * (e.halfW + e.sideW));
                    v3 i1 = pb + r * (side * e.halfW), o1 = pb + r * (side * (e.halfW + e.sideW));
                    v3 up = V3(0, 0.15f, 0);
                    if (side > 0) sidewalk_piece(&sw, i0 + up, o0 + up, o1 + up, i1 + up, swCol);
                    else sidewalk_piece(&sw, o0 + up, i0 + up, i1 + up, o1 + up, swCol);
                }
            }
        } else {
            const v3* pts = &W.pts[e.p0];
            int n = e.np;
            // trim at grid intersections
            Array<v3> tp;
            float trimA = na.grid ? maxf(na.hx, na.hz) : 0.0f;
            float trimB = nb.grid ? maxf(nb.hx, nb.hz) : 0.0f;
            float L = e.length;
            for (int i = 0; i < n; i++) {
                float s = W.ptDist[e.p0 + i];
                if (s < trimA || s > L - trimB) continue;
                tp.push(pts[i]);
            }
            if (tp.count >= 2) road_strip(&rv, tp.data, tp.count, e.halfW, trimA, info, lift);
            tp.free_mem();
        }
    }
    // intersection patches + sidewalk rings around them
    for (int ni = 0; ni < W.nodes.count; ni++) {
        RoadNode& n = W.nodes[ni];
        if (!n.grid || n.nEdge == 0) continue;
        u8 info[4] = {(u8)clampi((int)(n.hx / 32.0f * 255.0f), 0, 255), 0, 0, 1};
        v3 c = n.p + V3(0, lift, 0);
        road_quad(&rv, c + V3(-n.hx, 0, -n.hz), c + V3(n.hx, 0, -n.hz), c + V3(n.hx, 0, n.hz), c + V3(-n.hx, 0, n.hz),
                  V2(-n.hx, -n.hz), V2(n.hx, -n.hz), V2(n.hx, n.hz), V2(-n.hx, n.hz), info);
        float sw_ = 0;
        bool hasN = false, hasS = false, hasE = false, hasWv = false;
        for (int k = 0; k < n.nEdge; k++) {
            RoadEdge& e = W.edges[n.edge[k]];
            sw_ = maxf(sw_, e.sideW);
            int other = e.a == ni ? e.b : e.a;
            v3 d = W.nodes[other].p - n.p;
            if (e.axis == 0) { if (d.x > 0) hasE = true; else hasWv = true; }
            else { if (d.z > 0) hasS = true; else hasN = true; }
        }
        if (sw_ <= 0) continue;
        float y = n.p.y + 0.15f;
        float hx = n.hx, hz = n.hz;
        // corners
        for (int q = 0; q < 4; q++) {
            float sx = (q & 1) ? 1.0f : -1.0f, sz = (q & 2) ? 1.0f : -1.0f;
            float x0 = n.p.x + sx * hx, x1 = n.p.x + sx * (hx + sw_);
            float z0 = n.p.z + sz * hz, z1 = n.p.z + sz * (hz + sw_);
            float ax = minf(x0, x1), bx = maxf(x0, x1), az = minf(z0, z1), bz = maxf(z0, z1);
            sidewalk_piece(&sw, V3(ax, y, bz), V3(bx, y, bz), V3(bx, y, az), V3(ax, y, az), swCol);
        }
        // sides without roads
        if (!hasN) sidewalk_piece(&sw, V3(n.p.x - hx, y, n.p.z - hz), V3(n.p.x + hx, y, n.p.z - hz), V3(n.p.x + hx, y, n.p.z - hz - sw_), V3(n.p.x - hx, y, n.p.z - hz - sw_), swCol);
        if (!hasS) sidewalk_piece(&sw, V3(n.p.x - hx, y, n.p.z + hz + sw_), V3(n.p.x + hx, y, n.p.z + hz + sw_), V3(n.p.x + hx, y, n.p.z + hz), V3(n.p.x - hx, y, n.p.z + hz), swCol);
        if (!hasWv) sidewalk_piece(&sw, V3(n.p.x - hx - sw_, y, n.p.z + hz), V3(n.p.x - hx, y, n.p.z + hz), V3(n.p.x - hx, y, n.p.z - hz), V3(n.p.x - hx - sw_, y, n.p.z - hz), swCol);
        if (!hasE) sidewalk_piece(&sw, V3(n.p.x + hx, y, n.p.z + hz), V3(n.p.x + hx + sw_, y, n.p.z + hz), V3(n.p.x + hx + sw_, y, n.p.z - hz), V3(n.p.x + hx, y, n.p.z - hz), swCol);
    }
    // fix sidewalk winding so tops face up (mb_quad computes normals from winding)
    for (int i = 0; i + 2 < sw.idx.count; i += 3) {
        Vtx& a = sw.v[sw.idx[i]];
        Vtx& b = sw.v[sw.idx[i + 1]];
        Vtx& c = sw.v[sw.idx[i + 2]];
        (void)a; (void)b; (void)c;
    }
    WG.sidewalks = mb_build(&sw);
    mb_free(&sw);

    WG.roadVerts = rv.count;
    glGenVertexArrays(1, &WG.roadVao);
    glBindVertexArray(WG.roadVao);
    glGenBuffers(1, &WG.roadVbo);
    glBindBuffer(GL_ARRAY_BUFFER, WG.roadVbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(RoadVtx) * rv.count, rv.data, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(RoadVtx), (void*)offsetof(RoadVtx, p));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(RoadVtx), (void*)offsetof(RoadVtx, uv));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(RoadVtx), (void*)offsetof(RoadVtx, info));
    glBindVertexArray(0);
    rv.free_mem();
}

// ---------------------------------------------------------------------
//  Water grid (dense near the center, radial-ish expansion)
// ---------------------------------------------------------------------
static void build_water_gpu() {
    // geometric spacing: ~1 m near the camera growing to ~1.7 km at 29 km
    const int H = 128, N = 2 * H;
    const float s0 = 1.0f, g = 1.06f;
    float coord[2 * 128 + 1];
    for (int k = -H; k <= H; k++) {
        int a = k < 0 ? -k : k;
        float x = s0 * (powf(g, (float)a) - 1.0f) / (g - 1.0f);
        coord[k + H] = k < 0 ? -x : x;
    }
    Array<v3> v;
    for (int j = 0; j <= N; j++)
        for (int i = 0; i <= N; i++) v.push(V3(coord[i], 0, coord[j]));
    Array<u32> idx;
    for (int j = 0; j < N; j++)
        for (int i = 0; i < N; i++) {
            u32 a = j * (N + 1) + i, b = a + 1, c = a + N + 1, d = c + 1;
            idx.push(a); idx.push(d); idx.push(b);
            idx.push(a); idx.push(c); idx.push(d);
        }
    glGenVertexArrays(1, &WG.waterVao);
    glBindVertexArray(WG.waterVao);
    glGenBuffers(1, &WG.waterVbo);
    glBindBuffer(GL_ARRAY_BUFFER, WG.waterVbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(v3) * v.count, v.data, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(v3), 0);
    glGenBuffers(1, &WG.waterIbo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, WG.waterIbo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(u32) * idx.count, idx.data, GL_STATIC_DRAW);
    glBindVertexArray(0);
    WG.waterIndices = idx.count;
    v.free_mem();
    idx.free_mem();
}

// ---------------------------------------------------------------------
//  Static instance sets
// ---------------------------------------------------------------------
static void build_static_set(int id, Mesh* mesh, Mesh* meshFar, float nearDist, float maxDist, bool noCull, bool shadow, float shadowDist) {
    StaticSet& s = WG.sets[id];
    memset(&s, 0, sizeof(s));
    s.mesh = mesh;
    s.meshFar = meshFar;
    s.nearDist = nearDist;
    s.maxDist = maxDist;
    s.noCull = noCull;
    s.shadow = shadow;
    s.shadowDist = shadowDist;
    Array<StaticInst>& src = W.staticInst[id];
    s.count = src.count;
    // counting sort by chunk
    int counts[CH_N * CH_N];
    memset(counts, 0, sizeof(counts));
    for (int i = 0; i < src.count; i++) counts[src[i].chunk]++;
    int acc = 0;
    for (int c = 0; c < CH_N * CH_N; c++) {
        s.chunkStart[c] = acc;
        s.chunkCount[c] = 0;
        acc += counts[c];
        s.chunkMin[c] = V3(1e9f, 1e9f, 1e9f);
        s.chunkMax[c] = V3(-1e9f, -1e9f, -1e9f);
    }
    Inst* sorted = (Inst*)malloc(sizeof(Inst) * maxi(src.count, 1));
    v3 mmin = mesh->bmin, mmax = mesh->bmax;
    for (int i = 0; i < src.count; i++) {
        int c = src[i].chunk;
        int dst = s.chunkStart[c] + s.chunkCount[c]++;
        sorted[dst] = src[i].in;
        if (src[i].propIndex >= 0) W.props[src[i].propIndex].instIndex = dst;
        // conservative bounds: transform mesh bbox corners
        const Inst& in = src[i].in;
        for (int k = 0; k < 8; k++) {
            v3 p = V3((k & 1) ? mmax.x : mmin.x, (k & 2) ? mmax.y : mmin.y, (k & 4) ? mmax.z : mmin.z);
            v3 w = V3(dot(xyz(in.r0), p) + in.r0.w, dot(xyz(in.r1), p) + in.r1.w, dot(xyz(in.r2), p) + in.r2.w);
            s.chunkMin[c] = vmin(s.chunkMin[c], w);
            s.chunkMax[c] = vmax(s.chunkMax[c], w);
        }
    }
    glGenBuffers(1, &s.vbo);
    glBindBuffer(GL_ARRAY_BUFFER, s.vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(Inst) * maxi(src.count, 1), sorted, GL_STATIC_DRAW);
    free(sorted);
}

static void build_static_sets() {
    build_static_set(SS_BOX, &g_mesh[MESH_BOX_BASE], 0, 1e9f, 6000.0f, false, true, 1e9f);
    build_static_set(SS_PRISM, &g_mesh[MESH_PRISM], 0, 1e9f, 2500.0f, false, true, 600.0f);
    build_static_set(SS_CYL, &g_mesh[MESH_CYL], 0, 1e9f, 3000.0f, false, true, 800.0f);
    build_static_set(SS_SPHERE, &g_mesh[MESH_SPHERE], 0, 1e9f, 2500.0f, false, true, 600.0f);
    build_static_set(SS_WEDGE, &g_mesh[MESH_WEDGE], 0, 1e9f, 1500.0f, false, true, 400.0f);
    build_static_set(SS_TREE0 + TREE_PALM, &g_mesh[MESH_PALM], &g_mesh[MESH_PALM_FAR], 230.0f, 3000.0f, true, true, 900.0f);
    build_static_set(SS_TREE0 + TREE_BROAD, &g_mesh[MESH_BROAD], &g_mesh[MESH_BROAD_FAR], 200.0f, 3000.0f, true, true, 900.0f);
    build_static_set(SS_TREE0 + TREE_PINE, &g_mesh[MESH_PINE], &g_mesh[MESH_PINE_FAR], 200.0f, 3000.0f, true, true, 900.0f);
    build_static_set(SS_TREE0 + TREE_BUSH, &g_mesh[MESH_BUSH], &g_mesh[MESH_BUSH_FAR], 140.0f, 1200.0f, true, false, 0);
    build_static_set(SS_TREE0 + TREE_MANGROVE, &g_mesh[MESH_MANGROVE], &g_mesh[MESH_MANGROVE_FAR], 200.0f, 3000.0f, true, true, 900.0f);
    const int propMesh[PROP_TYPE_COUNT] = {MESH_LAMP, MESH_TRAFFIC, MESH_HYDRANT, MESH_BENCH, MESH_BIN, MESH_UMBRELLA, MESH_LOUNGER, MESH_PALM_SMALL, MESH_BUSH, MESH_CONE, MESH_CAFE, MESH_SHELTER, MESH_BUSSIGN};
    for (int p = 0; p < PROP_TYPE_COUNT; p++) {
        float md = (p == PROP_LAMP || p == PROP_TRAFFIC) ? 900.0f : 380.0f;
        bool nc = p == PROP_PALM_SMALL || p == PROP_BUSH || p == PROP_UMBRELLA;
        build_static_set(SS_PROP0 + p, &g_mesh[propMesh[p]], 0, 1e9f, md, nc, p == PROP_LAMP || p == PROP_TRAFFIC || p == PROP_PALM_SMALL || p == PROP_UMBRELLA || p == PROP_SHELTER || p == PROP_CAFE, 200.0f);
    }
    build_static_set(SS_AWNING_A, &g_mesh[MESH_AWNING_A], 0, 1e9f, 600.0f, true, true, 250.0f);
    build_static_set(SS_AWNING_B, &g_mesh[MESH_AWNING_B], 0, 1e9f, 600.0f, true, true, 250.0f);
}

// hide a static prop instance (knocked over -> rendered dynamically)
static void static_set_hide(int set, int instIndex) {
    if (instIndex < 0) return;
    Inst zero;
    memset(&zero, 0, sizeof(zero));
    glBindBuffer(GL_ARRAY_BUFFER, WG.sets[set].vbo);
    glBufferSubData(GL_ARRAY_BUFFER, (GLintptr)(sizeof(Inst) * instIndex), sizeof(Inst), &zero);
}

static int g_drawCalls;
static void draw_static_set(StaticSet& s, const Frustum& fr, v3 cam, bool shadowPass, float distScale) {
    if (s.count == 0) return;
    if (shadowPass && !s.shadow) return;
    float maxD = shadowPass ? minf(s.maxDist, s.shadowDist) : s.maxDist;
    maxD *= distScale;
    for (int c = 0; c < CH_N * CH_N; c++) {
        int n = s.chunkCount[c];
        if (n == 0) continue;
        v3 q = vclamp(cam, s.chunkMin[c], s.chunkMax[c]);
        float d = len(V3(q.x - cam.x, (q.y - cam.y) * 0.5f, q.z - cam.z));
        if (d > maxD) continue;
        if (!frustum_aabb(fr, s.chunkMin[c], s.chunkMax[c])) continue;
        Mesh* m = (s.meshFar && d > s.nearDist * distScale) ? s.meshFar : s.mesh;
        glBindVertexArray(m->vao);
        setup_instance_attribs(s.vbo, (size_t)s.chunkStart[c] * sizeof(Inst));
        glDrawElementsInstanced(GL_TRIANGLES, m->indexCount, GL_UNSIGNED_INT, 0, n);
        g_drawCalls++;
    }
}

static void world_gfx_init() {
    create_noise_textures();
    create_world_textures();
    build_terrain_gpu();
    build_roads_gpu();
    build_water_gpu();
    build_static_sets();
}
