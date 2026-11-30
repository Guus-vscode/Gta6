// =====================================================================
//  NEON PALMS - people.cpp
//  Procedural low-poly humans (instanced rounded parts), clothing,
//  weapons in hand, animation, the player
//  character controller (walk/run/jump/swim/parachute/ragdoll) and
//  pedestrian AI.
// =====================================================================

enum CharState {
    CS_WALK, CS_AIR, CS_SWIM, CS_RAGDOLL, CS_PARACHUTE, CS_IN_VEHICLE, CS_DEAD, CS_SIT, CS_DANCE, CS_LIE
};

enum TopStyle { TOP_TEE, TOP_TANK, TOP_SHIRT, TOP_JACKET, TOP_HOODIE, TOP_FLORAL, TOP_SUIT, TOP_SWIM, TOP_COUNT };
enum BottomStyle { BOT_PANTS, BOT_SHORTS, BOT_SKIRT, BOT_SWIM, BOT_COUNT };
enum HatStyle { HAT_NONE, HAT_CAP, HAT_BEANIE, HAT_SUN, HAT_COWBOY, HAT_HELMET, HAT_COUNT };
enum HairStyle { HAIR_SHORT, HAIR_LONG, HAIR_BALD, HAIR_BUZZ, HAIR_PONY, HAIR_BUN, HAIR_AFRO, HAIR_BOB, HAIR_COUNT };
enum ShoeStyle { SHOE_SNEAKER, SHOE_BOOT, SHOE_SANDAL, SHOE_COUNT };
enum Pose { POSE_NONE, POSE_PHONE, POSE_CHAT, POSE_CROSSED, POSE_HIPS, POSE_WAVE, POSE_SIT_GROUND, POSE_SUNBATHE, POSE_SUNBATHE_HANDS, POSE_CHEER, POSE_VOLLEY, POSE_TABLE };
enum Held { HELD_NONE, HELD_PHONE, HELD_BAG, HELD_BRIEFCASE, HELD_COFFEE, HELD_SURFBOARD, HELD_SUITCASE, HELD_BALL, HELD_UMBRELLA };

struct Look {
    u32 skin, hair, shirt, pants, shoes;
    float height;    // scale
    float bulk;
    int hairStyle;
    u8 female, top, bottom, hat, glasses, beard, shoeStyle, pad0;
    u32 jacket;      // outer layer / pattern color
    u32 hatCol;
};

struct Character {
    v3 pos;          // feet
    v3 vel;
    float yaw;
    int state;
    float animPhase;
    float animSpeed;
    float stateTime;
    quat tumble;     // ragdoll orientation
    v3 tumbleW;
    float health;
    bool onGround;
    float groundY;
    float fallStartY;
    Look look;
    float aim;       // 0..1 aiming pose blend
    float lean;
    // combat / presentation
    int weapon;      // WeaponId shown in the hands
    float aimPitch;  // radians, + = up
    float attackT;   // melee / throw animation (counts down from 1)
    float reloadT;   // reload animation (counts down from 1)
    float recoil;    // recent shot kick (decays)
    float armor;
    bool riding;     // on a motorbike
    float bikeLean;
    bool seated;     // in an open car (rendered sitting)
    quat seatQ;
    // ambient life
    u8 pose;         // Pose
    u8 held;         // Held item
    u8 heldCol;      // palette index for held items
    u8 elder;        // older person: stoops a little, shorter steps, may use a cane
    float poseT;     // animation clock for gestures
    float headYaw;   // head turned left/right relative to the body (looks at the player)
};

static const u32 SKINS[] = {0xF1C27D, 0xE0AC69, 0xC68642, 0x8D5524, 0xFFDBAC, 0x6B4226, 0xD7A06A};
static const u32 HAIRS[] = {0x1A1110, 0x3B2414, 0x7A4A21, 0xC8A04F, 0x0D0D0D, 0xA33A1F, 0x7F7F7F};
static const u32 SHIRTS[] = {0xE8E8E8, 0xD93A3A, 0x2E86DE, 0xF5B041, 0x58D68D, 0xAF7AC5, 0xF06292, 0x1ABC9C, 0x34495E, 0xFDFEFE, 0xFF8C42, 0x48C9B0};
static const u32 PANTS[] = {0x2C3E50, 0x34495E, 0x5D4037, 0xD6C7A1, 0x1C1C1C, 0x3E6E9E, 0xEEEEEE, 0x7B6D5A};

static Look look_base() {
    Look l;
    memset(&l, 0, sizeof(l));
    l.skin = 0xE0AC69; l.hair = 0x1A1110; l.shirt = 0xE8E8E8; l.pants = 0x2C3E50; l.shoes = 0x202020;
    l.height = 1.0f; l.bulk = 1.0f;
    l.jacket = 0x34495E; l.hatCol = 0x202020;
    return l;
}

static Look random_look(Rng* r) {
    Look l = look_base();
    l.female = rng_chance(r, 0.48f) ? 1 : 0;
    l.skin = SKINS[rng_int(r, ARRAY_COUNT(SKINS))];
    l.hair = HAIRS[rng_int(r, ARRAY_COUNT(HAIRS))];
    l.shirt = SHIRTS[rng_int(r, ARRAY_COUNT(SHIRTS))];
    l.pants = PANTS[rng_int(r, ARRAY_COUNT(PANTS))];
    l.shoes = rng_chance(r, 0.5f) ? 0x202020 : 0xF0F0F0;
    l.height = l.female ? rng_range(r, 0.9f, 1.02f) : rng_range(r, 0.95f, 1.08f);
    l.bulk = l.female ? rng_range(r, 0.88f, 1.05f) : rng_range(r, 0.92f, 1.22f);
    static const u8 maleHair[] = {HAIR_SHORT, HAIR_SHORT, HAIR_BUZZ, HAIR_BALD, HAIR_AFRO, HAIR_LONG};
    static const u8 femHair[] = {HAIR_LONG, HAIR_PONY, HAIR_BUN, HAIR_BOB, HAIR_AFRO, HAIR_LONG};
    l.hairStyle = l.female ? femHair[rng_int(r, 6)] : maleHair[rng_int(r, 6)];
    float tr = rng_f(r);
    l.top = tr < 0.4f ? TOP_TEE : tr < 0.55f ? TOP_TANK : tr < 0.7f ? TOP_SHIRT : tr < 0.8f ? TOP_FLORAL : tr < 0.9f ? TOP_HOODIE : TOP_JACKET;
    float br = rng_f(r);
    l.bottom = br < 0.55f ? BOT_PANTS : (l.female && br < 0.75f) ? BOT_SKIRT : BOT_SHORTS;
    l.jacket = PASTELS[rng_int(r, 10)];
    if (l.top == TOP_JACKET || l.top == TOP_HOODIE) l.jacket = SHIRTS[rng_int(r, ARRAY_COUNT(SHIRTS))];
    float hr = rng_f(r);
    l.hat = hr < 0.12f ? HAT_CAP : hr < 0.16f ? HAT_SUN : hr < 0.19f ? HAT_BEANIE : HAT_NONE;
    l.hatCol = SHIRTS[rng_int(r, ARRAY_COUNT(SHIRTS))];
    l.glasses = rng_chance(r, 0.2f) ? (u8)(1 + rng_int(r, 2)) : 0;
    l.beard = (!l.female && rng_chance(r, 0.25f)) ? 1 : 0;
    l.shoeStyle = l.bottom == BOT_SHORTS && rng_chance(r, 0.4f) ? SHOE_SANDAL : SHOE_SNEAKER;
    return l;
}

// ---------------------------------------------------------------------
//  Rendering a character
// ---------------------------------------------------------------------
struct Bone { v3 p; quat q; };

static inline v3 bone_pt(const Bone& b, v3 local) { return b.p + qrot(b.q, local); }

static void add_part(const Bone& root, v3 localCenter, quat localRot, v3 size, u32 color, int mat = MAT_PLAIN) {
    v3 p = root.p + qrot(root.q, localCenter);
    quat q = root.q * localRot;
    dyn_add(MESH_BOX_CENTER, inst_make(p, q, size, V4(hex3(color), 1), V4((float)mat, 0, 0, 0)));
}

