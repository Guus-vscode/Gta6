// =====================================================================
//  NEON PALMS - people.cpp
//  Procedural low-poly humans (instanced boxes), animation, the player
//  character controller (walk/run/jump/swim/parachute/ragdoll) and
//  pedestrian AI.
// =====================================================================

enum CharState {
    CS_WALK, CS_AIR, CS_SWIM, CS_RAGDOLL, CS_PARACHUTE, CS_IN_VEHICLE, CS_DEAD, CS_SIT, CS_DANCE, CS_LIE
};

struct Look {
    u32 skin, hair, shirt, pants, shoes;
    float height;    // scale
    float bulk;
    int hairStyle;   // 0 short, 1 long, 2 bald, 3 cap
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
};

static const u32 SKINS[] = {0xF1C27D, 0xE0AC69, 0xC68642, 0x8D5524, 0xFFDBAC, 0x6B4226, 0xD7A06A};
static const u32 HAIRS[] = {0x1A1110, 0x3B2414, 0x7A4A21, 0xC8A04F, 0x0D0D0D, 0xA33A1F, 0x7F7F7F};
static const u32 SHIRTS[] = {0xE8E8E8, 0xD93A3A, 0x2E86DE, 0xF5B041, 0x58D68D, 0xAF7AC5, 0xF06292, 0x1ABC9C, 0x34495E, 0xFDFEFE, 0xFF8C42, 0x48C9B0};
static const u32 PANTS[] = {0x2C3E50, 0x34495E, 0x5D4037, 0xD6C7A1, 0x1C1C1C, 0x3E6E9E, 0xEEEEEE, 0x7B6D5A};

static Look random_look(Rng* r) {
    Look l;
    l.skin = SKINS[rng_int(r, ARRAY_COUNT(SKINS))];
    l.hair = HAIRS[rng_int(r, ARRAY_COUNT(HAIRS))];
    l.shirt = SHIRTS[rng_int(r, ARRAY_COUNT(SHIRTS))];
    l.pants = PANTS[rng_int(r, ARRAY_COUNT(PANTS))];
    l.shoes = rng_chance(r, 0.5f) ? 0x202020 : 0xF0F0F0;
    l.height = rng_range(r, 0.9f, 1.08f);
    l.bulk = rng_range(r, 0.9f, 1.2f);
    l.hairStyle = rng_int(r, 4);
    return l;
}

// ---------------------------------------------------------------------
//  Rendering a character
// ---------------------------------------------------------------------
struct Bone { v3 p; quat q; };

static void add_part(const Bone& root, v3 localCenter, quat localRot, v3 size, u32 color, int mat = MAT_PLAIN) {
    v3 p = root.p + qrot(root.q, localCenter);
    quat q = root.q * localRot;
    dyn_add(MESH_BOX_CENTER, inst_make(p, q, size, V4(hex3(color), 1), V4((float)mat, 0, 0, 0)));
}

// limb from joint position j (in root space) with rotation r, length len
static void add_limb(const Bone& root, v3 j, quat r, float len, float thick, u32 color, v3* endOut = 0) {
    v3 c = j + qrot(r, V3(0, -len * 0.5f, 0));
    add_part(root, c, r, V3(thick, len, thick), color);
    if (endOut) *endOut = j + qrot(r, V3(0, -len, 0));
}

