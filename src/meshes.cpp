// =====================================================================
//  NEON PALMS - meshes.cpp
//  Procedural meshes: primitives, trees (with far LODs) and props.
// =====================================================================

enum MeshId {
    MESH_BOX_BASE, MESH_BOX_CENTER, MESH_PRISM, MESH_CYL, MESH_SPHERE, MESH_WEDGE, MESH_QUAD_SPRITE,
    MESH_PALM, MESH_PALM_FAR, MESH_BROAD, MESH_BROAD_FAR, MESH_PINE, MESH_PINE_FAR,
    MESH_BUSH, MESH_BUSH_FAR, MESH_MANGROVE, MESH_MANGROVE_FAR,
    MESH_LAMP, MESH_TRAFFIC, MESH_HYDRANT, MESH_BENCH, MESH_BIN, MESH_UMBRELLA, MESH_LOUNGER,
    MESH_PALM_SMALL, MESH_CONE, MESH_CAFE, MESH_SHELTER, MESH_BUSSIGN, MESH_AWNING_A, MESH_AWNING_B,
    MESH_COUNT_BASE
};
static Mesh g_mesh[128];

static inline u32 vcol(u32 hex, int mat) {
    v3 c = hex3(hex);
    return rgba8((int)(c.x * 255), (int)(c.y * 255), (int)(c.z * 255), mat);
}

static void build_palm(MeshBuilder* b, float height, int fronds, int segs, bool far_, float bend) {
    // trunk
    int ts = far_ ? 2 : 7;
    v3 prev = V3(0, 0, 0);
    float r0 = 0.27f, r1 = 0.17f;
    u32 bark = vcol(0x8A7458, MAT_TRUNK), bark2 = vcol(0x6E5B45, MAT_TRUNK);
    v3 top = V3(0, 0, 0);
    for (int i = 1; i <= ts; i++) {
        float t = (float)i / ts;
        v3 p = V3(bend * t * t, height * t, 0);
        float ra = lerpf(r0, r1, (float)(i - 1) / ts), rb = lerpf(r0, r1, t);
        mb_cyl_between(b, prev, p, ra, rb, far_ ? 4 : 7, (i & 1) ? bark : bark2, false);
        prev = p;
        top = p;
    }
    // crown
    Rng rng = rng_make((u64)(height * 1000) + fronds);
    for (int k = 0; k < fronds; k++) {
        float a = TAU * k / fronds + rng_range(&rng, -0.2f, 0.2f);
        v3 dir = V3(cosf(a), 0, sinf(a));
        v3 side = V3(-dir.z, 0, dir.x);
        float L = (far_ ? 3.3f : 3.6f) * rng_range(&rng, 0.85f, 1.1f) * (height / 9.0f + 0.4f) / 1.4f;
        float lift = rng_range(&rng, 0.6f, 1.4f);
        int n = segs;
        u32 c0 = vcol(k % 2 ? 0x3F7A2B : 0x4C8A30, MAT_PALMLEAF);
        u32 c1 = vcol(0x8AA845, MAT_PALMLEAF);
        v3 lastL = top, lastR = top, lastC = top;
        for (int s = 1; s <= n; s++) {
            float t = (float)s / n;
            v3 c = top + dir * (t * L) + V3(0, sinf(t * PI * 0.55f) * lift - t * t * 2.4f, 0);
            float w = 0.85f * sinf(PI * minf(t * 1.1f, 1.0f)) * (1.0f - 0.25f * t) + 0.05f;
            v3 l = c + side * w + V3(0, -0.22f * w, 0);
            v3 r = c - side * w + V3(0, -0.22f * w, 0);
            u32 col = t > 0.8f ? c1 : c0;
            mb_quad(b, lastC, c, l, lastL, col);
            mb_quad(b, lastR, r, c, lastC, col);
            lastL = l;
            lastR = r;
            lastC = c;
        }
    }
    if (!far_) {
        for (int i = 0; i < 3; i++) {
            float a = i * 2.1f;
            mb_sphere(b, top + V3(cosf(a) * 0.25f, -0.25f, sinf(a) * 0.25f), V3(0.16f, 0.18f, 0.16f), 5, 3, vcol(0x5C4326, MAT_PLAIN));
        }
    }
}