// rounded box part (half extents he)
static void add_rbox(const Bone& root, v3 c, quat q, v3 he, u32 color, int mat = MAT_CLOTH) {
    dyn_add(MESH_RBOX, inst_make(bone_pt(root, c), root.q * q, he, V4(hex3(color), 1), V4((float)mat, 0, 0, 0)));
}

// capsule limb between two root-space points
static void add_seg(const Bone& root, v3 a, v3 b, float r, u32 color, int mat = MAT_CLOTH) {
    v3 d = b - a;
    float L = len(d);
    if (L < 1e-4f) return;
    quat q = qfrom_to(V3(0, -1, 0), d / L);
    dyn_add(MESH_LIMB, inst_make(bone_pt(root, a), root.q * q, V3(r, L, r), V4(hex3(color), 1), V4((float)mat, 0, 0, 0)));
}

static void add_sphere(const Bone& root, v3 c, v3 r, u32 color, int mat = MAT_PLAIN) {
    dyn_add(MESH_SPHERE, inst_make(bone_pt(root, c), root.q, r, V4(hex3(color), 1), V4((float)mat, 0, 0, 0)));
}

// legacy helper kept for props that still use boxes
static void add_limb(const Bone& root, v3 j, quat r, float len, float thick, u32 color, v3* endOut = 0) {
    v3 c = j + qrot(r, V3(0, -len * 0.5f, 0));
    add_part(root, c, r, V3(thick, len, thick), color);
    if (endOut) *endOut = j + qrot(r, V3(0, -len, 0));
}

// two-bone IK in root space: returns the elbow/knee position
static v3 ik_two_bone(v3 a, v3 target, float l1, float l2, v3 hint) {
    v3 d = target - a;
    float dl = len(d);
    float maxL = (l1 + l2) * 0.999f;
    if (dl > maxL) { d = d * (maxL / dl); dl = maxL; }
    if (dl < 1e-4f) return a + hint * l1;
    v3 dn = d / dl;
    float cosA = clampf((l1 * l1 + dl * dl - l2 * l2) / (2 * l1 * dl), -1, 1);
    float sinA = sqrtf(maxf(0.0f, 1 - cosA * cosA));
    v3 h = norm(hint - dn * dot(hint, dn));
    if (len2(h) < 1e-6f) h = norm(cross(dn, V3(1, 0, 0)));
    return a + dn * (cosA * l1) + h * (sinA * l1);
}

static inline u32 shade_col(u32 c, float k) {
    v3 v = hex3(c) * k;
    int r = (int)(saturate(v.x) * 255.0f), g = (int)(saturate(v.y) * 255.0f), b = (int)(saturate(v.z) * 255.0f);
    return ((u32)r << 16) | ((u32)g << 8) | (u32)b;
}

static void draw_weapon(const Bone& root, int w, v3 grip, v3 fwd, v3 up) {
    if (w <= WP_FIST || w >= WP_COUNT) return;
    quat q = qlook(fwd, up);
    dyn_add(MESH_WEAP0 + w, inst_make(bone_pt(root, grip), root.q * q, V3(1, 1, 1), V4(1, 1, 1, 1), V4(0, 0, 0, 0)));
}

