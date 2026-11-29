// =====================================================================
//  NEON PALMS - assets.cpp
//  Extra procedural meshes (rounded body parts, weapons, hats, glasses,
//  markers, pickups) and the weapon definition table.
// =====================================================================

// ---------------------------------------------------------------------
//  Sound ids (synthesized in audio.cpp)
// ---------------------------------------------------------------------
enum SoundId {
    SND_CRASH, SND_CRASH_SMALL, SND_EXPLOSION, SND_GUNSHOT, SND_HORN, SND_SPLASH, SND_PICKUP, SND_BLIP,
    SND_PUNCH, SND_THUNDER, SND_STEP, SND_DOOR, SND_WHOOSH, SND_JINGLE, SND_FAIL, SND_CHECKPOINT,
    SND_SHOTGUN, SND_RIFLE, SND_SNIPER, SND_RELOAD, SND_CLICK, SND_BOUNCE, SND_TALK, SND_CASH, SND_SWOOSH_UI,
    SND_COUNT
};

// ---------------------------------------------------------------------
//  Weapons
// ---------------------------------------------------------------------
enum WeaponId {
    WP_FIST, WP_BAT, WP_PISTOL, WP_SMG, WP_SHOTGUN, WP_RIFLE, WP_SNIPER, WP_RPG, WP_GRENADE, WP_COUNT
};

enum WeaponHold { HOLD_NONE, HOLD_MELEE, HOLD_PISTOL, HOLD_RIFLE, HOLD_SHOULDER, HOLD_THROW };

struct WeaponDef {
    const char* name;
    int hold;
    float damage;        // per pellet
    float interval;      // seconds between shots
    int pellets;
    float spread;        // radians (hip fire is 2x)
    float range;
    int clip;            // magazine size (0 = no ammo)
    float reload;        // seconds
    bool automatic;
    int maxAmmo;
    int price;
    int ammoPrice;       // price of one box
    int ammoBox;         // rounds per box
    float recoil;
    int sound;
    float soundPitch;
    float zoom;          // aim fov reduction in degrees
    u32 color;           // HUD accent
};

static WeaponDef WDEF[WP_COUNT];

static void weapon_defs_init() {
    memset(WDEF, 0, sizeof(WDEF));
    WDEF[WP_FIST]    = {"Fists", HOLD_NONE, 14, 0.45f, 1, 0, 1.6f, 0, 0, false, 0, 0, 0, 0, 0, SND_PUNCH, 1, 0, 0xFFFFFF};
    WDEF[WP_BAT]     = {"Bat", HOLD_MELEE, 34, 0.6f, 1, 0, 2.1f, 0, 0, false, 0, 120, 0, 0, 0, SND_PUNCH, 0.8f, 0, 0xE0B070};
    WDEF[WP_PISTOL]  = {"Pistol", HOLD_PISTOL, 34, 0.2f, 1, 0.012f, 160, 15, 1.2f, false, 240, 400, 60, 30, 0.07f, SND_GUNSHOT, 1.0f, 18, 0xFFFFFF};
    WDEF[WP_SMG]     = {"SMG", HOLD_PISTOL, 22, 0.075f, 1, 0.03f, 120, 30, 1.5f, true, 480, 1500, 90, 60, 0.035f, SND_GUNSHOT, 1.35f, 16, 0x80E0FF};
    WDEF[WP_SHOTGUN] = {"Shotgun", HOLD_RIFLE, 16, 0.85f, 8, 0.07f, 45, 8, 2.2f, false, 96, 2200, 120, 16, 0.22f, SND_SHOTGUN, 1.0f, 14, 0xFFB060};
    WDEF[WP_RIFLE]   = {"Assault rifle", HOLD_RIFLE, 30, 0.1f, 1, 0.014f, 220, 30, 1.8f, true, 420, 3500, 140, 60, 0.05f, SND_RIFLE, 1.0f, 22, 0x90FF90};
    WDEF[WP_SNIPER]  = {"Sniper rifle", HOLD_RIFLE, 160, 1.3f, 1, 0.0f, 600, 5, 2.6f, false, 40, 6000, 200, 10, 0.3f, SND_SNIPER, 1.0f, 52, 0xFF80C0};
    WDEF[WP_RPG]     = {"Rocket launcher", HOLD_SHOULDER, 0, 1.4f, 1, 0.0f, 400, 1, 2.4f, false, 12, 9000, 600, 2, 0.35f, SND_WHOOSH, 1.0f, 20, 0xFF6040};
    WDEF[WP_GRENADE] = {"Grenades", HOLD_THROW, 0, 0.9f, 1, 0.0f, 0, 1, 0, false, 15, 1200, 300, 3, 0, SND_WHOOSH, 1.6f, 0, 0x60FF60};
}