static void build_broadleaf(MeshBuilder* b, bool far_, bool mangrove) {
    u32 bark = vcol(0x5E4A36, MAT_TRUNK);
    float th = mangrove ? 2.2f : 3.4f;
    mb_cyl_between(b, V3(0, 0, 0), V3(0, th, 0), far_ ? 0.32f : 0.34f, 0.24f, far_ ? 4 : 7, bark, false);
    if (mangrove && !far_) {
        for (int i = 0; i < 6; i++) {
            float a = i * TAU / 6 + 0.3f;
            v3 f = V3(cosf(a) * 1.6f, 0, sinf(a) * 1.6f);
            v3 m = V3(cosf(a) * 0.9f, 1.1f, sinf(a) * 0.9f);
            mb_cyl_between(b, f, m, 0.07f, 0.09f, 4, bark, false);
            mb_cyl_between(b, m, V3(0, 1.6f, 0), 0.09f, 0.12f, 4, bark, false);
        }
    }
    if (!far_) {
        for (int i = 0; i < 3; i++) {
            float a = i * 2.2f;
            mb_cyl_between(b, V3(0, th * 0.8f, 0), V3(cosf(a) * 1.4f, th + 1.2f, sinf(a) * 1.4f), 0.16f, 0.08f, 5, bark, false);
        }
    }
    Rng rng = rng_make(mangrove ? 77 : 33);
    int blobs = far_ ? 1 : 5;
    float cy = th + (mangrove ? 1.6f : 2.3f);
    for (int i = 0; i < blobs; i++) {
        v3 c = V3(0, cy, 0);
        float r = far_ ? 2.6f : 1.9f;
        if (!far_ && i > 0) {
            float a = i * TAU / (blobs - 1) + rng_range(&rng, -0.3f, 0.3f);
            c += V3(cosf(a) * 1.5f, rng_range(&rng, -0.6f, 0.5f), sinf(a) * 1.5f);
            r = rng_range(&rng, 1.4f, 1.9f);
        }
        float squash = mangrove ? 0.65f : 0.85f;
        u32 col = vcol(i % 2 ? 0x33602A : 0x3D6E2E, MAT_FOLIAGE);
        mb_sphere(b, c, V3(r, r * squash, r), far_ ? 6 : 8, far_ ? 4 : 5, col);
    }
}

static void build_pine(MeshBuilder* b, bool far_) {
    u32 bark = vcol(0x5A4532, MAT_TRUNK);
    mb_cyl_between(b, V3(0, 0, 0), V3(0, 7.5f, 0), 0.3f, 0.12f, far_ ? 4 : 6, bark, false);
    int n = far_ ? 2 : 4;
    for (int i = 0; i < n; i++) {
        float t = (float)i / n;
        float y = 1.8f + t * 6.2f;
        float r = lerpf(2.4f, 0.9f, t);
        float h = far_ ? 4.0f : 2.8f;
        u32 col = vcol(i % 2 ? 0x24472B : 0x2C5532, MAT_FOLIAGE);
        mb_cylinder(b, V3(0, y, 0), r, 0.0f, h, far_ ? 6 : 9, col, true, false);
    }
}

static void build_bush(MeshBuilder* b, bool far_) {
    if (far_) {
        mb_sphere(b, V3(0, 0.6f, 0), V3(1.1f, 0.8f, 1.1f), 5, 3, vcol(0x3A6A2C, MAT_FOLIAGE));
        return;
    }
    mb_sphere(b, V3(0, 0.6f, 0), V3(0.9f, 0.75f, 0.9f), 7, 4, vcol(0x3A6A2C, MAT_FOLIAGE));
    mb_sphere(b, V3(0.6f, 0.5f, 0.3f), V3(0.6f, 0.55f, 0.6f), 6, 4, vcol(0x447A33, MAT_FOLIAGE));
    mb_sphere(b, V3(-0.5f, 0.45f, -0.35f), V3(0.65f, 0.5f, 0.65f), 6, 4, vcol(0x356028, MAT_FOLIAGE));
}