static void character_render(const Character& c, float timeNow) {
    if (c.state == CS_IN_VEHICLE && !c.riding && !c.seated) return;
    const Look& L = c.look;
    float s = L.height;
    bool fem = L.female != 0;
    float bw = L.bulk * (fem ? 0.9f : 1.0f);
    Bone root;
    root.p = c.pos;
    root.q = qyaw(c.yaw);
    float ph = c.animPhase;
    float spd = c.animSpeed;  // 0 idle .. 1 walk .. 2 run
    float hipA = 0, kneeA = 0, hipB = 0, kneeB = 0, armA = 0, armB = 0, elbowA = 0.15f, elbowB = 0.15f;
    float bob = 0, torsoPitch = 0, torsoTwist = 0, torsoRoll = 0;
    float armSpread = 0.1f;
    bool horizontal = false;
    float headPitch = 0;
    if (c.state == CS_WALK || c.state == CS_AIR) {
        float amp = minf(spd, 1.0f) * 0.55f + maxf(spd - 1.0f, 0.0f) * 0.35f;
        if (c.elder) amp *= 0.72f;
        hipA = sinf(ph) * amp;
        hipB = -hipA;
        kneeA = maxf(0.0f, -sinf(ph + 0.9f)) * amp * 1.6f + 0.05f;
        kneeB = maxf(0.0f, sinf(ph + 0.9f)) * amp * 1.6f + 0.05f;
        armA = -sinf(ph) * amp * 0.9f;
        armB = -armA;
        elbowA = elbowB = 0.2f + amp * 0.7f;
        bob = fabsf(cosf(ph)) * amp * 0.06f - amp * 0.02f;
        torsoPitch = (spd > 1.2f ? 0.16f : 0.03f * spd) + (c.elder ? 0.13f : 0.0f);
        torsoTwist = sinf(ph) * amp * 0.12f;
        torsoRoll = cosf(ph) * amp * (fem ? 0.07f : 0.035f);   // weight shifts from foot to foot
        if (spd < 0.05f) {
            float br = sinf(timeNow * 1.7f + c.yaw) * 0.02f;
            armA = br;
            armB = -br;
            bob = sinf(timeNow * 1.7f + c.yaw) * 0.004f;
        }
        if (c.state == CS_AIR) {
            hipA = 0.5f; hipB = -0.2f; kneeA = 0.9f; kneeB = 0.5f; armA = -0.6f; armB = -0.8f; armSpread = 0.5f;
        }
    } else if (c.state == CS_SWIM) {
        horizontal = true;
        hipA = sinf(ph * 2.0f) * 0.3f;
        hipB = -hipA;
        armA = ph;
        armB = ph + PI;
        elbowA = elbowB = 0.3f;
        headPitch = 0.75f;     // lift the head to look where you swim
    } else if (c.state == CS_PARACHUTE) {
        armA = -2.6f; armB = -2.6f; armSpread = 0.35f;
        hipA = 0.2f; hipB = 0.1f; kneeA = 0.3f; kneeB = 0.2f;
    } else if (c.state == CS_DANCE) {
        float t = timeNow * 6.0f + c.yaw * 3.0f;
        armA = -2.2f + sinf(t) * 0.6f; armB = -2.2f + cosf(t) * 0.6f; armSpread = 0.4f;
        hipA = sinf(t * 0.5f) * 0.25f; hipB = -hipA;
        bob = fabsf(sinf(t)) * 0.08f;
        torsoRoll = sinf(t * 0.5f) * 0.12f;
        elbowA = elbowB = 0.6f;
    } else if (c.state == CS_SIT) {
        if (c.pose == POSE_SIT_GROUND) {
            // on a towel: legs forward, leaning back on the hands
            hipA = 1.35f; hipB = 1.45f; kneeA = 0.25f; kneeB = 0.9f;
            bob = -0.84f;
            torsoPitch = -0.38f;
            armA = armB = 0.75f; elbowA = elbowB = 0.05f; armSpread = 0.35f;
        } else {
            hipA = hipB = 1.5f; kneeA = kneeB = 1.5f;
            bob = -0.45f + sinf(timeNow * 1.6f + c.yaw * 7.0f) * 0.003f;
            armA = armB = -0.5f; elbowA = elbowB = 0.6f;
            if (c.pose == POSE_PHONE) { headPitch = -0.45f; torsoPitch = 0.12f; }
            if (c.pose == POSE_TABLE) {
                torsoPitch = 0.08f + sinf(c.poseT * 0.4f + c.yaw * 3.0f) * 0.05f;
                headPitch = -0.12f;
                // feet a little apart and not perfectly symmetric
                kneeA = 1.42f; kneeB = 1.62f;
            }
        }
    }
    if (c.riding) {
        hipA = hipB = 1.15f; kneeA = kneeB = 1.6f;
        armA = armB = -1.25f; elbowA = elbowB = 0.5f; armSpread = 0.18f;
        torsoPitch = 0.45f;
        bob = -0.15f;
    }
    if (c.seated) {
        hipA = hipB = 1.45f; kneeA = kneeB = 1.3f;
        armA = armB = -1.05f; elbowA = elbowB = 0.55f; armSpread = 0.12f;
        bob = -0.45f;
        torsoPitch = -0.08f;
    }
    if (c.state == CS_RAGDOLL || c.state == CS_DEAD || c.state == CS_LIE) {
        // rotate the whole figure around the body center
        v3 center = c.pos + V3(0, 0.9f * s, 0);
        bool hasTumble = fabsf(c.tumble.w) < 0.9999f || c.state == CS_RAGDOLL;
        quat tq = hasTumble ? c.tumble : qyaw(c.yaw) * qaxis(V3(1, 0, 0), -PI * 0.5f);
        root.q = tq;
        root.p = center - qrot(tq, V3(0, 0.9f * s, 0));
        if (c.state != CS_RAGDOLL) root.p.y = c.pos.y + 0.15f;
        hipA = 0.3f; hipB = -0.4f; kneeA = 0.6f; kneeB = 0.2f; armA = -1.2f; armB = 0.8f; armSpread = 0.6f;
        elbowA = 0.5f; elbowB = 0.3f;
        if (c.state == CS_LIE && (c.pose == POSE_SUNBATHE || c.pose == POSE_SUNBATHE_HANDS)) {
            hipA = 0.02f; hipB = 0.35f; kneeA = 0.03f; kneeB = 0.7f;
            if (c.pose == POSE_SUNBATHE_HANDS) { armA = armB = -2.9f; elbowA = elbowB = 2.3f; armSpread = 0.55f; }
            else { armA = armB = 0.05f; elbowA = elbowB = 0.1f; armSpread = 0.22f; }
        }
    }
    if (horizontal) {
        root.q = qyaw(c.yaw) * qaxis(V3(1, 0, 0), -1.35f);
        root.p = c.pos + V3(0, 0.55f, 0) + qrot(qyaw(c.yaw), V3(0, 0, 0.5f));
    }
    if (c.riding) {
        root.q = qyaw(c.yaw) * qaxis(V3(0, 0, 1), -c.bikeLean);
    }
    if (c.seated) root.q = c.seatQ;

    // ---- palette ----
    u32 skin = L.skin, hairC = L.hair;
    u32 topC = L.shirt, outer = L.jacket, pantsC = L.pants, shoeC = L.shoes;
    bool sleevesLong = L.top == TOP_JACKET || L.top == TOP_HOODIE || L.top == TOP_SUIT;
    bool sleeveless = L.top == TOP_TANK || L.top == TOP_SWIM;
    u32 torsoOuter = (L.top == TOP_JACKET || L.top == TOP_HOODIE || L.top == TOP_SUIT || L.top == TOP_FLORAL) ? outer : topC;
    if (L.top == TOP_SWIM) torsoOuter = skin;

    float hipY = 0.93f * s + bob;
    float thighL = 0.45f * s, shinL = 0.44f * s;

    // ---- legs ----
    v3 hipLp = V3(-0.095f * bw, hipY, 0), hipRp = V3(0.095f * bw, hipY, 0);
    quat legRotA = qaxis(V3(1, 0, 0), hipA), legRotB = qaxis(V3(1, 0, 0), hipB);
    quat lowA = legRotA * qaxis(V3(1, 0, 0), -kneeA), lowB = legRotB * qaxis(V3(1, 0, 0), -kneeB);
    v3 kneeL = hipLp + qrot(legRotA, V3(0, -thighL, 0)), kneeR = hipRp + qrot(legRotB, V3(0, -thighL, 0));
    v3 ankL = kneeL + qrot(lowA, V3(0, -shinL, 0)), ankR = kneeR + qrot(lowB, V3(0, -shinL, 0));
    u32 thighC = (L.bottom == BOT_SWIM) ? skin : pantsC;
    u32 shinC = (L.bottom == BOT_PANTS) ? pantsC : skin;
    float thR = (fem ? 0.085f : 0.088f) * bw, shinR = 0.062f * bw;
    if (L.bottom == BOT_SKIRT) thighC = skin;
    add_seg(root, hipLp, kneeL, thR, thighC, thighC == skin ? MAT_SKIN : MAT_CLOTH);
    add_seg(root, hipRp, kneeR, thR, thighC, thighC == skin ? MAT_SKIN : MAT_CLOTH);
    add_seg(root, kneeL, ankL, shinR, shinC, shinC == skin ? MAT_SKIN : MAT_CLOTH);
    add_seg(root, kneeR, ankR, shinR, shinC, shinC == skin ? MAT_SKIN : MAT_CLOTH);
    if (L.bottom == BOT_SHORTS) {
        // shorts: a cuff of fabric over the upper thigh
        add_seg(root, hipLp, lerp(hipLp, kneeL, 0.75f), thR * 1.12f, pantsC);
        add_seg(root, hipRp, lerp(hipRp, kneeR, 0.75f), thR * 1.12f, pantsC);
    }
    // shoes
    {
        float shoeH = L.shoeStyle == SHOE_BOOT ? 0.07f : (L.shoeStyle == SHOE_SANDAL ? 0.02f : 0.045f);
        u32 sc = L.shoeStyle == SHOE_SANDAL ? 0x8A6A4A : shoeC;
        for (int side = 0; side < 2; side++) {
            v3 an = side == 0 ? ankL : ankR;
            quat lq = side == 0 ? lowA : lowB;
            // foot stays mostly flat: only follow the shin partially
            quat fq = qnlerp(qidentity(), lq, 0.35f);
            v3 fc = an + qrot(fq, V3(0, -0.05f, -0.07f));
            add_rbox(root, fc, fq, V3(0.055f, shoeH, 0.13f), sc, MAT_PLAIN);
            if (L.shoeStyle == SHOE_SANDAL) add_rbox(root, fc + qrot(fq, V3(0, 0.04f, -0.01f)), fq, V3(0.05f, 0.035f, 0.11f), skin, MAT_SKIN);
            if (L.shoeStyle == SHOE_BOOT) add_seg(root, an + V3(0, 0.1f, 0), an + V3(0, -0.04f, 0), shinR * 1.25f, sc, MAT_PLAIN);
        }
    }

    // ---- pelvis + torso ----
    add_rbox(root, V3(0, hipY + 0.03f, 0), qidentity(), V3((fem ? 0.165f : 0.155f) * bw, 0.085f, 0.1f * bw), L.bottom == BOT_SWIM ? pantsC : pantsC);
    if (L.bottom == BOT_SKIRT) {
        // flared skirt
        add_rbox(root, V3(0, hipY - 0.1f, -0.005f), qidentity(), V3(0.2f * bw, 0.13f, 0.15f * bw), pantsC);
    }
    quat torsoQ = qaxis(V3(0, 1, 0), torsoTwist) * qaxis(V3(1, 0, 0), -torsoPitch) * qaxis(V3(0, 0, 1), torsoRoll);
    v3 tb = V3(0, hipY + 0.1f, 0);
    auto T = [&](v3 lp) { return tb + qrot(torsoQ, lp * s); };
    // abdomen + chest
    float chestW = (fem ? 0.165f : 0.2f) * bw, waistW = (fem ? 0.13f : 0.155f) * bw;
    bool openFront = L.top == TOP_JACKET || L.top == TOP_SUIT;   // the shirt shows under an open jacket
    u32 bellyC = L.top == TOP_SWIM ? skin : (openFront ? topC : torsoOuter);
    add_rbox(root, T(V3(0, 0.1f, 0)), torsoQ, V3(waistW, 0.12f * s, 0.098f * bw), bellyC, L.top == TOP_SWIM ? MAT_SKIN : MAT_CLOTH);
    add_rbox(root, T(V3(0, 0.31f, 0.005f)), torsoQ, V3(chestW, 0.14f * s, 0.112f * bw), L.top == TOP_SWIM ? skin : torsoOuter, L.top == TOP_SWIM ? MAT_SKIN : MAT_CLOTH);
    if (L.top == TOP_SWIM && fem) add_rbox(root, T(V3(0, 0.31f, -0.02f)), torsoQ, V3(chestW * 0.95f, 0.06f, 0.1f * bw), topC);
    if (fem) add_rbox(root, T(V3(0, 0.3f, -0.085f)), torsoQ, V3(chestW * 0.75f, 0.05f, 0.04f), L.top == TOP_SWIM ? topC : (openFront ? topC : torsoOuter));
    // open jacket / suit: show the shirt underneath with a front strip
    if (L.top == TOP_JACKET || L.top == TOP_SUIT) {
        add_rbox(root, T(V3(0, 0.24f, -0.103f * bw)), torsoQ, V3(0.06f * bw, 0.2f * s, 0.012f), topC);
        if (L.top == TOP_SUIT) add_rbox(root, T(V3(0, 0.22f, -0.118f * bw)), torsoQ, V3(0.018f, 0.15f * s, 0.008f), 0x8A1530);
        // jacket lower hem over the abdomen
        add_rbox(root, T(V3(0, 0.08f, 0.0f)), torsoQ, V3(waistW * 1.12f, 0.1f * s, 0.108f * bw), outer);
    }
    if (L.top == TOP_HOODIE) {
        // hood bunched behind the neck + front pocket
        add_rbox(root, T(V3(0, 0.47f, 0.08f)), torsoQ, V3(0.12f * bw, 0.06f, 0.07f), outer);
        add_rbox(root, T(V3(0, 0.08f, -0.1f * bw)), torsoQ, V3(0.1f * bw, 0.05f, 0.012f), shade_col(outer, 0.85f));
    }
    if (L.top == TOP_FLORAL) {
        // a few bright flowers on the shirt
        u32 fl[3] = {0xFFFFFF, 0xFFD23F, 0xFF4F9A};
        for (int i = 0; i < 7; i++) {
            float fx = ((i * 37) % 7 - 3) * 0.045f * bw, fy = 0.12f + ((i * 53) % 5) * 0.07f;
            add_sphere(root, T(V3(fx, fy, -0.112f * bw)), V3(0.028f, 0.028f, 0.012f), fl[i % 3], MAT_CLOTH);
        }
        for (int i = 0; i < 4; i++) {
            float fy = 0.15f + i * 0.09f;
            add_sphere(root, T(V3(0.0f, fy, 0.113f * bw)), V3(0.03f, 0.03f, 0.012f), fl[(i + 1) % 3], MAT_CLOTH);
        }
    }
    // neck & head
    v3 neckB = T(V3(0, 0.44f, 0)), neckT = T(V3(0, 0.53f, -0.005f));
    add_seg(root, neckB, neckT, 0.052f * bw, skin, MAT_SKIN);
    quat headQ = torsoQ * qaxis(V3(0, 1, 0), c.headYaw) * qaxis(V3(1, 0, 0), headPitch + c.aimPitch * c.aim * 0.5f);
    v3 headC = neckT + qrot(headQ, V3(0, 0.1f * s, -0.01f));
    float hr = 0.112f * s;
    dyn_add(MESH_HEAD, inst_make(bone_pt(root, headC), root.q * headQ, V3(hr * 0.92f, hr * 1.12f, hr * 1.0f), V4(hex3(skin), 1), V4((float)MAT_SKIN, 0, 0, 0)));
    auto H = [&](v3 lp) { return headC + qrot(headQ, lp); };
    // face: eyes, brows, mouth
    {
        u32 eye = 0x15100C;
        add_sphere(root, H(V3(-0.036f, 0.018f, -0.098f)), V3(0.013f, 0.011f, 0.008f), eye);
        add_sphere(root, H(V3(0.036f, 0.018f, -0.098f)), V3(0.013f, 0.011f, 0.008f), eye);
        add_rbox(root, H(V3(-0.037f, 0.045f, -0.1f)), headQ, V3(0.022f, 0.005f, 0.006f), hairC, MAT_PLAIN);
        add_rbox(root, H(V3(0.037f, 0.045f, -0.1f)), headQ, V3(0.022f, 0.005f, 0.006f), hairC, MAT_PLAIN);
        add_rbox(root, H(V3(0, -0.058f, -0.094f)), headQ, V3(0.024f, 0.006f, 0.006f), fem ? 0xB0404A : shade_col(skin, 0.6f), MAT_PLAIN);
        if (L.beard) add_rbox(root, H(V3(0, -0.075f, -0.06f)), headQ, V3(0.075f, 0.045f, 0.055f), hairC, MAT_CLOTH);
    }
    // hair
    {
        int hs = L.hairStyle;
        bool hatOn = L.hat != HAT_NONE;
        if (hs != HAIR_BALD) {
            if (hs == HAIR_AFRO && !hatOn) {
                dyn_add(MESH_AFRO, inst_make(bone_pt(root, H(V3(0, 0.05f, 0.015f))), root.q * headQ, V3(0.15f, 0.14f, 0.15f) * s, V4(hex3(hairC), 1), V4((float)MAT_CLOTH, 0, 0, 0)));
            } else {
                if (hs == HAIR_BUZZ) add_rbox(root, H(V3(0, 0.085f, 0.02f)), headQ, V3(0.106f, 0.052f, 0.108f), hairC, MAT_CLOTH);
                else {
                    add_rbox(root, H(V3(0, 0.103f, 0.018f)), headQ, V3(0.116f, 0.055f, 0.118f), hairC, MAT_CLOTH);
                    add_rbox(root, H(V3(0, 0.02f, 0.07f)), headQ, V3(0.112f, 0.085f, 0.058f), hairC, MAT_CLOTH);
                    // sideburns
                    add_rbox(root, H(V3(-0.1f, 0.03f, 0.0f)), headQ, V3(0.014f, 0.045f, 0.04f), hairC, MAT_CLOTH);
                    add_rbox(root, H(V3(0.1f, 0.03f, 0.0f)), headQ, V3(0.014f, 0.045f, 0.04f), hairC, MAT_CLOTH);
                }
                if (hs == HAIR_LONG) add_rbox(root, H(V3(0, -0.12f, 0.07f)), headQ, V3(0.115f, 0.16f, 0.055f), hairC, MAT_CLOTH);
                if (hs == HAIR_BOB) {
                    add_rbox(root, H(V3(-0.095f, -0.03f, 0.025f)), headQ, V3(0.035f, 0.09f, 0.085f), hairC, MAT_CLOTH);
                    add_rbox(root, H(V3(0.095f, -0.03f, 0.025f)), headQ, V3(0.035f, 0.09f, 0.085f), hairC, MAT_CLOTH);
                    add_rbox(root, H(V3(0, -0.03f, 0.075f)), headQ, V3(0.12f, 0.09f, 0.05f), hairC, MAT_CLOTH);
                }
                if (hs == HAIR_PONY) {
                    v3 base = H(V3(0, 0.03f, 0.12f));
                    v3 tip = base + V3(0, -0.28f, 0.06f) + qrot(torsoQ, V3(sinf(ph) * 0.03f, 0, 0));
                    dyn_add(MESH_PONYTAIL, inst_make(bone_pt(root, base), root.q * qfrom_to(V3(0, -1, 0), norm(tip - base)), V3(1, len(tip - base), 1), V4(hex3(hairC), 1), V4((float)MAT_CLOTH, 0, 0, 0)));
                }
                if (hs == HAIR_BUN) add_sphere(root, H(V3(0, 0.1f, 0.09f)), V3(0.055f, 0.05f, 0.055f), hairC, MAT_CLOTH);
            }
        }
        if (hatOn) {
            static const int hatMesh[HAT_COUNT] = {0, MESH_HAT_CAP, MESH_HAT_BEANIE, MESH_HAT_SUN, MESH_HAT_COWBOY, MESH_HAT_HELMET};
            v3 hp = H(V3(0, 0.075f, 0.005f));
            dyn_add(hatMesh[L.hat], inst_make(bone_pt(root, hp), root.q * headQ, V3(1, 1, 1) * s, V4(hex3(L.hatCol), 1), V4(0, 0, 0, 0)));
        }
        if (L.glasses) {
            v3 gp = H(V3(0, 0.02f, -0.112f));
            dyn_add(L.glasses == 2 ? MESH_AVIATORS : MESH_SHADES, inst_make(bone_pt(root, gp), root.q * headQ, V3(1, 1, 1) * s, V4(1, 1, 1, 1), V4(0, 0, 0, 0)));
        }
    }

    // ---- arms ----
    float shX = (fem ? 0.165f : 0.2f) * bw;
    v3 shL = T(V3(-shX / s, 0.42f, 0)), shR = T(V3(shX / s, 0.42f, 0));
    float upL = 0.29f * s, loL = 0.27f * s;
    v3 elL, elR, haL, haR;
    // free (FK) arms
    {
        quat aLq = torsoQ * qaxis(V3(0, 0, 1), -armSpread) * qaxis(V3(1, 0, 0), armA);
        quat aRq = torsoQ * qaxis(V3(0, 0, 1), armSpread) * qaxis(V3(1, 0, 0), armB);
        elL = shL + qrot(aLq, V3(0, -upL, 0));
        elR = shR + qrot(aRq, V3(0, -upL, 0));
        haL = elL + qrot(aLq * qaxis(V3(1, 0, 0), elbowA), V3(0, -loL, 0));
        haR = elR + qrot(aRq * qaxis(V3(1, 0, 0), elbowB), V3(0, -loL, 0));
    }
    int w = c.weapon;
    int hold = (w > 0 && w < WP_COUNT) ? WDEF[w].hold : HOLD_NONE;
    bool upright = c.state == CS_WALK || c.state == CS_AIR;
    v3 gunFwd = V3(0, 0, -1), gunUp = V3(0, 1, 0), grip = haR;
    bool showGun = false;
    if (upright && !c.riding) {
        float ap = c.aimPitch;
        v3 aimDir = norm(V3(0, sinf(ap), -cosf(ap)));
        float a = c.aim;
        float kick = c.recoil;
        if (hold == HOLD_PISTOL) {
            showGun = true;
            // low ready -> two handed aim
            v3 lowGrip = shR + V3(0.02f, -0.48f * s, -0.16f);
            v3 aimGrip = T(V3(0.02f, 0.36f, 0)) + aimDir * (0.5f * s) + V3(0.03f, -0.02f, 0) - aimDir * kick * 0.08f;
            grip = lerp(lowGrip, aimGrip, a);
            gunFwd = norm(lerp(norm(V3(0, -0.55f, -1)), aimDir + V3(0, kick * 0.6f, 0), a));
            v3 lhand = grip + V3(-0.035f, -0.03f, 0.02f);
            if (a > 0.3f) {
                haL = lerp(haL, lhand, saturate((a - 0.3f) * 2.0f));
                elL = ik_two_bone(shL, haL, upL, loL, V3(-0.6f, -0.8f, 0.1f));
            }
            haR = grip;
            elR = ik_two_bone(shR, haR, upL, loL, V3(0.6f, -0.8f, 0.2f));
        } else if (hold == HOLD_RIFLE || hold == HOLD_SHOULDER) {
            showGun = true;
            bool shoulder = hold == HOLD_SHOULDER;
            v3 lowDir = norm(V3(-0.35f, -0.45f, -1));
            v3 dir = norm(lerp(lowDir, aimDir + V3(0, kick * 0.8f, 0), a));
            v3 lowGrip = T(V3(0.14f, 0.12f, -0.12f));
            v3 aimGrip = shR + V3(-0.02f, shoulder ? -0.05f : -0.08f, 0) + aimDir * (shoulder ? 0.08f : 0.2f) - aimDir * kick * 0.06f;
            if (shoulder) aimGrip = aimGrip + V3(0, 0.0f, 0);
            grip = lerp(lowGrip, aimGrip, a);
            gunFwd = dir;
            haR = grip;
            haL = grip + dir * (shoulder ? 0.32f : 0.36f) + V3(0, shoulder ? 0.0f : -0.03f, 0);
            elR = ik_two_bone(shR, haR, upL, loL, V3(0.7f, -0.7f, 0.2f));
            elL = ik_two_bone(shL, haL, upL, loL, V3(-0.5f, -0.9f, 0.1f));
        } else if (hold == HOLD_MELEE || hold == HOLD_THROW || w == WP_FIST) {
            float at = c.attackT;
            if (at > 0) {
                if (w == WP_BAT) {
                    // horizontal two-hand swing from right-back to left-front
                    float k = 1.0f - at;
                    float ang = lerpf(1.6f, -1.4f, smoothstepf(0.0f, 0.7f, k));
                    v3 center = T(V3(0, 0.3f, 0));
                    grip = center + V3(sinf(ang) * 0.32f, -0.05f, -cosf(ang) * 0.32f);
                    gunFwd = norm(V3(sinf(ang), 0.15f, -cosf(ang)));
                    gunFwd = norm(V3(gunFwd.x, 0.2f, gunFwd.z));
                    haR = grip;
                    haL = grip + V3(-0.03f, -0.06f, 0.03f);
                    elR = ik_two_bone(shR, haR, upL, loL, V3(0.6f, -0.8f, 0.3f));
                    elL = ik_two_bone(shL, haL, upL, loL, V3(-0.6f, -0.8f, 0.3f));
                    showGun = true;
                    gunUp = V3(0, 1, 0);
                    // bat points along the swing; mesh extends along +y so orient up = swing dir
                    quat q = qlook(V3(0, 1, 0), gunFwd);
                    dyn_add(MESH_WEAP0 + WP_BAT, inst_make(bone_pt(root, grip), root.q * q, V3(1, 1, 1), V4(1, 1, 1, 1), V4(0, 0, 0, 0)));
                    showGun = false;
                } else if (w == WP_GRENADE) {
                    float k = 1.0f - at;
                    v3 back = shR + V3(0.05f, 0.25f, 0.25f), front = shR + V3(0, 0.15f, -0.55f);
                    haR = k < 0.45f ? lerp(shR + V3(0.1f, -0.3f, 0.1f), back, k / 0.45f) : lerp(back, front, (k - 0.45f) / 0.55f);
                    elR = ik_two_bone(shR, haR, upL, loL, V3(0.5f, -0.5f, 0.5f));
                } else {
                    // punch: right jab forward and back
                    float k = sinf(saturate(1.0f - at) * PI);
                    v3 guard = shR + V3(-0.05f, -0.2f, -0.2f);
                    haR = lerp(guard, shR + V3(-0.08f, -0.02f, -0.55f * s), k);
                    elR = ik_two_bone(shR, haR, upL, loL, V3(0.7f, -0.6f, 0.1f));
                    haL = shL + V3(0.06f, -0.2f, -0.2f);
                    elL = ik_two_bone(shL, haL, upL, loL, V3(-0.7f, -0.6f, 0.1f));
                }
            } else if (w == WP_BAT) {
                // bat resting on the shoulder
                showGun = false;
                v3 g = shR + V3(0.04f, -0.38f, -0.12f);
                haR = g;
                elR = ik_two_bone(shR, haR, upL, loL, V3(0.6f, -0.8f, 0.1f));
                quat q = qlook(V3(0, 1, 0), norm(V3(0.1f, 0.2f, 1)));
                q = qfrom_to(V3(0, 1, 0), norm(V3(0.15f, 0.9f, 0.45f)));
                dyn_add(MESH_WEAP0 + WP_BAT, inst_make(bone_pt(root, g), root.q * q, V3(1, 1, 1), V4(1, 1, 1, 1), V4(0, 0, 0, 0)));
            } else if (w == WP_GRENADE && c.aim > 0.3f) {
                haR = shR + V3(0.08f, 0.1f, 0.2f);
                elR = ik_two_bone(shR, haR, upL, loL, V3(0.5f, -0.6f, 0.3f));
            }
        }
        if (c.reloadT > 0 && showGun) {
            // reload: tilt the gun and bring the left hand to the magazine
            float k = sinf((1.0f - c.reloadT) * PI);
            gunFwd = norm(gunFwd + V3(0.3f, -0.6f, 0) * k);
            haL = lerp(haL, grip + V3(0, -0.12f, -0.05f), k);
            elL = ik_two_bone(shL, haL, upL, loL, V3(-0.5f, -0.9f, 0.1f));
        }
    } else if (c.riding) {
        // hands on the handlebars
        haL = V3(-0.3f, 0.9f, -0.72f);
        haR = V3(0.3f, 0.9f, -0.72f);
        elL = ik_two_bone(shL, haL, upL, loL, V3(-0.8f, -0.4f, 0.3f));
        elR = ik_two_bone(shR, haR, upL, loL, V3(0.8f, -0.4f, 0.3f));
    }
    // ambient gestures (only when the hands are free)
    if (upright && !showGun && c.attackT <= 0 && c.aim < 0.2f && c.pose != POSE_NONE) {
        float pt = c.poseT;
        v3 headSide = T(V3(-0.12f, 0.64f, -0.02f));
        switch (c.pose) {
            case POSE_PHONE:
                haL = headSide + V3(-0.02f, -0.02f, -0.04f);
                elL = ik_two_bone(shL, haL, upL, loL, V3(-0.6f, -0.8f, 0.1f));
                break;
            case POSE_CHAT: {
                float k = sinf(pt * 2.3f), k2 = sinf(pt * 1.7f + 1.0f);
                haR = T(V3(0.16f, 0.2f + 0.06f * k, -0.25f - 0.05f * k2));
                elR = ik_two_bone(shR, haR, upL, loL, V3(0.7f, -0.7f, 0.1f));
                if (k2 > 0.2f) {
                    haL = T(V3(-0.15f, 0.18f + 0.05f * k2, -0.22f));
                    elL = ik_two_bone(shL, haL, upL, loL, V3(-0.7f, -0.7f, 0.1f));
                }
            } break;
            case POSE_CROSSED:
                haR = T(V3(-0.1f, 0.28f, -0.17f)); haL = T(V3(0.1f, 0.3f, -0.15f));
                elR = ik_two_bone(shR, haR, upL, loL, V3(0.5f, -0.6f, -0.4f));
                elL = ik_two_bone(shL, haL, upL, loL, V3(-0.5f, -0.6f, -0.4f));
                break;
            case POSE_HIPS:
                haR = T(V3(0.17f, 0.02f, 0.0f)); haL = T(V3(-0.17f, 0.02f, 0.0f));
                elR = ik_two_bone(shR, haR, upL, loL, V3(1.0f, 0.0f, 0.3f));
                elL = ik_two_bone(shL, haL, upL, loL, V3(-1.0f, 0.0f, 0.3f));
                break;
            case POSE_WAVE: {
                float k = sinf(pt * 9.0f);
                haR = shR + V3(0.25f + 0.12f * k, 0.35f, -0.08f);
                elR = ik_two_bone(shR, haR, upL, loL, V3(1.0f, -0.3f, 0.0f));
            } break;
            case POSE_CHEER: {
                float k = fabsf(sinf(pt * 5.0f));
                haR = shR + V3(0.12f, 0.4f + 0.1f * k, -0.05f); haL = shL + V3(-0.12f, 0.4f + 0.1f * k, -0.05f);
                elR = ik_two_bone(shR, haR, upL, loL, V3(1.0f, 0.0f, 0.0f));
                elL = ik_two_bone(shL, haL, upL, loL, V3(-1.0f, 0.0f, 0.0f));
            } break;
            case POSE_VOLLEY: {
                // ready stance with the forearms together in front
                haR = T(V3(0.03f, -0.02f, -0.32f)); haL = T(V3(-0.03f, -0.02f, -0.32f));
                elR = ik_two_bone(shR, haR, upL, loL, V3(0.8f, -0.4f, 0.2f));
                elL = ik_two_bone(shL, haL, upL, loL, V3(-0.8f, -0.4f, 0.2f));
            } break;
            default: break;
        }
    }
    // walking cane in the right hand
    if (c.elder == 2 && upright && !showGun && c.held != HELD_UMBRELLA) {
        float sw = sinf(ph) * minf(spd, 1.0f) * 0.12f;
        haR = shR + V3(0.06f, -0.5f * s, -0.12f - sw);
        elR = ik_two_bone(shR, haR, upL, loL, V3(0.8f, -0.3f, 0.2f));
        v3 tip = V3(haR.x + 0.04f, 0.0f, haR.z - 0.12f - sw * 0.6f);
        add_seg(root, haR + V3(0, 0.04f, 0), tip, 0.013f, 0x3B2A1E, MAT_WOOD);
        add_seg(root, haR + V3(-0.04f, 0.05f, 0.0f), haR + V3(0.03f, 0.05f, 0.0f), 0.014f, 0x3B2A1E, MAT_WOOD);
    }
    // seated: hands on the cafe table with a sip now and then, or texting
    if (c.state == CS_SIT && c.pose != POSE_SIT_GROUND && !showGun) {
        float pt = c.poseT;
        if (c.pose == POSE_TABLE) {
            float talk = sinf(pt * 0.9f + c.yaw * 5.0f);
            haR = V3(0.12f, 0.78f, -0.36f);
            if (talk > 0.55f) haR = V3(0.2f, 0.87f + 0.04f * sinf(pt * 5.0f), -0.31f);
            elR = ik_two_bone(shR, haR, upL, loL, V3(0.9f, -0.4f, 0.2f));
            float cyc = fmodf(pt + fabsf(c.yaw) * 3.0f, 8.0f);
            float k = cyc > 6.2f ? sinf((cyc - 6.2f) / 1.8f * PI) : 0.0f;
            v3 rest = V3(-0.12f, 0.79f, -0.37f);
            v3 mouth = T(V3(-0.03f, 0.5f, -0.2f));
            haL = lerp(rest, mouth, k);
            elL = ik_two_bone(shL, haL, upL, loL, V3(-0.9f, -0.4f, 0.1f));
        } else if (c.pose == POSE_PHONE && c.held == HELD_PHONE) {
            haL = T(V3(-0.03f, 0.2f, -0.27f));
            haR = T(V3(0.05f, 0.19f, -0.26f));
            elL = ik_two_bone(shL, haL, upL, loL, V3(-0.8f, -0.6f, 0.0f));
            elR = ik_two_bone(shR, haR, upL, loL, V3(0.8f, -0.6f, 0.0f));
        }
    }
    // things people carry
    if (c.held != HELD_NONE && (upright || c.state == CS_SIT) && !showGun) {
        static const u32 bagCols[6] = {0xE8D5B0, 0xD93A3A, 0x2E86DE, 0xF5B041, 0x1C1C1C, 0xF06292};
        u32 bc = bagCols[c.heldCol % 6];
        v3 dl = norm(haL - elL);
        switch (c.held) {
            case HELD_PHONE:
                add_rbox(root, haL + dl * 0.05f + V3(0, 0.0f, 0), qfrom_to(V3(0, -1, 0), dl), V3(0.035f, 0.07f, 0.008f), 0x111318, MAT_GLASS);
                break;
            case HELD_BAG:
                add_rbox(root, haL + V3(0, -0.17f, 0), qidentity(), V3(0.14f, 0.15f, 0.05f), bc, MAT_CLOTH);
                add_seg(root, haL + V3(0, 0.0f, 0), haL + V3(0, -0.05f, 0), 0.01f, bc, MAT_CLOTH);
                break;
            case HELD_BRIEFCASE:
                add_rbox(root, haL + V3(0, -0.15f, 0), qidentity(), V3(0.04f, 0.13f, 0.2f), 0x2A1E14, MAT_PLAIN);
                break;
            case HELD_COFFEE:
                dyn_add(MESH_CYL, inst_make(bone_pt(root, haL + V3(0, -0.04f, -0.03f)), root.q, V3(0.035f, 0.12f, 0.035f), V4(hex3(0xF2EFE6), 1), V4((float)MAT_PLAIN, 0, 0, 0)));
                break;
            case HELD_SURFBOARD: {
                // board under the right arm
                v3 bp = T(V3(0.24f, 0.18f, 0.05f));
                add_rbox(root, bp, qaxis(V3(0, 0, 1), 0.2f) * qaxis(V3(1, 0, 0), PI * 0.5f - 0.15f), V3(0.035f, 0.95f, 0.26f), bc, MAT_PAINT);
                haR = bp + V3(0.02f, -0.1f, 0.0f);
                elR = ik_two_bone(shR, haR, upL, loL, V3(0.8f, -0.6f, 0.0f));
            } break;
            case HELD_SUITCASE:
                add_rbox(root, haL + V3(-0.05f, -0.25f, 0.12f), qidentity(), V3(0.12f, 0.28f, 0.2f), bc, MAT_PLAIN);
                break;
            case HELD_BALL:
                add_sphere(root, haL + V3(0, -0.02f, -0.1f), V3(0.11f, 0.11f, 0.11f), 0xF5F2E8, MAT_PLAIN);
                break;
            case HELD_UMBRELLA: {
                // open umbrella held up in the right hand, tilted into the wind a little
                haR = T(V3(0.11f, 0.36f, -0.17f));
                elR = ik_two_bone(shR, haR, upL, loL, V3(0.8f, -0.6f, 0.1f));
                static const u32 umbCols[6] = {0x1C1C1C, 0x1F3F7A, 0xB83227, 0x2E7D4F, 0xE8B923, 0x6C3483};
                v3 base = haR + V3(-0.02f, -0.45f, 0.02f);
                dyn_add(MESH_UMBRELLA, inst_make(bone_pt(root, base), root.q * qaxis(V3(1, 0, 0), -0.12f), V3(0.48f, 0.5f, 0.48f), V4(hex3(umbCols[c.heldCol % 6]), 1), V4(0, 0, 0, 0)));
            } break;
            default: break;
        }
    }
    // sleeves + forearms
    u32 sleeveC = L.top == TOP_SUIT || L.top == TOP_JACKET || L.top == TOP_HOODIE || L.top == TOP_FLORAL ? outer : topC;
    float uaR = 0.052f * bw, faR = 0.042f * bw;
    for (int side = 0; side < 2; side++) {
        v3 sh = side == 0 ? shL : shR, el = side == 0 ? elL : elR, ha = side == 0 ? haL : haR;
        if (sleeveless) add_seg(root, sh, el, uaR, skin, MAT_SKIN);
        else {
            add_seg(root, sh, el, uaR * 1.08f, sleeveC);
            if (!sleevesLong) add_seg(root, lerp(sh, el, 0.6f), el, uaR * 0.98f, skin, MAT_SKIN);
        }
        add_seg(root, el, ha, faR, sleevesLong ? sleeveC : skin, sleevesLong ? MAT_CLOTH : MAT_SKIN);
        if (sleevesLong) add_seg(root, lerp(el, ha, 0.85f), ha, faR * 0.9f, skin, MAT_SKIN);
        // hand
        v3 dir = norm(ha - el);
        add_rbox(root, ha + dir * 0.045f, qfrom_to(V3(0, -1, 0), dir), V3(0.035f, 0.05f, 0.022f), skin, MAT_SKIN);
    }
    // shoulder caps (rounded deltoids)
    add_sphere(root, shL + V3(0, 0.005f, 0), V3(0.06f, 0.055f, 0.06f) * bw, sleeveless ? skin : sleeveC, sleeveless ? MAT_SKIN : MAT_CLOTH);
    add_sphere(root, shR + V3(0, 0.005f, 0), V3(0.06f, 0.055f, 0.06f) * bw, sleeveless ? skin : sleeveC, sleeveless ? MAT_SKIN : MAT_CLOTH);

    if (showGun) {
        draw_weapon(root, w, grip, gunFwd, gunUp);
        // muzzle flash while recoiling
        if (c.recoil > 0.6f && w >= WP_PISTOL && w <= WP_SNIPER) {
            float bl = w == WP_PISTOL ? 0.2f : (w == WP_SMG ? 0.36f : (w == WP_SNIPER ? 0.97f : (w == WP_SHOTGUN ? 0.74f : 0.62f)));
            v3 muzzle = bone_pt(root, grip + gunFwd * bl + V3(0, 0.06f, 0));
            sprite_add(muzzle, w == WP_SHOTGUN ? 0.7f : 0.45f, V4(6.0f, 3.6f, 1.2f, 1.0f), 2);
        }
    } else if (hold == HOLD_PISTOL && !upright) {
        // keep small guns hidden when not upright
    } else if ((hold == HOLD_RIFLE || hold == HOLD_SHOULDER) && c.state != CS_SWIM) {
        // long gun slung on the back
        v3 back = T(V3(0.02f, 0.28f, 0.14f));
        dyn_add(MESH_WEAP0 + w, inst_make(bone_pt(root, back), root.q * torsoQ * qaxis(V3(0, 0, 1), 0.7f) * qaxis(V3(1, 0, 0), PI * 0.5f), V3(1, 1, 1), V4(1, 1, 1, 1), V4(0, 0, 0, 0)));
    }
    if (c.armor > 1.0f && L.top != TOP_SWIM) {
        // body armor vest
        add_rbox(root, T(V3(0, 0.25f, 0.0f)), torsoQ, V3(chestW * 1.08f, 0.17f * s, 0.122f * bw), 0x2B3A55, MAT_CLOTH);
    }
    if (c.state == CS_PARACHUTE) {
        v3 cp = c.pos + V3(0, 6.2f, 0);
        dyn_add(MESH_PARACHUTE, inst_make(cp, qyaw(c.yaw), V3(1, 1, 1), V4(1.0f, 0.35f, 0.55f, 1), V4(0, 0, 0, 0)));
    }
}