// ---------------------------------------------------------------------
//  Mesh ids (continue after the vehicle meshes)
// ---------------------------------------------------------------------
enum {
    MESH_LIMB = MESH_TOTAL,   // capsule-ish limb from y=0 down to y=-1, radius 1
    MESH_RBOX,                // rounded box, half extents 1
    MESH_HEAD,                // head with a hint of a jaw, radius ~1
    MESH_WEAP0,               // one per WeaponId
    MESH_HAT_CAP = MESH_WEAP0 + WP_COUNT,
    MESH_HAT_BEANIE, MESH_HAT_SUN, MESH_HAT_COWBOY, MESH_HAT_HELMET,
    MESH_SHADES, MESH_AVIATORS,
    MESH_MARKER,              // mission marker: open glowing cylinder
    MESH_ARROW,               // floating chevron
    MESH_PICK_HEALTH, MESH_PICK_ARMOR, MESH_PICK_AMMO, MESH_PICK_CASH,
    MESH_PONYTAIL, MESH_AFRO,
    MESH_BIKE_BODY,
    MESH_EXTRA_TOTAL
};

// superellipsoid: sphere vertices pushed toward a box (e < 1 = boxier)
static void mb_superellipsoid(MeshBuilder* b, v3 c, v3 r, float e, int seg, int rings, u32 col) {
    u32 base = (u32)b->v.count;
    for (int j = 0; j <= rings; j++) {
        float t = PI * j / rings;
        float st = sinf(t), ct = cosf(t);
        for (int i = 0; i <= seg; i++) {
            float p = TAU * i / seg;
            float sp = sinf(p), cp = cosf(p);
            auto sgnpow = [](float v, float ex) { return signf(v) * powf(fabsf(v), ex); };
            v3 u = V3(sgnpow(st, e) * sgnpow(cp, e), sgnpow(ct, e), sgnpow(st, e) * sgnpow(sp, e));
            v3 pos = c + V3(u.x * r.x, u.y * r.y, u.z * r.z);
            // normal of the superquadric (gradient), approximated
            v3 n = V3(sgnpow(u.x, 2.0f / e - 1.0f) / r.x, sgnpow(u.y, 2.0f / e - 1.0f) / r.y, sgnpow(u.z, 2.0f / e - 1.0f) / r.z);
            n = norm(n);
            if (len2(n) < 0.5f) n = norm(V3(st * cp, ct, st * sp));
            mb_vert(b, pos, n, col);
        }
    }
    for (int j = 0; j < rings; j++)
        for (int i = 0; i < seg; i++) {
            u32 a = base + j * (seg + 1) + i, bb = a + seg + 1;
            b->idx.push(a); b->idx.push(a + 1); b->idx.push(bb);
            b->idx.push(a + 1); b->idx.push(bb + 1); b->idx.push(bb);
        }
}