static void character_render(const Character& c, float timeNow) {
    if (c.state == CS_IN_VEHICLE) return;
    const Look& L = c.look;
    float s = L.height;
    Bone root;
    root.p = c.pos;
    root.q = qyaw(c.yaw);
    float ph = c.animPhase;
    float spd = c.animSpeed;  // 0 idle .. 1 walk .. 2 run
    float hipA = 0, kneeA = 0, hipB = 0, kneeB = 0, armA = 0, armB = 0, elbow = 0.15f;
    float bob = 0, torsoPitch = 0;
    float armSpread = 0.08f;
    bool horizontal = false;
    if (c.state == CS_WALK || c.state == CS_AIR) {
        float amp = minf(spd, 1.0f) * 0.55f + maxf(spd - 1.0f, 0.0f) * 0.35f;
        hipA = sinf(ph) * amp;
        hipB = -hipA;
        kneeA = maxf(0.0f, -sinf(ph + 0.9f)) * amp * 1.6f;
        kneeB = maxf(0.0f, sinf(ph + 0.9f)) * amp * 1.6f;
        armA = -sinf(ph) * amp * 0.9f;
        armB = -armA;
        elbow = 0.2f + amp * 0.6f;
        bob = fabsf(cosf(ph)) * amp * 0.06f;
        torsoPitch = spd > 1.2f ? 0.18f : 0.03f * spd;
        if (spd < 0.05f) {
            float br = sinf(timeNow * 1.7f + c.yaw) * 0.02f;
            armA = br;
            armB = -br;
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
    } else if (c.state == CS_PARACHUTE) {
        armA = -2.6f; armB = -2.6f; armSpread = 0.35f;
        hipA = 0.2f; hipB = 0.1f; kneeA = 0.3f; kneeB = 0.2f;
    } else if (c.state == CS_DANCE) {
        float t = timeNow * 6.0f + c.yaw * 3.0f;
        armA = -2.2f + sinf(t) * 0.6f; armB = -2.2f + cosf(t) * 0.6f; armSpread = 0.4f;
        hipA = sinf(t * 0.5f) * 0.25f; hipB = -hipA;
        bob = fabsf(sinf(t)) * 0.08f;
    } else if (c.state == CS_SIT) {
        hipA = hipB = 1.5f; kneeA = kneeB = 1.5f;
        bob = -0.45f;
    }
    if (c.state == CS_RAGDOLL || c.state == CS_DEAD || c.state == CS_LIE) {
        // rotate the whole figure around the body center
        v3 center = c.pos + V3(0, 0.9f * s, 0);
        quat tq = c.state == CS_RAGDOLL ? c.tumble : qyaw(c.yaw) * qaxis(V3(1, 0, 0), -PI * 0.5f);
        root.q = tq;
        root.p = center - qrot(tq, V3(0, 0.9f * s, 0));
        if (c.state != CS_RAGDOLL) root.p.y = c.pos.y + 0.15f - 0.0f;
        hipA = 0.3f; hipB = -0.4f; kneeA = 0.6f; kneeB = 0.2f; armA = -1.2f; armB = 0.8f; armSpread = 0.6f;
    }
    if (horizontal) {
        root.q = qyaw(c.yaw) * qaxis(V3(1, 0, 0), -1.35f);
        root.p = c.pos + V3(0, 0.55f, 0) + qrot(qyaw(c.yaw), V3(0, 0, 0.5f));
    }
    float hipY = 0.95f * s + bob;
    float bulk = L.bulk;
    // legs
    quat legRotA = qaxis(V3(1, 0, 0), hipA), legRotB = qaxis(V3(1, 0, 0), hipB);
    v3 hipLa = V3(-0.1f * bulk, hipY, 0), hipLb = V3(0.1f * bulk, hipY, 0);
    v3 kneeP;
    add_limb(root, hipLa, legRotA, 0.46f * s, 0.15f * bulk, L.pants, &kneeP);
    quat lowA = legRotA * qaxis(V3(1, 0, 0), -kneeA);
    v3 ankle;
    add_limb(root, kneeP, lowA, 0.45f * s, 0.12f * bulk, L.pants, &ankle);
    add_part(root, ankle + qrot(lowA, V3(0, -0.02f, -0.06f)), lowA, V3(0.11f, 0.08f, 0.25f), L.shoes);
    add_limb(root, hipLb, legRotB, 0.46f * s, 0.15f * bulk, L.pants, &kneeP);
    quat lowB = legRotB * qaxis(V3(1, 0, 0), -kneeB);
    add_limb(root, kneeP, lowB, 0.45f * s, 0.12f * bulk, L.pants, &ankle);
    add_part(root, ankle + qrot(lowB, V3(0, -0.02f, -0.06f)), lowB, V3(0.11f, 0.08f, 0.25f), L.shoes);
    // pelvis + torso
    add_part(root, V3(0, hipY + 0.02f, 0), qidentity(), V3(0.34f * bulk, 0.18f, 0.2f * bulk), L.pants);
    quat torsoQ = qaxis(V3(1, 0, 0), -torsoPitch);
    v3 torsoBase = V3(0, hipY + 0.08f, 0);
    float torsoLen = 0.56f * s;
    add_part(root, torsoBase + qrot(torsoQ, V3(0, torsoLen * 0.5f, 0)), torsoQ, V3(0.4f * bulk, torsoLen, 0.23f * bulk), L.shirt);
    v3 neck = torsoBase + qrot(torsoQ, V3(0, torsoLen, 0));
    // head
    v3 headC = neck + qrot(torsoQ, V3(0, 0.17f * s, 0));
    v3 hp = root.p + qrot(root.q, headC);
    dyn_add(MESH_HUMAN_HEAD, inst_make(hp, root.q * torsoQ, V3(0.12f, 0.145f, 0.13f) * s, V4(hex3(L.skin), 1), V4(0, 0, 0, 0)));
    if (L.hairStyle != 2) {
        v3 hc = headC + qrot(torsoQ, V3(0, 0.07f * s, 0.015f));
        v3 hs = L.hairStyle == 1 ? V3(0.27f, 0.12f, 0.29f) : V3(0.25f, 0.08f, 0.27f);
        if (L.hairStyle == 3) {
            add_part(root, hc + V3(0, 0.02f, 0), torsoQ, V3(0.26f, 0.09f, 0.27f), L.shirt);
            add_part(root, hc + qrot(torsoQ, V3(0, -0.01f, -0.16f)), torsoQ, V3(0.22f, 0.025f, 0.12f), L.shirt);
        } else {
            add_part(root, hc, torsoQ, hs * s, L.hair);
            if (L.hairStyle == 1) add_part(root, headC + qrot(torsoQ, V3(0, -0.06f, 0.1f)), torsoQ, V3(0.24f, 0.24f, 0.08f) * s, L.hair);
        }
    }
    // arms
    v3 shL = neck + qrot(torsoQ, V3(-0.25f * bulk, -0.06f, 0)), shR = neck + qrot(torsoQ, V3(0.25f * bulk, -0.06f, 0));
    quat aL = torsoQ * qaxis(V3(0, 0, 1), -armSpread) * qaxis(V3(1, 0, 0), armA);
    quat aR = torsoQ * qaxis(V3(0, 0, 1), armSpread) * qaxis(V3(1, 0, 0), armB);
    if (c.aim > 0.01f) aR = qnlerp(aR, torsoQ * qaxis(V3(1, 0, 0), PI * 0.5f), c.aim);
    v3 el;
    add_limb(root, shL, aL, 0.3f * s, 0.11f * bulk, L.shirt, &el);
    add_limb(root, el, aL * qaxis(V3(1, 0, 0), elbow), 0.3f * s, 0.09f, L.skin);
    add_limb(root, shR, aR, 0.3f * s, 0.11f * bulk, L.shirt, &el);
    float elR = c.aim > 0.5f ? 0.0f : elbow;
    add_limb(root, el, aR * qaxis(V3(1, 0, 0), elR), 0.3f * s, 0.09f, L.skin);
    if (c.aim > 0.5f) {
        // pistol
        v3 hand = el + qrot(aR, V3(0, -0.32f * s, 0));
        add_part(root, hand + qrot(aR, V3(0, -0.04f, -0.06f)), aR * qaxis(V3(1, 0, 0), -PI * 0.5f), V3(0.04f, 0.18f, 0.09f), 0x1A1A1A, MAT_METAL);
    }
    if (c.state == CS_PARACHUTE) {
        v3 cp = root.p + V3(0, 6.2f, 0);
        dyn_add(MESH_PARACHUTE, inst_make(cp, root.q, V3(1, 1, 1), V4(1.0f, 0.35f, 0.55f, 1), V4(0, 0, 0, 0)));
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
enum PedMode { PED_WANDER, PED_FLEE, PED_IDLE, PED_COP, PED_DRIVER };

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

static void ped_flee_from(Ped& p, v3 threat, float time) {
    if (p.mode == PED_COP) return;
    p.mode = PED_FLEE;
    p.threat = threat;
    p.timer = time;
}

static void ped_update(Ped& p, int idx, float dt, v3 playerPos) {
    Character& c = p.ch;
    if (c.state == CS_RAGDOLL) {
        if (character_ragdoll_step(c, dt)) {
            c.state = CS_WALK;
            c.vel = V3(0, 0, 0);
            ped_flee_from(p, playerPos, 8.0f);
        }
        return;
    }
    if (c.state == CS_IN_VEHICLE) return;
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
        wantSpeed = 5.2f;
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