// ---------------------------------------------------------------------
//  Shared character physics helpers
// ---------------------------------------------------------------------
static float water_surface_at(float x, float z) {
    if (terrain_height(x, z) > 0.5f) return -1000.0f;
    return wave_height(x, z);
}

// push a character (capsule approximated by spheres) out of static geometry
static void character_collide_static(Character& c, float radius) {
    static int ids[64];
    v3 mn = c.pos + V3(-1.5f, 0, -1.5f), mx = c.pos + V3(1.5f, 2.0f, 1.5f);
    int n = world_query(mn, mx, ids, 64);
    for (int pass = 0; pass < 2; pass++) {
        for (int k = 0; k < n; k++) {
            const Collider& col = W.cols[ids[k]];
            for (int s = 0; s < 2; s++) {
                v3 sp = c.pos + V3(0, s == 0 ? 0.55f : 1.35f, 0);
                v3 nrm;
                float pen;
                if (!collide_sphere(col, sp, radius, &nrm, &pen)) continue;
                if (nrm.y > 0.6f) continue;  // walkable top: handled by ground
                v3 hn = norm(V3(nrm.x, 0, nrm.z));
                if (len2(hn) < 0.5f) continue;
                c.pos += hn * pen;
                float vn = dot(c.vel, hn);
                if (vn < 0) c.vel -= hn * vn;
            }
        }
    }
}