// tapered limb with rounded ends, from y=0 (radius r0) to y=-1 (radius r1)
static void mb_limb(MeshBuilder* b, float r0, float r1, int seg, u32 col) {
    u32 base = (u32)b->v.count;
    // profile: (y, radius) pairs: top cap, body, bottom cap
    const int NP = 9;
    float py[NP], pr[NP];
    float capT = 0.12f, capB = 0.1f;
    for (int k = 0; k < 4; k++) {   // top cap (k=0 is the very top)
        float a = (PI * 0.5f) * (1.0f - k / 3.0f);
        py[k] = capT * sinf(a) * 0.9f;
        pr[k] = r0 * cosf(a) + 0.0001f;
    }
    py[4] = -0.5f; pr[4] = (r0 + r1) * 0.5f * 1.02f;
    for (int k = 0; k < 4; k++) {   // bottom cap
        float a = (PI * 0.5f) * (k / 3.0f);
        py[5 + k] = -1.0f - capB * sinf(a) * 0.9f;
        pr[5 + k] = r1 * cosf(a) + 0.0001f;
    }
    for (int j = 0; j < NP; j++) {
        // approximate normal from the profile slope
        float dy = (j < NP - 1 ? py[j + 1] : py[j]) - (j > 0 ? py[j - 1] : py[j]);
        float dr = (j < NP - 1 ? pr[j + 1] : pr[j]) - (j > 0 ? pr[j - 1] : pr[j]);
        for (int i = 0; i <= seg; i++) {
            float a = TAU * i / seg;
            v3 d = V3(cosf(a), 0, sinf(a));
            v3 n = norm(d * (-dy) + V3(0, dr, 0));
            if (j == 0) n = V3(0, 1, 0);
            if (j == NP - 1) n = V3(0, -1, 0);
            mb_vert(b, d * pr[j] + V3(0, py[j], 0), n, col);
        }
    }
    for (int j = 0; j < NP - 1; j++)
        for (int i = 0; i < seg; i++) {
            u32 a = base + j * (seg + 1) + i, bb = a + seg + 1;
            b->idx.push(a); b->idx.push(a + 1); b->idx.push(bb);
            b->idx.push(a + 1); b->idx.push(bb + 1); b->idx.push(bb);
        }
}