static void build_lamp(MeshBuilder* b) {
    u32 metal = vcol(0x2E3236, MAT_METAL);
    mb_cylinder(b, V3(0, 0, 0), 0.16f, 0.1f, 7.4f, 7, metal, true, true);
    mb_cylinder(b, V3(0, 0, 0), 0.25f, 0.25f, 0.5f, 7, metal, true, true);
    mb_box(b, V3(0, 7.35f, -0.9f), V3(0.06f, 0.06f, 0.9f), metal);
    mb_box(b, V3(0, 7.3f, -1.8f), V3(0.28f, 0.1f, 0.4f), metal);
    mb_box(b, V3(0, 7.17f, -1.8f), V3(0.22f, 0.04f, 0.32f), vcol(0xFFD7A0, MAT_LIGHT));
}

static void build_traffic(MeshBuilder* b) {
    u32 metal = vcol(0x2E3236, MAT_METAL);
    mb_cylinder(b, V3(0, 0, 0), 0.14f, 0.12f, 5.4f, 7, metal, true, true);
    mb_box(b, V3(0, 4.6f, 0), V3(0.24f, 0.7f, 0.2f), vcol(0x1E2124, MAT_PLAIN));
    // three bulbs facing -Z: encoded by color for the shader (red/yellow/green)
    mb_sphere(b, V3(0, 5.05f, -0.2f), V3(0.13f, 0.13f, 0.06f), 6, 4, rgba8(255, 20, 20, 24));
    mb_sphere(b, V3(0, 4.6f, -0.2f), V3(0.13f, 0.13f, 0.06f), 6, 4, rgba8(255, 190, 20, 24));
    mb_sphere(b, V3(0, 4.15f, -0.2f), V3(0.13f, 0.13f, 0.06f), 6, 4, rgba8(20, 255, 90, 24));
    // visor
    mb_box(b, V3(0, 5.25f, -0.32f), V3(0.2f, 0.02f, 0.12f), vcol(0x1E2124, MAT_PLAIN));
}

static void build_hydrant(MeshBuilder* b) {
    u32 c = vcol(0xFFFFFF, MAT_PAINT);
    mb_cylinder(b, V3(0, 0, 0), 0.2f, 0.2f, 0.12f, 8, c, true, true);
    mb_cylinder(b, V3(0, 0.1f, 0), 0.15f, 0.14f, 0.55f, 8, c, true, true);
    mb_sphere(b, V3(0, 0.66f, 0), V3(0.15f, 0.12f, 0.15f), 7, 4, c);
    mb_cyl_between(b, V3(-0.24f, 0.42f, 0), V3(0.24f, 0.42f, 0), 0.06f, 0.06f, 6, c, true);
}

static void build_bench(MeshBuilder* b) {
    u32 wood = vcol(0xFFFFFF, MAT_WOOD);
    u32 metal = vcol(0x2E3236, MAT_METAL);
    mb_box(b, V3(0, 0.45f, 0), V3(0.9f, 0.04f, 0.22f), wood);
    mb_box(b, V3(0, 0.75f, 0.2f), V3(0.9f, 0.18f, 0.03f), wood);
    mb_box(b, V3(-0.75f, 0.22f, 0), V3(0.04f, 0.22f, 0.2f), metal);
    mb_box(b, V3(0.75f, 0.22f, 0), V3(0.04f, 0.22f, 0.2f), metal);
}

static void build_bin(MeshBuilder* b) {
    mb_cylinder(b, V3(0, 0, 0), 0.26f, 0.29f, 0.95f, 9, vcol(0xFFFFFF, MAT_PAINT), true, true);
    mb_cylinder(b, V3(0, 0.95f, 0), 0.3f, 0.3f, 0.06f, 9, vcol(0x202020, MAT_PLAIN), true, true);
}

static void build_umbrella(MeshBuilder* b) {
    mb_cylinder(b, V3(0, 0, 0), 0.03f, 0.03f, 2.3f, 5, vcol(0xEEEEEE, MAT_METAL), false, true);
    mb_cylinder(b, V3(0, 1.85f, 0), 1.5f, 0.05f, 0.55f, 10, vcol(0xFFFFFF, MAT_CLOTH), false, false);
    // underside
    mb_cylinder(b, V3(0, 1.85f, 0), 0.05f, 1.5f, 0.0001f, 10, vcol(0xDDDDDD, MAT_CLOTH), false, false);
}