static void character_ragdoll(Character& c, v3 impulseVel) {
    if (c.state == CS_IN_VEHICLE) return;
    c.state = CS_RAGDOLL;
    c.stateTime = 0;
    c.vel = impulseVel;
    c.tumble = qyaw(c.yaw);
    v3 axis = norm(cross(V3(0, 1, 0), impulseVel) + V3(0.01f, 0, 0));
    c.tumbleW = axis * clampf(len(impulseVel) * 0.8f, 2.0f, 14.0f);
    c.onGround = false;
}

// ragdoll integration: returns true when settled
static bool character_ragdoll_step(Character& c, float dt) {
    c.stateTime += dt;
    c.vel.y -= 18.0f * dt;
    c.pos += c.vel * dt;
    c.tumble = qintegrate(c.tumble, c.tumbleW, dt);
    float g = world_ground(c.pos + V3(0, 1.0f, 0), 1.0f);
    float ws = water_surface_at(c.pos.x, c.pos.z);
    if (ws > g && c.pos.y < ws) {
        c.vel *= 1.0f / (1.0f + 3.0f * dt);
        c.vel.y += 22.0f * dt;
        c.tumbleW *= 1.0f / (1.0f + 3.0f * dt);
        if (c.stateTime > 1.5f) return true;
    } else if (c.pos.y <= g) {
        c.pos.y = g;
        if (c.vel.y < -2.0f) c.vel.y = -c.vel.y * 0.25f;
        else c.vel.y = 0;
        c.vel.x *= 1.0f / (1.0f + 6.0f * dt);
        c.vel.z *= 1.0f / (1.0f + 6.0f * dt);
        c.tumbleW *= 1.0f / (1.0f + 6.0f * dt);
        // settle lying flat
        v3 f = qforward(c.tumble);
        quat flatQ = qyaw(atan2f(-f.x, -f.z)) * qaxis(V3(1, 0, 0), -PI * 0.5f);
        c.tumble = qnlerp(c.tumble, flatQ, saturate(dt * 3.0f));
        if (len(c.vel) < 0.6f && c.stateTime > 1.4f) return true;
    }
    character_collide_static(c, 0.3f);
    return false;
}