static void build_weapon_mesh(MeshBuilder* b, int w) {
    u32 metal = vcol(0x26272B, MAT_METAL), dark = vcol(0x141416, MAT_PLAIN), wood = vcol(0x7A4A28, MAT_WOOD);
    u32 olive = vcol(0x4E5A32, MAT_PLAIN), steel = vcol(0x9AA0A6, MAT_METAL);
    // origin = right hand grip, barrel along -z, y up
    switch (w) {
        case WP_BAT:
            mb_cyl_between(b, V3(0, -0.08f, 0), V3(0, 0.75f, 0), 0.018f, 0.04f, 8, vcol(0xC8A070, MAT_WOOD), true);
            mb_cylinder(b, V3(0, -0.1f, 0), 0.026f, 0.026f, 0.03f, 8, dark, true, true);
            break;
        case WP_PISTOL:
            mb_box(b, V3(0, 0.055f, -0.07f), V3(0.016f, 0.022f, 0.1f), metal);
            mb_box(b, V3(0, 0.0f, 0.0f), V3(0.014f, 0.06f, 0.025f), dark);
            mb_box(b, V3(0, 0.025f, -0.035f), V3(0.006f, 0.012f, 0.02f), dark);
            break;
        case WP_SMG:
            mb_box(b, V3(0, 0.06f, -0.1f), V3(0.022f, 0.035f, 0.16f), metal);
            mb_box(b, V3(0, -0.02f, -0.02f), V3(0.014f, 0.06f, 0.022f), dark);
            mb_box(b, V3(0, -0.04f, -0.12f), V3(0.012f, 0.08f, 0.018f), dark);
            mb_cyl_between(b, V3(0, 0.065f, -0.26f), V3(0, 0.065f, -0.34f), 0.012f, 0.012f, 6, dark, true);
            mb_box(b, V3(0, 0.05f, 0.12f), V3(0.01f, 0.025f, 0.08f), dark);
            break;
        case WP_SHOTGUN:
            mb_box(b, V3(0, 0.06f, -0.12f), V3(0.022f, 0.035f, 0.14f), metal);
            mb_cyl_between(b, V3(0, 0.075f, -0.25f), V3(0, 0.075f, -0.72f), 0.016f, 0.016f, 8, metal, true);
            mb_cyl_between(b, V3(0, 0.045f, -0.3f), V3(0, 0.045f, -0.55f), 0.022f, 0.022f, 8, wood, true);
            mb_box(b, V3(0, 0.0f, 0.0f), V3(0.014f, 0.055f, 0.025f), wood);
            mb_hexa_pts(b, V3(-0.02f, 0.02f, 0.02f), V3(0.02f, 0.02f, 0.02f), V3(0.02f, -0.06f, 0.3f), V3(-0.02f, -0.06f, 0.3f),
                        V3(-0.02f, 0.08f, 0.02f), V3(0.02f, 0.08f, 0.02f), V3(0.02f, 0.05f, 0.3f), V3(-0.02f, 0.05f, 0.3f), wood);
            break;
        case WP_RIFLE:
            mb_box(b, V3(0, 0.06f, -0.12f), V3(0.022f, 0.04f, 0.17f), metal);
            mb_cyl_between(b, V3(0, 0.07f, -0.29f), V3(0, 0.07f, -0.6f), 0.012f, 0.012f, 6, dark, true);
            mb_box(b, V3(0, 0.065f, -0.37f), V3(0.02f, 0.03f, 0.09f), dark);
            mb_box(b, V3(0, 0.0f, 0.0f), V3(0.014f, 0.055f, 0.022f), dark);
            mb_hexa_pts(b, V3(-0.01f, 0.03f, -0.1f), V3(0.01f, 0.03f, -0.1f), V3(0.01f, 0.03f, -0.05f), V3(-0.01f, 0.03f, -0.05f),
                        V3(-0.01f, -0.12f, -0.12f), V3(0.01f, -0.12f, -0.12f), V3(0.01f, -0.12f, -0.06f), V3(-0.01f, -0.12f, -0.06f), dark);
            mb_box(b, V3(0, 0.05f, 0.14f), V3(0.016f, 0.04f, 0.11f), dark);
            mb_box(b, V3(0, 0.115f, -0.1f), V3(0.008f, 0.012f, 0.06f), dark);
            break;
        case WP_SNIPER:
            mb_box(b, V3(0, 0.06f, -0.1f), V3(0.022f, 0.035f, 0.16f), olive);
            mb_cyl_between(b, V3(0, 0.07f, -0.26f), V3(0, 0.07f, -0.95f), 0.012f, 0.009f, 6, dark, true);
            mb_cyl_between(b, V3(0, 0.13f, -0.02f), V3(0, 0.13f, -0.3f), 0.022f, 0.022f, 8, dark, true);
            mb_box(b, V3(0, 0.0f, 0.0f), V3(0.014f, 0.055f, 0.022f), olive);
            mb_box(b, V3(0, 0.045f, 0.16f), V3(0.018f, 0.05f, 0.13f), olive);
            break;
        case WP_RPG:
            mb_cyl_between(b, V3(0, 0.13f, 0.45f), V3(0, 0.13f, -0.65f), 0.055f, 0.055f, 10, olive, true);
            mb_cyl_between(b, V3(0, 0.13f, -0.65f), V3(0, 0.13f, -0.95f), 0.05f, 0.0f, 10, vcol(0x5A6B3A, MAT_PLAIN), false);
            mb_box(b, V3(0, 0.03f, 0.0f), V3(0.014f, 0.06f, 0.025f), dark);
            mb_box(b, V3(0, 0.05f, -0.3f), V3(0.014f, 0.05f, 0.025f), dark);
            mb_box(b, V3(-0.07f, 0.17f, -0.1f), V3(0.02f, 0.03f, 0.05f), dark);
            break;
        case WP_GRENADE:
            mb_sphere(b, V3(0, 0, 0), V3(0.045f, 0.055f, 0.045f), 8, 6, olive);
            mb_cylinder(b, V3(0, 0.05f, 0), 0.015f, 0.015f, 0.025f, 6, steel, true, true);
            mb_box(b, V3(0.02f, 0.04f, 0), V3(0.006f, 0.035f, 0.01f), steel);
            break;
        default: break;
    }
}