static void build_lounger(MeshBuilder* b) {
    u32 c = vcol(0xFFFFFF, MAT_PLAIN);
    mb_box(b, V3(0, 0.3f, 0.2f), V3(0.33f, 0.04f, 0.75f), c);
    v3 q[8];
    float y0 = 0.32f;
    q[0] = V3(-0.33f, y0, -0.55f); q[1] = V3(0.33f, y0, -0.55f); q[2] = V3(0.33f, y0, -0.5f); q[3] = V3(-0.33f, y0, -0.5f);
    q[4] = V3(-0.33f, 0.85f, -0.95f); q[5] = V3(0.33f, 0.85f, -0.95f); q[6] = V3(0.33f, 0.85f, -0.9f); q[7] = V3(-0.33f, 0.85f, -0.9f);
    mb_hexa(b, q, c);
    mb_box(b, V3(0, 0.15f, 0.8f), V3(0.3f, 0.15f, 0.03f), vcol(0xBBBBBB, MAT_METAL));
    mb_box(b, V3(0, 0.15f, -0.5f), V3(0.3f, 0.15f, 0.03f), vcol(0xBBBBBB, MAT_METAL));
}

static void build_cone(MeshBuilder* b) {
    mb_box(b, V3(0, 0.02f, 0), V3(0.22f, 0.02f, 0.22f), vcol(0xFF6A00, MAT_PLAIN));
    mb_cylinder(b, V3(0, 0.04f, 0), 0.17f, 0.03f, 0.66f, 8, vcol(0xFF6A00, MAT_PLAIN), true, true);
    mb_cylinder(b, V3(0, 0.3f, 0), 0.115f, 0.09f, 0.12f, 8, vcol(0xF0F0F0, MAT_PLAIN), false, true);
}

// cafe set: round bistro table with two chairs facing each other along z
static void build_cafe(MeshBuilder* b) {
    u32 metal = vcol(0x262626, MAT_METAL);
    u32 top = vcol(0xEDE9E1, MAT_PLAIN);
    u32 rattan = vcol(0xB07E50, MAT_WOOD);
    u32 weave = vcol(0x8C5E36, MAT_WOOD);
    mb_cylinder(b, V3(0, 0.71f, 0), 0.38f, 0.38f, 0.035f, 16, top, true, true);
    mb_cylinder(b, V3(0, 0.03f, 0), 0.03f, 0.03f, 0.68f, 6, metal, false, false);
    mb_cylinder(b, V3(0, 0, 0), 0.25f, 0.21f, 0.03f, 12, metal, true, true);
    for (int k = -1; k <= 1; k += 2) {
        float z = k * 0.66f;
        mb_box(b, V3(0, 0.455f, z), V3(0.21f, 0.025f, 0.2f), rattan);
        mb_box(b, V3(0, 0.43f, z), V3(0.2f, 0.01f, 0.19f), weave);
        for (int lx = -1; lx <= 1; lx += 2)
            for (int lz = -1; lz <= 1; lz += 2)
                mb_box(b, V3(lx * 0.18f, 0.215f, z + lz * 0.17f), V3(0.014f, 0.215f, 0.014f), metal);
        float bz = z + k * 0.2f;
        mb_box(b, V3(0, 0.74f, bz), V3(0.2f, 0.13f, 0.018f), rattan);
        mb_box(b, V3(0, 0.6f, bz), V3(0.19f, 0.012f, 0.012f), metal);
        for (int lx = -1; lx <= 1; lx += 2) mb_box(b, V3(lx * 0.19f, 0.66f, bz), V3(0.014f, 0.2f, 0.014f), metal);
    }
    // water glasses, a little vase with a flower and a menu card
    u32 glass = vcol(0xCFE8F0, MAT_GLASS);
    mb_cylinder(b, V3(0.16f, 0.745f, 0.14f), 0.03f, 0.033f, 0.1f, 8, glass, true, false);
    mb_cylinder(b, V3(-0.16f, 0.745f, -0.14f), 0.03f, 0.033f, 0.1f, 8, glass, true, false);
    mb_cylinder(b, V3(0, 0.745f, 0), 0.025f, 0.02f, 0.11f, 7, vcol(0xF4F4F4, MAT_PLAIN), true, true);
    mb_sphere(b, V3(0, 0.88f, 0), V3(0.035f, 0.03f, 0.035f), 6, 4, vcol(0xE8304A, MAT_FOLIAGE));
    mb_box(b, V3(-0.2f, 0.79f, 0.08f), V3(0.006f, 0.045f, 0.06f), vcol(0x1E1E1E, MAT_PLAIN));
    // candle in a glass that glows in the evening
    mb_cylinder(b, V3(0.13f, 0.745f, -0.06f), 0.03f, 0.028f, 0.055f, 8, vcol(0xFFB860, MAT_LIGHT), true, true);
}