// ---------------------------------------------------------------------
//  Pedestrians
// ---------------------------------------------------------------------
enum Activity { ACT_WANDER, ACT_SIDEWALK, ACT_SIT, ACT_LIE, ACT_CHAT, ACT_SWIM, ACT_VOLLEY, ACT_DANCE, ACT_JOG, ACT_WORK, ACT_WAIT, ACT_BOARD, ACT_GOTO };
enum PedMode { PED_WANDER, PED_FLEE, PED_IDLE, PED_COP, PED_DRIVER, PED_COMBAT, PED_FOLLOW, PED_STORY, PED_GUARD };
enum Faction { FAC_CIVIL, FAC_COP, FAC_GANG, FAC_KANE, FAC_BUDDY };

struct Ped {
    bool active;
    Character ch;
    int mode;
    v3 target;
    float timer;
    v3 threat;
    float speed;
    int vehicle;     // driving vehicle (traffic) or -1
    bool beach;
    float talkT;
    float knockCount;
    bool cop;
    float shootT;
    bool keep;       // never despawn (mission ped)
    // combat
    int faction;
    bool dead;
    float deadT;
    float accuracy;  // 0..1
    float fireT;     // time until next shot
    int burst;       // shots left in the current burst
    int clipLeft;
    float strafeT;
    float strafeDir;
    float alertT;
    int group;       // mission group id (0 = none)
    int ride;        // vehicle the ped sits in as a passenger (-1 none)
    float lastHitT;
    bool killedByPlayer;
    char name[16];   // story characters
    // ambient behaviour (crowd.cpp)
    int act;
    int spot;
    float actT;
    int navNode, navSx, navSz, navState, navCame, navAxis;
    v3 navGoal;
    float waitT;
    float chatYaw;
    v3 home;
    int courtSlot;
    bool keepSwim;
    int boardVeh;    // bus this ped is walking to (ACT_BOARD)
    float sitCool;   // seconds before this walker may stop at a cafe / bench / bus stop again
    // a dog on a leash (crowd.cpp)
    bool dog;
    u8 dogEars;      // 0 floppy, 1 pointy
    u32 dogCol, dogCol2;
    float dogSize;
    v3 dogPos;
    float dogYaw, dogPhase, dogStill, dogSpeed;
};