static void build_extra_meshes() {
    MeshBuilder b;
    mb_reset(&b);
    mb_limb(&b, 1.0f, 0.85f, 10, rgba8(255, 255, 255, 0));
    g_mesh[MESH_LIMB] = mb_build(&b); mb_reset(&b);
    mb_superellipsoid(&b, V3(0, 0, 0), V3(1, 1, 1), 0.45f, 14, 10, rgba8(255, 255, 255, 0));
    g_mesh[MESH_RBOX] = mb_build(&b); mb_reset(&b);
    {
        // head: egg shape, slightly narrower chin, tiny nose
        u32 skin = rgba8(255, 255, 255, MAT_SKIN);
        mb_superellipsoid(&b, V3(0, 0.05f, 0), V3(0.92f, 1.0f, 0.98f), 0.85f, 14, 10, skin);
        mb_superellipsoid(&b, V3(0, -0.45f, -0.18f), V3(0.62f, 0.45f, 0.7f), 0.8f, 10, 6, skin);   // jaw
        mb_box(&b, V3(0, -0.12f, -0.98f), V3(0.1f, 0.2f, 0.12f), skin);                            // nose
        mb_box(&b, V3(-0.95f, -0.05f, 0.05f), V3(0.08f, 0.2f, 0.14f), skin);                        // ears
        mb_box(&b, V3(0.95f, -0.05f, 0.05f), V3(0.08f, 0.2f, 0.14f), skin);
    }
    g_mesh[MESH_HEAD] = mb_build(&b); mb_reset(&b);
    for (int w = 0; w < WP_COUNT; w++) {
        build_weapon_mesh(&b, w);
        if (b.v.count == 0) mb_box(&b, V3(0, 0, 0), V3(0.001f, 0.001f, 0.001f), 0);
        g_mesh[MESH_WEAP0 + w] = mb_build(&b); mb_reset(&b);
    }
    // hats (white, tinted per instance; origin = top of the head, unit = head radius-ish meters)
    {
        u32 c = rgba8(255, 255, 255, MAT_CLOTH);
        mb_superellipsoid(&b, V3(0, 0.0f, 0), V3(0.135f, 0.08f, 0.145f), 0.9f, 12, 6, c);
        mb_box(&b, V3(0, -0.02f, -0.17f), V3(0.11f, 0.008f, 0.08f), c);   // visor
        g_mesh[MESH_HAT_CAP] = mb_build(&b); mb_reset(&b);
        mb_superellipsoid(&b, V3(0, 0.01f, 0.005f), V3(0.135f, 0.1f, 0.14f), 0.85f, 12, 6, c);
        mb_cylinder(&b, V3(0, -0.07f, 0.005f), 0.14f, 0.14f, 0.04f, 12, c, false, true);
        g_mesh[MESH_HAT_BEANIE] = mb_build(&b); mb_reset(&b);
        mb_cylinder(&b, V3(0, -0.04f, 0), 0.3f, 0.3f, 0.012f, 16, c, true, true);
        mb_superellipsoid(&b, V3(0, 0.03f, 0), V3(0.13f, 0.07f, 0.14f), 0.7f, 12, 6, c);
        g_mesh[MESH_HAT_SUN] = mb_build(&b); mb_reset(&b);
        mb_cylinder(&b, V3(0, -0.04f, 0), 0.26f, 0.22f, 0.015f, 14, c, true, true);
        mb_superellipsoid(&b, V3(0, 0.05f, 0), V3(0.13f, 0.09f, 0.16f), 0.6f, 12, 6, c);
        mb_box(&b, V3(-0.24f, -0.015f, 0), V3(0.03f, 0.03f, 0.18f), c);
        mb_box(&b, V3(0.24f, -0.015f, 0), V3(0.03f, 0.03f, 0.18f), c);
        g_mesh[MESH_HAT_COWBOY] = mb_build(&b); mb_reset(&b);
        mb_superellipsoid(&b, V3(0, -0.03f, 0.01f), V3(0.165f, 0.15f, 0.175f), 0.9f, 14, 8, rgba8(255, 255, 255, MAT_PAINT));
        mb_box(&b, V3(0, -0.05f, -0.15f), V3(0.12f, 0.05f, 0.03f), vcol(0x202428, MAT_GLASS));
        g_mesh[MESH_HAT_HELMET] = mb_build(&b); mb_reset(&b);
    }
    // glasses (origin = eye line center)
    {
        u32 lens = vcol(0x101418, MAT_GLASS), frame = vcol(0x101010, MAT_PLAIN);
        mb_box(&b, V3(-0.05f, 0, 0), V3(0.042f, 0.02f, 0.006f), lens);
        mb_box(&b, V3(0.05f, 0, 0), V3(0.042f, 0.02f, 0.006f), lens);
        mb_box(&b, V3(0, 0.012f, 0), V3(0.1f, 0.006f, 0.008f), frame);
        mb_box(&b, V3(-0.1f, 0.01f, 0.06f), V3(0.004f, 0.005f, 0.06f), frame);
        mb_box(&b, V3(0.1f, 0.01f, 0.06f), V3(0.004f, 0.005f, 0.06f), frame);
        g_mesh[MESH_SHADES] = mb_build(&b); mb_reset(&b);
        u32 gold = vcol(0xD4AF37, MAT_METAL), mirror = vcol(0x6A88A8, MAT_GLASS);
        mb_box(&b, V3(-0.048f, -0.004f, 0), V3(0.04f, 0.026f, 0.005f), mirror);
        mb_box(&b, V3(0.048f, -0.004f, 0), V3(0.04f, 0.026f, 0.005f), mirror);
        mb_box(&b, V3(0, 0.02f, 0), V3(0.095f, 0.004f, 0.006f), gold);
        mb_box(&b, V3(-0.1f, 0.012f, 0.06f), V3(0.003f, 0.004f, 0.06f), gold);
        mb_box(&b, V3(0.1f, 0.012f, 0.06f), V3(0.003f, 0.004f, 0.06f), gold);
        g_mesh[MESH_AVIATORS] = mb_build(&b); mb_reset(&b);
    }
    // mission marker: open cylinder with gradient handled by the neon material
    {
        u32 c = rgba8(255, 255, 255, MAT_NEON);
        for (int i = 0; i < 24; i++) {
            float a0 = TAU * i / 24, a1 = TAU * (i + 1) / 24;
            v3 p0 = V3(cosf(a0), 0, sinf(a0)), p1 = V3(cosf(a1), 0, sinf(a1));
            mb_quad(&b, p0, p1, p1 + V3(0, 0.06f, 0), p0 + V3(0, 0.06f, 0), c);
            mb_quad(&b, p1, p0, p0 + V3(0, 0.06f, 0), p1 + V3(0, 0.06f, 0), c);
        }
        g_mesh[MESH_MARKER] = mb_build(&b); mb_reset(&b);
        // chevron arrow pointing down
        mb_hexa_pts(&b, V3(-0.5f, 0.5f, -0.08f), V3(0.5f, 0.5f, -0.08f), V3(0.5f, 0.5f, 0.08f), V3(-0.5f, 0.5f, 0.08f),
                    V3(-0.5f, 0.75f, -0.08f), V3(0.5f, 0.75f, -0.08f), V3(0.5f, 0.75f, 0.08f), V3(-0.5f, 0.75f, 0.08f), c);
        mb_hexa_pts(&b, V3(-0.08f, -0.2f, -0.08f), V3(0.08f, -0.2f, -0.08f), V3(0.08f, -0.2f, 0.08f), V3(-0.08f, -0.2f, 0.08f),
                    V3(-0.55f, 0.45f, -0.08f), V3(0.55f, 0.45f, -0.08f), V3(0.55f, 0.45f, 0.08f), V3(-0.55f, 0.45f, 0.08f), c);
        g_mesh[MESH_ARROW] = mb_build(&b); mb_reset(&b);
    }
    // pickups
    {
        u32 white = vcol(0xF4F4F4, MAT_PLAIN), red = vcol(0xE02030, MAT_NEON);
        mb_box(&b, V3(0, 0, 0), V3(0.3f, 0.22f, 0.12f), white);
        mb_box(&b, V3(0, 0, -0.125f), V3(0.18f, 0.05f, 0.01f), red);
        mb_box(&b, V3(0, 0, -0.125f), V3(0.05f, 0.18f, 0.01f), red);
        mb_box(&b, V3(0, 0, 0.125f), V3(0.18f, 0.05f, 0.01f), red);
        mb_box(&b, V3(0, 0, 0.125f), V3(0.05f, 0.18f, 0.01f), red);
        mb_box(&b, V3(0, 0.26f, 0), V3(0.1f, 0.03f, 0.03f), vcol(0x303030, MAT_PLAIN));
        g_mesh[MESH_PICK_HEALTH] = mb_build(&b); mb_reset(&b);
        u32 vest = vcol(0x2B4A80, MAT_CLOTH), strap = vcol(0x111111, MAT_PLAIN);
        mb_superellipsoid(&b, V3(0, 0, 0), V3(0.3f, 0.36f, 0.12f), 0.4f, 12, 8, vest);
        mb_box(&b, V3(0, 0.05f, -0.12f), V3(0.31f, 0.03f, 0.01f), strap);
        mb_box(&b, V3(0, -0.15f, -0.12f), V3(0.31f, 0.03f, 0.01f), strap);
        g_mesh[MESH_PICK_ARMOR] = mb_build(&b); mb_reset(&b);
        u32 box = vcol(0x4E5A32, MAT_PLAIN), brass = vcol(0xD4AF37, MAT_METAL);
        mb_box(&b, V3(0, 0, 0), V3(0.3f, 0.15f, 0.18f), box);
        mb_box(&b, V3(0, 0.16f, 0), V3(0.08f, 0.02f, 0.02f), vcol(0x202020, MAT_PLAIN));
        for (int i = 0; i < 4; i++) mb_cylinder(&b, V3(-0.15f + i * 0.1f, 0.15f, 0.1f), 0.018f, 0.012f, 0.08f, 6, brass, true, true);
        g_mesh[MESH_PICK_AMMO] = mb_build(&b); mb_reset(&b);
        u32 green = vcol(0x3DBB5A, MAT_PLAIN), band = vcol(0xF0E6C8, MAT_PLAIN);
        mb_box(&b, V3(0, 0, 0), V3(0.24f, 0.06f, 0.12f), green);
        mb_box(&b, V3(0, 0, 0), V3(0.05f, 0.065f, 0.125f), band);
        g_mesh[MESH_PICK_CASH] = mb_build(&b); mb_reset(&b);
    }
    // hair pieces
    {
        u32 c = rgba8(255, 255, 255, MAT_CLOTH);
        mb_limb(&b, 0.05f, 0.025f, 8, c);
        g_mesh[MESH_PONYTAIL] = mb_build(&b); mb_reset(&b);
        mb_superellipsoid(&b, V3(0, 0, 0), V3(1, 1, 1), 1.0f, 12, 8, c);
        // little bumps for texture
        for (int i = 0; i < 18; i++) {
            float a = i * 2.39996f, y = 1.0f - (i + 0.5f) / 18.0f * 1.6f;
            float r = sqrtf(maxf(0.0f, 1.0f - y * y));
            mb_sphere(&b, V3(cosf(a) * r * 0.95f, y * 0.95f, sinf(a) * r * 0.95f), V3(0.22f, 0.22f, 0.22f), 5, 3, c);
        }
        g_mesh[MESH_AFRO] = mb_build(&b); mb_reset(&b);
    }
    // motorbike body (y=0 = ground, wheels rendered separately)
    {
        u32 paint = vcol(0xFFFFFF, MAT_PAINT), dark = vcol(0x1A1A1C, MAT_PLAIN), metal = vcol(0xA8ACB0, MAT_METAL), seat = vcol(0x151515, MAT_CLOTH);
        // frame & tank
        mb_superellipsoid(&b, V3(0, 0.82f, -0.12f), V3(0.17f, 0.13f, 0.32f), 0.6f, 12, 8, paint);
        mb_hexa_pts(&b, V3(-0.16f, 0.5f, -0.45f), V3(0.16f, 0.5f, -0.45f), V3(0.16f, 0.45f, 0.35f), V3(-0.16f, 0.45f, 0.35f),
                    V3(-0.16f, 0.78f, -0.4f), V3(0.16f, 0.78f, -0.4f), V3(0.16f, 0.72f, 0.4f), V3(-0.16f, 0.72f, 0.4f), dark);
        // seat & tail
        mb_superellipsoid(&b, V3(0, 0.86f, 0.3f), V3(0.15f, 0.05f, 0.25f), 0.5f, 10, 6, seat);
        mb_hexa_pts(&b, V3(-0.12f, 0.78f, 0.45f), V3(0.12f, 0.78f, 0.45f), V3(0.04f, 0.88f, 0.85f), V3(-0.04f, 0.88f, 0.85f),
                    V3(-0.12f, 0.9f, 0.45f), V3(0.12f, 0.9f, 0.45f), V3(0.04f, 0.95f, 0.85f), V3(-0.04f, 0.95f, 0.85f), paint);
        // fairing
        mb_hexa_pts(&b, V3(-0.2f, 0.62f, -0.75f), V3(0.2f, 0.62f, -0.75f), V3(0.2f, 0.62f, -0.4f), V3(-0.2f, 0.62f, -0.4f),
                    V3(-0.14f, 1.08f, -0.62f), V3(0.14f, 1.08f, -0.62f), V3(0.16f, 0.95f, -0.38f), V3(-0.16f, 0.95f, -0.38f), paint);
        mb_box(&b, V3(0, 1.1f, -0.58f), V3(0.11f, 0.06f, 0.015f), vcol(0x8FB0C8, MAT_GLASS));
        mb_box(&b, V3(0, 0.85f, -0.77f), V3(0.07f, 0.04f, 0.01f), vcol(0xFFF6E0, MAT_HEADLIGHT));
        mb_box(&b, V3(0, 0.88f, 0.86f), V3(0.05f, 0.02f, 0.01f), vcol(0xFF2010, MAT_BRAKE));
        // forks & swingarm
        mb_cyl_between(&b, V3(-0.09f, 0.95f, -0.55f), V3(-0.08f, 0.33f, -0.72f), 0.025f, 0.025f, 6, metal, false);
        mb_cyl_between(&b, V3(0.09f, 0.95f, -0.55f), V3(0.08f, 0.33f, -0.72f), 0.025f, 0.025f, 6, metal, false);
        mb_cyl_between(&b, V3(-0.1f, 0.5f, 0.2f), V3(-0.1f, 0.33f, 0.68f), 0.03f, 0.03f, 6, dark, false);
        mb_cyl_between(&b, V3(0.1f, 0.5f, 0.2f), V3(0.1f, 0.33f, 0.68f), 0.03f, 0.03f, 6, dark, false);
        // handlebars + exhaust
        mb_cyl_between(&b, V3(-0.32f, 1.02f, -0.48f), V3(0.32f, 1.02f, -0.48f), 0.018f, 0.018f, 6, dark, true);
        mb_cyl_between(&b, V3(0.16f, 0.42f, 0.0f), V3(0.18f, 0.6f, 0.75f), 0.05f, 0.06f, 8, metal, true);
        mb_box(&b, V3(0, 0.45f, -0.1f), V3(0.13f, 0.12f, 0.18f), vcol(0x3A3C40, MAT_METAL));
    }
    g_mesh[MESH_BIKE_BODY] = mb_build(&b); mb_reset(&b);
    g_mesh[MESH_VEH0 + VT_BIKE] = g_mesh[MESH_BIKE_BODY];
    mb_free(&b);
}