// bus shelter: open towards -z (the road), glass back and sides, a bench and a lit ad
static void build_shelter(MeshBuilder* b) {
    u32 frame = vcol(0x353A3F, MAT_METAL);
    u32 glass = vcol(0xB4D2DE, MAT_GLASS);
    u32 seat = vcol(0x9AA3A8, MAT_METAL);
    float L = 1.8f;
    for (int sx = -1; sx <= 1; sx += 2) {
        mb_box(b, V3(sx * L, 1.2f, 0.62f), V3(0.045f, 1.2f, 0.045f), frame);
        mb_box(b, V3(sx * L, 1.2f, -0.55f), V3(0.045f, 1.2f, 0.045f), frame);
    }
    mb_box(b, V3(0, 2.45f, 0.02f), V3(L + 0.18f, 0.06f, 0.8f), frame);
    mb_box(b, V3(0, 2.38f, -0.74f), V3(L + 0.18f, 0.03f, 0.05f), vcol(0x1F5FAF, MAT_PAINT));
    mb_box(b, V3(0, 1.32f, 0.62f), V3(L - 0.05f, 0.92f, 0.012f), glass);
    mb_box(b, V3(0, 0.36f, 0.62f), V3(L - 0.05f, 0.04f, 0.02f), frame);
    mb_box(b, V3(-L, 1.32f, 0.04f), V3(0.012f, 0.92f, 0.54f), glass);
    // advertising panel on the +x side, lit at night
    mb_box(b, V3(L, 1.3f, 0.04f), V3(0.06f, 0.95f, 0.56f), frame);
    for (int sd = -1; sd <= 1; sd += 2) {
        mb_box(b, V3(L + sd * 0.062f, 1.62f, 0.04f), V3(0.004f, 0.5f, 0.5f), vcol(0xFF4F9A, MAT_LIGHT));
        mb_box(b, V3(L + sd * 0.062f, 0.85f, 0.04f), V3(0.004f, 0.28f, 0.5f), vcol(0x22D8E8, MAT_LIGHT));
        mb_box(b, V3(L + sd * 0.066f, 1.55f, 0.04f), V3(0.004f, 0.12f, 0.34f), vcol(0xFFF4E0, MAT_LIGHT));
    }
    mb_box(b, V3(0, 0.46f, 0.4f), V3(1.25f, 0.03f, 0.17f), seat);
    mb_box(b, V3(-1.05f, 0.22f, 0.45f), V3(0.03f, 0.22f, 0.1f), frame);
    mb_box(b, V3(1.05f, 0.22f, 0.45f), V3(0.03f, 0.22f, 0.1f), frame);
    // route map on the back glass
    mb_box(b, V3(-0.95f, 1.5f, 0.6f), V3(0.36f, 0.26f, 0.008f), vcol(0xF5F5F5, MAT_PLAIN));
    mb_box(b, V3(-0.95f, 1.5f, 0.59f), V3(0.3f, 0.015f, 0.006f), vcol(0x1F5FAF, MAT_PLAIN));
    mb_box(b, V3(-0.95f, 1.6f, 0.59f), V3(0.25f, 0.012f, 0.006f), vcol(0xE8304A, MAT_PLAIN));
}