#define MAX_PEDS 140
static Ped g_peds[MAX_PEDS];
static Rng g_pedRng = {0x77777};

static int ped_alloc() {
    for (int i = 0; i < MAX_PEDS; i++)
        if (!g_peds[i].active) {
            memset(&g_peds[i], 0, sizeof(Ped));
            g_peds[i].active = true;
            g_peds[i].vehicle = -1;
            g_peds[i].ride = -1;
            g_peds[i].spot = -1;
            g_peds[i].navNode = -1;
            g_peds[i].courtSlot = -1;
            return i;
        }
    return -1;
}

static void ped_pick_wander_target(Ped& p) {
    // walk along the sidewalk: follow the nearest road direction
    RoadHit rh;
    if (!p.beach && road_nearest(p.ch.pos.x, p.ch.pos.z, 40.0f, &rh)) {
        const RoadEdge& e = W.edges[rh.edge];
        float side = rh.lateral >= 0 ? 1.0f : -1.0f;
        float off = e.halfW + e.sideW * 0.5f;
        v3 right = V3(-rh.dir.z, 0, rh.dir.x);
        float dirSign = rng_chance(&g_pedRng, 0.5f) ? 1.0f : -1.0f;
        if (p.timer > 0 && dot(V3(-sinf(p.ch.yaw), 0, -cosf(p.ch.yaw)), rh.dir) < 0) dirSign = -1;
        v3 along = rh.dir * dirSign;
        v3 base = p.ch.pos - right * rh.lateral + right * (side * off);
        p.target = base + along * rng_range(&g_pedRng, 15, 40);
    } else {
        float a = rng_range(&g_pedRng, 0, TAU);
        p.target = p.ch.pos + V3(cosf(a), 0, sinf(a)) * rng_range(&g_pedRng, 5, 25);
    }
    p.timer = rng_range(&g_pedRng, 6, 14);
}