// shop awning, 1 m wide (scaled to the shop front), 1.9 m deep, sloping down
// from the wall (z = 0) with a front valance. Two meshes with alternating
// stripes: A is tinted with the shop colour, B with white (or the same colour).
static void build_awning(MeshBuilder* b, int parity) {
    const int N = 14;
    const float D = 1.9f, drop = 0.55f, t = 0.035f, val = 0.3f;
    u32 c = vcol(0xFFFFFF, MAT_CLOTH);
    for (int i = parity; i < N; i += 2) {
        float x0 = -0.5f + (float)i / N, x1 = x0 + 1.0f / N;
        v3 q[8] = {
            V3(x0, -t, 0), V3(x1, -t, 0), V3(x1, -drop - t, D), V3(x0, -drop - t, D),
            V3(x0, 0, 0), V3(x1, 0, 0), V3(x1, -drop, D), V3(x0, -drop, D),
        };
        mb_hexa(b, q, c);
        mb_box(b, V3((x0 + x1) * 0.5f, -drop - val * 0.5f, D), V3(0.5f / N, val * 0.5f, 0.012f), c);
    }
    if (parity == 0) {
        // metal rod along the front and two side arms
        u32 m = vcol(0x2A2A2A, MAT_METAL);
        mb_box(b, V3(0, -drop - 0.02f, D - 0.03f), V3(0.5f, 0.012f, 0.012f), m);
        mb_box(b, V3(0, -0.05f, 0.02f), V3(0.5f, 0.03f, 0.02f), m);
    }
}

// bus stop sign at the curb
static void build_bussign(MeshBuilder* b) {
    mb_cylinder(b, V3(0, 0, 0), 0.04f, 0.04f, 2.75f, 6, vcol(0x8A9096, MAT_METAL), false, true);
    mb_box(b, V3(0, 2.5f, 0), V3(0.02f, 0.22f, 0.3f), vcol(0x1F5FAF, MAT_PAINT));
    mb_box(b, V3(0, 2.52f, 0), V3(0.026f, 0.11f, 0.2f), vcol(0xF2F2F2, MAT_PLAIN));
    mb_box(b, V3(0, 2.52f, 0), V3(0.03f, 0.05f, 0.12f), vcol(0x1F5FAF, MAT_PLAIN));
    mb_box(b, V3(0, 1.75f, 0), V3(0.05f, 0.2f, 0.14f), vcol(0xF2C200, MAT_PAINT));
    mb_box(b, V3(0, 1.75f, 0), V3(0.056f, 0.16f, 0.1f), vcol(0xF8F8F8, MAT_PLAIN));
}