static void crowd_interrupt(Ped& p);
static bool crowd_ped_update(Ped& p, int self, float dt);

static void ped_flee_from(Ped& p, v3 threat, float time) {
    if (p.mode == PED_COP || p.mode == PED_COMBAT || p.mode == PED_FOLLOW || p.mode == PED_STORY || p.dead) return;
    if (p.mode == PED_GUARD) { p.alertT = 1.0f; return; }
    crowd_interrupt(p);
    p.mode = PED_FLEE;
    p.threat = threat;
    p.timer = time;
}

static void ped_update(Ped& p, int idx, float dt, v3 playerPos) {
    Character& c = p.ch;
    if (c.state == CS_RAGDOLL) {
        if (character_ragdoll_step(c, dt)) {
            if (p.dead || c.health <= 0) { c.state = CS_DEAD; c.stateTime = 0; p.dead = true; c.vel = V3(0, 0, 0); return; }
            c.state = CS_WALK;
            c.vel = V3(0, 0, 0);
            ped_flee_from(p, playerPos, 8.0f);
        }
        return;
    }
    if (c.state == CS_DEAD) { c.stateTime += dt; p.deadT += dt; return; }
    if (c.state == CS_IN_VEHICLE) return;
    if (p.act != ACT_WANDER && p.mode != PED_FLEE && crowd_ped_update(p, idx, dt)) return;
    if (c.state == CS_LIE) {
        c.stateTime += dt;
        if (c.stateTime > 6.0f) { c.state = CS_WALK; ped_flee_from(p, playerPos, 6.0f); }
        return;
    }
    p.timer -= dt;
    float wantSpeed = 0;
    v3 dir = V3(0, 0, 0);
    if (p.mode == PED_WANDER) {
        if (p.timer <= 0 || dist_xz(c.pos, p.target) < 1.5f) ped_pick_wander_target(p);
        dir = norm(flat(p.target - c.pos));
        wantSpeed = p.speed;
    } else if (p.mode == PED_FLEE) {
        dir = norm(flat(c.pos - p.threat));
        if (len2(dir) < 0.01f) dir = V3(1, 0, 0);
        wantSpeed = c.elder ? 3.0f : 5.2f;
        if (p.timer <= 0) { p.mode = PED_WANDER; p.timer = 0; }
    } else if (p.mode == PED_IDLE) {
        wantSpeed = 0;
        if (p.timer <= 0) { p.mode = PED_WANDER; ped_pick_wander_target(p); c.state = CS_WALK; }
    }
    // occasional idle: chat / dance on the beach
    if (p.mode == PED_WANDER && rng_chance(&g_pedRng, dt * 0.02f)) {
        p.mode = PED_IDLE;
        p.timer = rng_range(&g_pedRng, 4, 12);
        if (p.beach && rng_chance(&g_pedRng, 0.5f)) c.state = CS_DANCE;
    }
    v3 wantVel = dir * wantSpeed;
    c.vel.x = approach_exp(c.vel.x, wantVel.x, 6.0f, dt);
    c.vel.z = approach_exp(c.vel.z, wantVel.z, 6.0f, dt);
    c.pos.x += c.vel.x * dt;
    c.pos.z += c.vel.z * dt;
    float sp = len_xz(c.vel);
    if (sp > 0.2f) {
        float ty = atan2f(-c.vel.x, -c.vel.z);
        c.yaw += wrap_angle(ty - c.yaw) * saturate(dt * 8.0f);
    }
    // ground / water
    float g = world_ground(c.pos + V3(0, 0.8f, 0), 0.0f);
    float ws = water_surface_at(c.pos.x, c.pos.z);
    if (ws > g + 1.2f) {
        // don't walk into the sea
        c.pos.x -= c.vel.x * dt * 2.0f;
        c.pos.z -= c.vel.z * dt * 2.0f;
        p.target = c.pos - flat(c.vel) * 10.0f;
        c.vel = V3(0, 0, 0);
    }
    c.pos.y = approach_exp(c.pos.y, g, 20.0f, dt);
    character_collide_static(c, 0.3f);
    if (c.state != CS_DANCE || p.mode != PED_IDLE) {
        if (c.state == CS_DANCE) c.state = CS_WALK;
    }
    c.animSpeed = sp / 2.4f;
    c.animPhase += sp * dt * 3.2f;
    (void)idx;
}

static void character_init(Character& c, v3 pos, float yaw, Look look) {
    memset(&c, 0, sizeof(c));
    c.pos = pos;
    c.yaw = yaw;
    c.state = CS_WALK;
    c.look = look;
    c.health = 100;
    c.tumble = qidentity();
}