static void meshes_init() {
    MeshBuilder b;
    mb_reset(&b);
    // unit box with base at y=0 (for buildings: facade uvs not needed, shader uses local pos)
    mb_box(&b, V3(0, 0.5f, 0), V3(0.5f, 0.5f, 0.5f), rgba8(255, 255, 255, 0));
    g_mesh[MESH_BOX_BASE] = mb_build(&b);
    mb_reset(&b);
    mb_box(&b, V3(0, 0, 0), V3(0.5f, 0.5f, 0.5f), rgba8(255, 255, 255, 0));
    g_mesh[MESH_BOX_CENTER] = mb_build(&b);
    mb_reset(&b);
    mb_roof_prism(&b, V3(0, 0, 0), V3(0.5f, 0, 0.5f), 1.0f, rgba8(255, 255, 255, 0));
    g_mesh[MESH_PRISM] = mb_build(&b);
    mb_reset(&b);
    mb_cylinder(&b, V3(0, 0, 0), 1.0f, 1.0f, 1.0f, 16, rgba8(255, 255, 255, 0), true, true);
    g_mesh[MESH_CYL] = mb_build(&b);
    mb_reset(&b);
    mb_sphere(&b, V3(0, 0, 0), V3(1, 1, 1), 12, 8, rgba8(255, 255, 255, 0));
    g_mesh[MESH_SPHERE] = mb_build(&b);
    mb_reset(&b);
    {
        // ramp wedge: height 0 at z=+0.5, height 1 at z=-0.5
        u32 c = rgba8(255, 255, 255, 0);
        v3 p0 = V3(-0.5f, 0, 0.5f), p1 = V3(0.5f, 0, 0.5f), p2 = V3(0.5f, 0, -0.5f), p3 = V3(-0.5f, 0, -0.5f);
        v3 t2 = V3(0.5f, 1, -0.5f), t3 = V3(-0.5f, 1, -0.5f);
        mb_quad(&b, p0, p1, t2, t3, c);       // slope
        mb_quad(&b, p2, p3, t3, t2, c);       // back wall (-z)
        mb_tri(&b, p1, p2, t2, c);            // +x side
        mb_tri(&b, p3, p0, t3, c);            // -x side
        // stripes on the slope
        for (int i = 0; i < 4; i++) {
            float z0 = 0.45f - i * 0.25f, z1 = z0 - 0.1f;
            float y0 = 0.5f - z0, y1 = 0.5f - z1;
            u32 s = rgba8(30, 30, 30, 0);
            mb_quad(&b, V3(-0.5f, y0 + 0.01f, z0), V3(0.5f, y0 + 0.01f, z0), V3(0.5f, y1 + 0.01f, z1), V3(-0.5f, y1 + 0.01f, z1), s);
        }
    }
    g_mesh[MESH_WEDGE] = mb_build(&b);
    mb_reset(&b);
    {
        Vtx q[4];
        memset(q, 0, sizeof(q));
        q[0].p = V3(-1, -1, 0); q[1].p = V3(1, -1, 0); q[2].p = V3(1, 1, 0); q[3].p = V3(-1, 1, 0);
        u32 idx[6] = {0, 1, 2, 0, 2, 3};
        g_mesh[MESH_QUAD_SPRITE] = mesh_create(q, 4, idx, 6);
    }
    build_palm(&b, 9.0f, 9, 6, false, 0.9f);
    g_mesh[MESH_PALM] = mb_build(&b);
    mb_reset(&b);
    build_palm(&b, 9.0f, 6, 2, true, 0.9f);
    g_mesh[MESH_PALM_FAR] = mb_build(&b);
    mb_reset(&b);
    build_broadleaf(&b, false, false);
    g_mesh[MESH_BROAD] = mb_build(&b);
    mb_reset(&b);
    build_broadleaf(&b, true, false);
    g_mesh[MESH_BROAD_FAR] = mb_build(&b);
    mb_reset(&b);
    build_pine(&b, false);
    g_mesh[MESH_PINE] = mb_build(&b);
    mb_reset(&b);
    build_pine(&b, true);
    g_mesh[MESH_PINE_FAR] = mb_build(&b);
    mb_reset(&b);
    build_bush(&b, false);
    g_mesh[MESH_BUSH] = mb_build(&b);
    mb_reset(&b);
    build_bush(&b, true);
    g_mesh[MESH_BUSH_FAR] = mb_build(&b);
    mb_reset(&b);
    build_broadleaf(&b, false, true);
    g_mesh[MESH_MANGROVE] = mb_build(&b);
    mb_reset(&b);
    build_broadleaf(&b, true, true);
    g_mesh[MESH_MANGROVE_FAR] = mb_build(&b);
    mb_reset(&b);
    build_lamp(&b);
    g_mesh[MESH_LAMP] = mb_build(&b);
    mb_reset(&b);
    build_traffic(&b);
    g_mesh[MESH_TRAFFIC] = mb_build(&b);
    mb_reset(&b);
    build_hydrant(&b);
    g_mesh[MESH_HYDRANT] = mb_build(&b);
    mb_reset(&b);
    build_bench(&b);
    g_mesh[MESH_BENCH] = mb_build(&b);
    mb_reset(&b);
    build_bin(&b);
    g_mesh[MESH_BIN] = mb_build(&b);
    mb_reset(&b);
    build_umbrella(&b);
    g_mesh[MESH_UMBRELLA] = mb_build(&b);
    mb_reset(&b);
    build_lounger(&b);
    g_mesh[MESH_LOUNGER] = mb_build(&b);
    mb_reset(&b);
    build_palm(&b, 4.2f, 7, 5, false, 0.3f);
    g_mesh[MESH_PALM_SMALL] = mb_build(&b);
    mb_reset(&b);
    build_cone(&b);
    g_mesh[MESH_CONE] = mb_build(&b);
    mb_reset(&b);
    build_cafe(&b);
    g_mesh[MESH_CAFE] = mb_build(&b);
    mb_reset(&b);
    build_shelter(&b);
    g_mesh[MESH_SHELTER] = mb_build(&b);
    mb_reset(&b);
    build_bussign(&b);
    g_mesh[MESH_BUSSIGN] = mb_build(&b);
    mb_reset(&b);
    build_awning(&b, 0);
    g_mesh[MESH_AWNING_A] = mb_build(&b);
    mb_reset(&b);
    build_awning(&b, 1);
    g_mesh[MESH_AWNING_B] = mb_build(&b);
    mb_free(&b);
}
