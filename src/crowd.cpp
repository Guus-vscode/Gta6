// =====================================================================
//  NEON PALMS - crowd.cpp
//  Ambient people that behave differently per place: office workers
//  downtown, sunbathers on towels and swimmers at the beach, workers in
//  the port, joggers in the suburbs, travellers at the airport. City
//  pedestrians walk corner to corner on the sidewalks and cross at the
//  zebra crossings when their light turns red for the cars.
// =====================================================================

enum SpotKind { SPOT_BENCH, SPOT_TOWEL_LIE, SPOT_TOWEL_SIT, SPOT_LOUNGER, SPOT_VOLLEY };

struct Spot {
    v3 p;
    float yaw;
    int kind;
    int ped;        // occupant or -1
    u32 color;      // towel color
    int court;      // volleyball court index
    int slot;       // position on the court (0..3)
};
static Array<Spot> g_spots;

struct Court {
    v3 c;           // center
    float yaw;
    v3 ballFrom, ballTo;
    float ballT, ballDur;
    int hitter, target;
    int players[4];
};
static Court g_courts[2];
static int g_nCourts;
static Rng g_crowdRng = {0xBEEF};
static v3 g_camFwdFlat;   // camera forward (set each frame by the game loop)

// per-ped crowd state lives in the Ped (see people.cpp); helpers here
static const u32 TOWEL_COLS[] = {0xFF4F9A, 0x3DE0D0, 0xFFD23F, 0xFFFFFF, 0x2E86DE, 0xFF8C42, 0x9B59B6, 0x58D68D};

static bool on_sand(float x, float z) {
    float h = terrain_height(x, z);
    return h > 0.45f && h < 3.2f && district_at(x, z) == DIST_BEACH && !near_road(x, z, 3.0f);
}

static void crowd_init() {
    g_spots.clear();
    Rng r = rng_make(777);
    for (int i = 0; i < W.props.count; i++) {
        const Prop& pr = W.props[i];
        if (pr.type == PROP_BENCH) {
            for (int k = -1; k <= 1; k += 2) {
                Spot s;
                s.p = pr.p + qrot(qyaw(pr.yaw), V3(k * 0.45f, 0, -0.08f));
                s.yaw = pr.yaw; s.kind = SPOT_BENCH; s.ped = -1; s.color = 0; s.court = -1; s.slot = 0;
                g_spots.push(s);
            }
        } else if (pr.type == PROP_LOUNGER) {
            Spot s;
            s.p = pr.p + qrot(qyaw(pr.yaw), V3(0, 0.3f, 0.15f));
            s.yaw = pr.yaw; s.kind = SPOT_LOUNGER; s.ped = -1; s.color = 0; s.court = -1; s.slot = 0;
            g_spots.push(s);
        } else if (pr.type == PROP_UMBRELLA && on_sand(pr.p.x, pr.p.z)) {
            for (int k = 0; k < 2; k++) {
                float a = rng_range(&r, 0, TAU);
                v3 p = pr.p + V3(cosf(a) * 1.6f, 0, sinf(a) * 1.6f);
                if (!on_sand(p.x, p.z)) continue;
                Spot s;
                p.y = terrain_height(p.x, p.z);
                s.p = p; s.yaw = rng_range(&r, 0, TAU);
                s.kind = rng_chance(&r, 0.55f) ? SPOT_TOWEL_LIE : SPOT_TOWEL_SIT;
                s.ped = -1; s.color = TOWEL_COLS[rng_int(&r, ARRAY_COUNT(TOWEL_COLS))]; s.court = -1; s.slot = 0;
                g_spots.push(s);
            }
        }
    }
    // loose towels along the whole beach
    int added = 0;
    for (int tries = 0; tries < 6000 && added < 260; tries++) {
        float x = rng_range(&r, 1150, 1500), z = rng_range(&r, -900, 1150);
        if (!on_sand(x, z)) continue;
        // keep a little distance to other towels
        bool close = false;
        for (int i = maxi(0, g_spots.count - 40); i < g_spots.count; i++)
            if (dist2(g_spots[i].p, V3(x, 0, z)) < 4.0f && g_spots[i].kind != SPOT_BENCH) { close = true; break; }
        if (close) continue;
        Spot s;
        s.p = V3(x, terrain_height(x, z), z);
        s.yaw = rng_range(&r, 0, TAU);
        s.kind = rng_chance(&r, 0.6f) ? SPOT_TOWEL_LIE : SPOT_TOWEL_SIT;
        s.ped = -1; s.color = TOWEL_COLS[rng_int(&r, ARRAY_COUNT(TOWEL_COLS))]; s.court = -1; s.slot = 0;
        g_spots.push(s);
        added++;
    }
    // two volleyball courts
    g_nCourts = 0;
    for (int tries = 0; tries < 4000 && g_nCourts < 2; tries++) {
        float x = rng_range(&r, 1250, 1450), z = rng_range(&r, -500, 900);
        bool ok = true;
        for (int k = 0; k < 9 && ok; k++) {
            float ox = (k % 3 - 1) * 6.0f, oz = (k / 3 - 1) * 4.0f;
            ok = on_sand(x + ox, z + oz);
        }
        if (!ok) continue;
        if (g_nCourts == 1 && dist_xz(g_courts[0].c, V3(x, 0, z)) < 300) continue;
        Court& c = g_courts[g_nCourts];
        memset(&c, 0, sizeof(c));
        c.c = V3(x, terrain_height(x, z), z);
        c.yaw = rng_range(&r, -0.3f, 0.3f);
        c.ballDur = 1.4f;
        for (int k = 0; k < 4; k++) {
            float side = k < 2 ? -1.0f : 1.0f, lat = (k % 2) ? 1.6f : -1.6f;
            Spot s;
            s.p = c.c + qrot(qyaw(c.yaw), V3(side * 3.2f, 0, lat));
            s.p.y = terrain_height(s.p.x, s.p.z);
            s.yaw = c.yaw + (side < 0 ? -PI * 0.5f : PI * 0.5f);
            s.kind = SPOT_VOLLEY; s.ped = -1; s.color = 0; s.court = g_nCourts; s.slot = k;
            g_spots.push(s);
            c.players[k] = -1;
        }
        g_nCourts++;
    }
    log_msg("crowd: %d activity spots, %d volleyball courts", g_spots.count, g_nCourts);
}

// ---------------------------------------------------------------------
//  What people wear depends on where they are
// ---------------------------------------------------------------------
static Look crowd_look(int district, Rng* r, int* held, int* act) {
    Look l = random_look(r);
    *held = HELD_NONE;
    bool night = G.hours > 20.5f || G.hours < 5.0f;
    switch (district) {
        case DIST_DOWNTOWN:
            if (rng_chance(r, 0.45f)) {
                l.top = TOP_SUIT;
                static const u32 suits[] = {0x1C1C22, 0x2B2F3A, 0x3A3F4A, 0x4A3C30, 0x1E2A40};
                l.jacket = suits[rng_int(r, 5)];
                l.shirt = rng_chance(r, 0.6f) ? 0xF4F4F4 : 0xBFD7EA;
                l.pants = l.jacket;
                l.bottom = BOT_PANTS;
                l.shoes = 0x161616; l.shoeStyle = SHOE_SNEAKER;
                l.hat = HAT_NONE;
                if (l.hairStyle == HAIR_AFRO && rng_chance(r, 0.5f)) l.hairStyle = HAIR_SHORT;
            }
            if (rng_chance(r, 0.22f)) *held = HELD_BRIEFCASE;
            else if (rng_chance(r, 0.22f)) *held = HELD_COFFEE;
            else if (rng_chance(r, 0.2f)) *held = HELD_PHONE;
            break;
        case DIST_BEACH:
            if (rng_chance(r, 0.62f)) {
                l.top = TOP_SWIM; l.bottom = BOT_SWIM;
                l.shirt = PASTELS[rng_int(r, 10)];
                l.pants = l.female ? l.shirt : SHIRTS[rng_int(r, ARRAY_COUNT(SHIRTS))];
                l.shoeStyle = SHOE_SANDAL;
            } else {
                l.top = rng_chance(r, 0.5f) ? TOP_TANK : TOP_FLORAL;
                l.bottom = BOT_SHORTS;
                l.jacket = PASTELS[rng_int(r, 10)];
                l.shoeStyle = SHOE_SANDAL;
            }
            if (rng_chance(r, 0.25f)) { l.hat = HAT_SUN; l.hatCol = rng_chance(r, 0.5f) ? 0xF2E6C8 : PASTELS[rng_int(r, 10)]; }
            else if (rng_chance(r, 0.15f)) { l.hat = HAT_CAP; }
            if (rng_chance(r, 0.5f)) l.glasses = 1 + rng_int(r, 2);
            if (rng_chance(r, 0.08f)) *held = HELD_SURFBOARD;
            else if (rng_chance(r, 0.05f)) *held = HELD_BALL;
            break;
        case DIST_INDUSTRIAL:
            if (rng_chance(r, 0.6f)) {
                l.top = TOP_JACKET;
                l.jacket = rng_chance(r, 0.5f) ? 0xFFD400 : 0xFF7A00;    // hi-vis vest
                l.shirt = rng_chance(r, 0.5f) ? 0x34495E : 0xE8E8E8;
                l.bottom = BOT_PANTS; l.pants = rng_chance(r, 0.5f) ? 0x2C3E50 : 0x3E6E9E;
                l.hat = HAT_HELMET; l.hatCol = rng_chance(r, 0.7f) ? 0xF5C400 : 0xF4F4F4;
                l.shoeStyle = SHOE_BOOT; l.shoes = 0x3A2A1A;
                l.glasses = 0;
                *act = ACT_WORK;
            }
            break;
        case DIST_AIRPORT:
            if (rng_chance(r, 0.45f)) *held = HELD_SUITCASE;
            break;
        case DIST_SUBURB:
            if (rng_chance(r, 0.22f)) {
                l.top = TOP_TANK; l.bottom = BOT_SHORTS; l.shoeStyle = SHOE_SNEAKER;
                l.shirt = SHIRTS[rng_int(r, ARRAY_COUNT(SHIRTS))];
                l.pants = 0x1C1C1C; l.hat = rng_chance(r, 0.3f) ? HAT_CAP : HAT_NONE;
                *act = ACT_JOG;
            } else if (rng_chance(r, 0.15f)) *held = HELD_BAG;
            break;
        case DIST_MOUNTAIN: case DIST_RURAL:
            l.hat = rng_chance(r, 0.5f) ? HAT_CAP : HAT_SUN;
            l.shoeStyle = SHOE_BOOT; l.bottom = rng_chance(r, 0.6f) ? BOT_SHORTS : BOT_PANTS;
            break;
        default:
            if (rng_chance(r, 0.25f)) *held = HELD_BAG;
            else if (rng_chance(r, 0.15f)) *held = HELD_PHONE;
            else if (rng_chance(r, 0.1f)) *held = HELD_COFFEE;
            break;
    }
    if (night && (district == DIST_DOWNTOWN || district == DIST_BEACH || district == DIST_MIDTOWN) && rng_chance(r, 0.3f)) {
        // going out
        l.top = l.female ? TOP_TANK : TOP_SHIRT;
        l.shirt = NEON_COLS[rng_int(r, 5)];
        l.bottom = l.female && rng_chance(r, 0.5f) ? BOT_SKIRT : BOT_PANTS;
        l.pants = 0x161616;
        l.hat = HAT_NONE;
    }
    return l;
}

// ---------------------------------------------------------------------
//  Sidewalk navigation on the grid
// ---------------------------------------------------------------------
static float node_sidewalk(const RoadNode& n) {
    float sw = 0;
    for (int k = 0; k < n.nEdge; k++) sw = maxf(sw, W.edges[n.edge[k]].sideW);
    return sw > 0 ? sw : 3.0f;
}
// make sure a walking point lies on the sidewalk and not in a driving lane
static v3 onto_sidewalk(v3 p) {
    for (int it = 0; it < 3; it++) {
        RoadHit rh;
        if (!road_nearest(p.x, p.z, 25.0f, &rh)) break;
        const RoadEdge& e = W.edges[rh.edge];
        if (e.type == ROAD_RUNWAY || e.type == ROAD_APRON) break;
        float want = e.halfW + maxf(e.sideW, 1.4f) * 0.5f;
        if (rh.dist >= e.halfW + 0.35f) break;
        v3 right = V3(-rh.dir.z, 0, rh.dir.x);
        float side = rh.lateral >= 0 ? 1.0f : -1.0f;
        p += right * (side * (want - rh.dist));
    }
    return p;
}

static v3 corner_pos(int ni, int sx, int sz) {
    const RoadNode& n = W.nodes[ni];
    float sw = node_sidewalk(n);
    return onto_sidewalk(V3(n.p.x + sx * (n.hx + sw * 0.5f), n.p.y + 0.15f, n.p.z + sz * (n.hz + sw * 0.5f)));
}

// is this spot free (not inside a building or a big prop)?
static bool spot_clear(v3 p) {
    static int ids[64];
    v3 c = p + V3(0, 1.0f, 0);
    int n = world_query(c - V3(0.45f, 0.9f, 0.45f), c + V3(0.45f, 0.9f, 0.45f), ids, 64);
    for (int k = 0; k < n; k++) {
        const Collider& col = W.cols[ids[k]];
        if (col.flags & COLF_DISABLED) continue;
        if (!(col.flags & (COLF_BUILDING | COLF_PROP | COLF_TREE))) continue;
        v3 nrm;
        float pen;
        if (collide_sphere(col, c, 0.35f, &nrm, &pen)) return false;
        if (collide_sphere(col, p + V3(0, 0.4f, 0), 0.3f, &nrm, &pen)) return false;
    }
    return true;
}
// neighbour of node ni along +x (dir 0), -x (1), +z (2), -z (3); returns node or -1
static int node_neighbor(int ni, int dir) {
    const RoadNode& n = W.nodes[ni];
    for (int k = 0; k < n.nEdge; k++) {
        const RoadEdge& e = W.edges[n.edge[k]];
        if (!e.grid) continue;
        int o = e.a == ni ? e.b : e.a;
        v3 d = W.nodes[o].p - n.p;
        int dd = e.axis == 0 ? (d.x > 0 ? 0 : 1) : (d.z > 0 ? 2 : 3);
        if (dd == dir) return o;
    }
    return -1;
}
static bool road_toward(int ni, int dir) {
    // any road (grid or rural) leaving the node in that direction?
    const RoadNode& n = W.nodes[ni];
    for (int k = 0; k < n.nEdge; k++) {
        const RoadEdge& e = W.edges[n.edge[k]];
        int o = e.a == ni ? e.b : e.a;
        v3 d = norm(flat(W.nodes[o].p - n.p));
        if (dir == 0 && d.x > 0.7f) return true;
        if (dir == 1 && d.x < -0.7f) return true;
        if (dir == 2 && d.z > 0.7f) return true;
        if (dir == 3 && d.z < -0.7f) return true;
    }
    return false;
}

// may a pedestrian cross the road that runs along `axis` at node ni right now?
static bool crossing_ok(int ni, int axis, v3 crossPt) {
    const RoadNode& n = W.nodes[ni];
    if (n.light) {
        float tt = fmodf(g_gameClock + n.lightPhase, 26.0f);
        if (axis == 0) return tt >= 13.5f && 26.0f - tt > 5.0f;
        return tt >= 0.5f && 13.0f - tt > 5.0f;
    }
    // no light: wait for a gap in the traffic
    for (int i = 0; i < MAX_VEHICLES; i++) {
        const Vehicle& v = g_veh[i];
        if (!v.active || v.wrecked) continue;
        v3 d = crossPt - v.rb.pos;
        float dd = len_xz(d);
        if (dd > 35.0f) continue;
        float sp = len(v.rb.vel);
        if (dd < 7.0f) return false;
        if (sp > 2.0f && dot(v.rb.vel, d) > 0) return false;
    }
    return true;
}

// choose what to do at a corner: walk on along a road, or cross one
static void nav_choose(Ped& p) {
    int ni = p.navNode;
    int sx = p.navSx, sz = p.navSz;
    int dirX = sx > 0 ? 0 : 1, dirZ = sz > 0 ? 2 : 3;
    struct Opt { int kind; int dir; } opts[4];
    int n = 0;
    // 0 = along x, 1 = along z, 2 = cross the x road, 3 = cross the z road
    if (p.navCame != 0 && node_neighbor(ni, dirX) >= 0) opts[n++] = {0, dirX};
    if (p.navCame != 1 && node_neighbor(ni, dirZ) >= 0) opts[n++] = {1, dirZ};
    if (p.navCame != 2) opts[n++] = {2, dirX};
    if (p.navCame != 3) opts[n++] = {3, dirZ};
    if (n == 0) { p.act = ACT_WANDER; return; }
    Opt o = opts[rng_int(&g_crowdRng, n)];
    p.navState = 0;
    p.waitT = 0;
    if (o.kind == 0 || o.kind == 1) {
        int nb = node_neighbor(ni, o.dir);
        if (nb < 0 || !W.nodes[nb].grid) { p.act = ACT_WANDER; return; }
        p.navNode = nb;
        // the corner on our side of the next intersection
        if (o.kind == 0) { p.navSx = -sx; p.navSz = sz; p.navCame = 0; }
        else { p.navSx = sx; p.navSz = -sz; p.navCame = 1; }
        p.navGoal = corner_pos(nb, p.navSx, p.navSz);
    } else {
        bool roadThere = road_toward(ni, o.dir);
        int nsx = o.kind == 3 ? -sx : sx, nsz = o.kind == 2 ? -sz : sz;
        p.navGoal = corner_pos(ni, nsx, nsz);
        p.navSx = nsx; p.navSz = nsz;
        p.navCame = o.kind;
        p.navState = roadThere ? 1 : 2;   // 1 = wait at the curb, 2 = walk across
        p.navAxis = o.kind == 2 ? 0 : 1;
        p.waitT = 0;
    }
}

static bool start_sidewalk_nav(Ped& p) {
    RoadHit rh;
    if (!road_nearest(p.ch.pos.x, p.ch.pos.z, 30.0f, &rh)) return false;
    const RoadEdge& e = W.edges[rh.edge];
    if (!e.grid || e.sideW <= 0) return false;
    int a = e.a, b = e.b;
    if (!W.nodes[a].grid || !W.nodes[b].grid) return false;
    int target = rng_chance(&g_crowdRng, 0.5f) ? a : b;
    const RoadNode& n = W.nodes[target];
    p.navNode = target;
    p.navSx = p.ch.pos.x >= n.p.x ? 1 : -1;
    p.navSz = p.ch.pos.z >= n.p.z ? 1 : -1;
    p.navCame = e.axis == 0 ? 0 : 1;
    p.navGoal = corner_pos(target, p.navSx, p.navSz);
    p.navState = 0;
    p.act = ACT_SIDEWALK;
    return true;
}

// ---------------------------------------------------------------------
//  Per-ped behaviour (called for ambient peds)
// ---------------------------------------------------------------------
static void spot_release(Ped& p) {
    if (p.spot >= 0 && p.spot < g_spots.count) {
        Spot& s = g_spots[p.spot];
        if (s.kind == SPOT_VOLLEY && s.court >= 0 && p.courtSlot >= 0 && p.courtSlot < 4) g_courts[s.court].players[p.courtSlot] = -1;
        s.ped = -1;
    }
    p.spot = -1;
}

// something scary happened: stop whatever the ped was doing
static void crowd_interrupt(Ped& p) {
    if (p.act == ACT_SWIM) return;
    if (p.act == ACT_SIT || p.act == ACT_LIE || p.act == ACT_VOLLEY) {
        p.ch.pos.y = world_ground(p.ch.pos + V3(0, 1, 0), 1.0f);
        p.ch.tumble = qidentity();
        if (p.ch.state == CS_SIT || p.ch.state == CS_LIE) p.ch.state = CS_WALK;
    }
    if (p.ch.state == CS_DANCE) p.ch.state = CS_WALK;
    spot_release(p);
    p.ch.pose = POSE_NONE;
    p.act = ACT_WANDER;
}

static void ped_despawn(Ped& p) {
    spot_release(p);
    p.active = false;
}

static void ped_steer_to(Ped& p, v3 goal, float speed, float dt) {
    Character& c = p.ch;
    v3 d = flat(goal - c.pos);
    float l = len(d);
    v3 want = l > 0.05f ? d / l * minf(speed, l * 2.0f) : V3(0, 0, 0);
    c.vel.x = approach_exp(c.vel.x, want.x, 6.0f, dt);
    c.vel.z = approach_exp(c.vel.z, want.z, 6.0f, dt);
}

// returns true if handled (false = fall back to the old wander logic)
static bool crowd_ped_update(Ped& p, int self, float dt) {
    Character& c = p.ch;
    c.poseT += dt;
    p.actT -= dt;
    switch (p.act) {
        case ACT_SIT: case ACT_LIE: {
            if (p.spot >= 0) {
                Spot& s = g_spots[p.spot];
                c.pos = s.p;
                c.yaw = s.yaw;
                c.vel = V3(0, 0, 0);
            }
            if (p.actT <= 0) {
                // get up and walk away
                spot_release(p);
                c.state = CS_WALK;
                c.pose = POSE_NONE;
                c.tumble = qidentity();
                c.pos.y = world_ground(c.pos + V3(0, 1, 0), 1.0f);
                p.act = ACT_WANDER;
                p.mode = PED_WANDER;
                ped_pick_wander_target(p);
            }
            return true;
        }
        case ACT_CHAT: case ACT_DANCE: {
            c.vel = V3(0, 0, 0);
            c.yaw += wrap_angle(p.chatYaw - c.yaw) * saturate(dt * 4.0f);
            if (p.act == ACT_CHAT) {
                // take turns talking
                float ph = fmodf(c.poseT + p.timer, 9.0f);
                c.pose = ph < 4.0f ? POSE_CHAT : (ph < 6.5f ? POSE_CROSSED : POSE_NONE);
            }
            c.animSpeed = 0;
            if (p.actT <= 0) {
                c.state = CS_WALK;
                c.pose = c.held == HELD_PHONE ? POSE_PHONE : POSE_NONE;
                if (!start_sidewalk_nav(p)) { p.act = ACT_WANDER; ped_pick_wander_target(p); }
            }
            return true;
        }
        case ACT_SWIM: {
            c.state = CS_SWIM;
            float ws = wave_height(c.pos.x, c.pos.z);
            if (p.actT <= 0 || len2(flat(p.target - c.pos)) < 2.0f) {
                p.target = c.pos + V3(rng_range(&g_crowdRng, -12, 12), 0, rng_range(&g_crowdRng, -25, 25));
                float tth = terrain_height(p.target.x, p.target.z);
            if (tth > -0.9f) p.target.x += 8.0f;
            else if (tth < -3.0f) p.target.x -= 10.0f;
                p.actT = rng_range(&g_crowdRng, 8, 20);
            }
            ped_steer_to(p, p.target, 0.9f, dt);
            c.pos.x += c.vel.x * dt;
            c.pos.z += c.vel.z * dt;
            c.pos.y = ws - 0.78f;
            if (len_xz(c.vel) > 0.1f) c.yaw += wrap_angle(atan2f(-c.vel.x, -c.vel.z) - c.yaw) * saturate(dt * 3.0f);
            c.animPhase += dt * 4.0f;
            return true;
        }
        case ACT_VOLLEY: {
            if (p.spot >= 0) {
                Spot& s = g_spots[p.spot];
                Court& ct = g_courts[s.court];
                // shuffle a little towards the ball
                v3 bp = lerp(ct.ballFrom, ct.ballTo, saturate(ct.ballT / ct.ballDur));
                v3 home = s.p;
                v3 goal = home + flat(bp - home) * 0.15f;
                ped_steer_to(p, goal, 2.5f, dt);
                c.pos.x += c.vel.x * dt;
                c.pos.z += c.vel.z * dt;
                c.pos.y = terrain_height(c.pos.x, c.pos.z);
                v3 tb = flat(bp - c.pos);
                if (len2(tb) > 0.01f) c.yaw = atan2f(-tb.x, -tb.z);
                c.pose = ct.target == p.courtSlot && ct.ballT > ct.ballDur * 0.6f ? POSE_CHEER : POSE_VOLLEY;
                c.animSpeed = len_xz(c.vel) / 2.4f;
                c.animPhase += len_xz(c.vel) * dt * 3.2f;
            }
            if (p.actT <= 0) {
                if (p.spot >= 0) { Spot& s = g_spots[p.spot]; g_courts[s.court].players[p.courtSlot] = -1; }
                spot_release(p);
                c.pose = POSE_NONE;
                p.act = ACT_WANDER;
                ped_pick_wander_target(p);
            }
            return true;
        }
        case ACT_SIDEWALK: case ACT_JOG: case ACT_WORK: {
            if (p.mode == PED_FLEE) return false;
            float speed = p.speed * (p.act == ACT_JOG ? 2.3f : 1.0f);
            if (p.act == ACT_WORK) {
                // workers potter around their spot
                if (p.actT <= 0 || dist_xz(c.pos, p.target) < 1.0f) {
                    p.target = p.home + V3(rng_range(&g_crowdRng, -8, 8), 0, rng_range(&g_crowdRng, -8, 8));
                    p.actT = rng_range(&g_crowdRng, 4, 10);
                    c.pose = rng_chance(&g_crowdRng, 0.4f) ? POSE_HIPS : POSE_NONE;
                }
                bool pause = fmodf(c.poseT, 9.0f) < 4.0f;
                ped_steer_to(p, p.target, pause ? 0.0f : speed * 0.8f, dt);
                break;
            }
            if (p.act == ACT_JOG && p.navNode < 0) { if (!start_sidewalk_nav(p)) { p.act = ACT_WANDER; return false; } }
            if (p.navNode < 0 || p.navNode >= W.nodes.count) { p.act = ACT_WANDER; return false; }
            if (p.navState == 0) {
                ped_steer_to(p, p.navGoal, speed, dt);
                if (dist_xz(c.pos, p.navGoal) < 1.2f) nav_choose(p);
            } else if (p.navState == 1) {
                // wait at the curb for the walk signal
                v3 curb = lerp(c.pos, p.navGoal, 0.0f);
                ped_steer_to(p, curb, 0.0f, dt);
                v3 to = flat(p.navGoal - c.pos);
                if (len2(to) > 0.01f) c.yaw += wrap_angle(atan2f(-to.x, -to.z) - c.yaw) * saturate(dt * 5.0f);
                p.waitT += dt;
                v3 mid = lerp(c.pos, p.navGoal, 0.5f);
                if (crossing_ok(p.navNode, p.navAxis, mid)) p.navState = 2;
                else if (p.waitT > 40.0f) nav_choose(p);
                if (c.held == HELD_NONE && p.waitT > 3.0f) c.pose = POSE_CROSSED;
            } else {
                if (c.pose == POSE_CROSSED) c.pose = POSE_NONE;
                ped_steer_to(p, p.navGoal, speed * 1.25f, dt);
                if (dist_xz(c.pos, p.navGoal) < 1.2f) { p.navState = 0; nav_choose(p); }
            }
            break;
        }
        default:
            return false;
    }
    // shared movement for walkers
    c.pos.x += c.vel.x * dt;
    c.pos.z += c.vel.z * dt;
    // stay on the sidewalk unless crossing at a zebra (handles roads that overlap or change width)
    if ((p.act == ACT_SIDEWALK || p.act == ACT_JOG) && p.navState != 2) {
        RoadHit rh;
        if (road_nearest(c.pos.x, c.pos.z, 20.0f, &rh)) {
            const RoadEdge& e = W.edges[rh.edge];
            if (e.type != ROAD_RUNWAY && e.type != ROAD_APRON && rh.dist < e.halfW + 0.2f) {
                v3 right = V3(-rh.dir.z, 0, rh.dir.x);
                float side = rh.lateral >= 0 ? 1.0f : -1.0f;
                float push = minf(e.halfW + 0.6f - rh.dist, 3.0f * dt + 0.05f);
                c.pos += right * (side * push);
                // the goal is on the wrong spot as well: nudge it the same way
                p.navGoal = onto_sidewalk(p.navGoal);
            }
        }
    }
    float sp = len_xz(c.vel);
    if (sp > 0.2f) c.yaw += wrap_angle(atan2f(-c.vel.x, -c.vel.z) - c.yaw) * saturate(dt * 8.0f);
    float g = world_ground(c.pos + V3(0, 0.8f, 0), 0.0f);
    c.pos.y = approach_exp(c.pos.y, g, 20.0f, dt);
    character_collide_static(c, 0.3f);
    c.animSpeed = sp / 2.4f;
    c.animPhase += sp * dt * 3.2f;
    (void)self;
    return true;
}

// keep people from walking through each other
static void crowd_separation(float dt) {
    for (int i = 0; i < MAX_PEDS; i++) {
        Ped& a = g_peds[i];
        if (!a.active || a.dead || a.ch.state != CS_WALK) continue;
        for (int k = i + 1; k < MAX_PEDS; k++) {
            Ped& b = g_peds[k];
            if (!b.active || b.dead || b.ch.state != CS_WALK) continue;
            v3 d = flat(b.ch.pos - a.ch.pos);
            float l2 = len2(d);
            if (l2 > 0.64f || l2 < 1e-6f) continue;
            float l = sqrtf(l2);
            v3 push = d / l * ((0.8f - l) * 0.5f);
            bool aStill = a.act == ACT_CHAT || a.act == ACT_SIT || a.act == ACT_LIE;
            bool bStill = b.act == ACT_CHAT || b.act == ACT_SIT || b.act == ACT_LIE;
            if (!aStill) a.ch.pos -= push * (bStill ? 2.0f : 1.0f);
            if (!bStill) b.ch.pos += push * (aStill ? 2.0f : 1.0f);
        }
    }
    (void)dt;
}

// ---------------------------------------------------------------------
//  Spawning
// ---------------------------------------------------------------------
static int crowd_new_ped(v3 pos, float yaw, int district, int* actOut) {
    int slot = ped_alloc();
    if (slot < 0) return -1;
    Ped& p = g_peds[slot];
    int held = HELD_NONE, act = ACT_SIDEWALK;
    Look l = crowd_look(district, &g_pedRng, &held, &act);
    character_init(p.ch, pos, yaw, l);
    p.ch.held = (u8)held;
    p.ch.heldCol = (u8)rng_int(&g_crowdRng, 6);
    p.ch.pose = held == HELD_PHONE && rng_chance(&g_crowdRng, 0.6f) ? POSE_PHONE : POSE_NONE;
    p.ch.poseT = rng_range(&g_crowdRng, 0, 10);
    p.speed = district == DIST_DOWNTOWN ? rng_range(&g_pedRng, 1.35f, 1.7f) : rng_range(&g_pedRng, 1.1f, 1.5f);
    p.mode = PED_WANDER;
    p.spot = -1;
    p.navNode = -1;
    p.home = pos;
    p.beach = district == DIST_BEACH;
    *actOut = act;
    return slot;
}

static float g_crowdWarm = 4.0f;   // seconds of "fill the scene" after a start or teleport
static v3 g_crowdLastCenter;

static bool spawn_far_enough(v3 sp, v3 center, bool still = false) {
    float d = dist_xz(sp, center);
    if (g_crowdWarm > 0) return d > 10.0f && d < 175.0f;
    if (d < 30.0f || d > 175.0f) return false;
    // people who just sit or lie there can appear in view further away; walkers only out of sight
    if (d < (still ? 55.0f : 90.0f) && point_visible_to_camera(sp, G.cam.pos, g_camFwdFlat)) return false;
    return true;
}

static int crowd_count_act(int act) {
    int n = 0;
    for (int i = 0; i < MAX_PEDS; i++) if (g_peds[i].active && g_peds[i].act == act) n++;
    return n;
}

static void crowd_spawn(v3 center, int count, int want) {
    if (dist_xz(center, g_crowdLastCenter) > 150.0f) g_crowdWarm = 4.0f;   // teleported
    g_crowdLastCenter = center;
    int district = district_at(center.x, center.z);
    bool beachy = district == DIST_BEACH || (terrain_height(center.x, center.z) < 6.0f && center.x > 1100);
    if (beachy) want = want * 8 / 5;
    if (count >= want) return;
    float r = rng_f(&g_crowdRng);
    // volleyball courts nearby get their four players first
    for (int ci = 0; ci < g_nCourts && G.hours > 8.0f && G.hours < 19.5f; ci++) {
        Court& ct = g_courts[ci];
        if (dist_xz(ct.c, center) > 160.0f) continue;
        for (int si = 0; si < g_spots.count; si++) {
            Spot& s = g_spots[si];
            if (s.kind != SPOT_VOLLEY || s.court != ci || s.ped >= 0) continue;
            if (!spawn_far_enough(s.p, center, true)) continue;
            int act;
            int pi = crowd_new_ped(s.p, s.yaw, DIST_BEACH, &act);
            if (pi < 0) return;
            Ped& p = g_peds[pi];
            p.spot = si; s.ped = pi;
            p.courtSlot = s.slot;
            ct.players[s.slot] = pi;
            p.act = ACT_VOLLEY;
            p.actT = rng_range(&g_crowdRng, 90, 240);
            p.ch.held = HELD_NONE;
            p.ch.look.top = rng_chance(&g_crowdRng, 0.5f) ? TOP_SWIM : TOP_TANK;
            p.ch.look.bottom = BOT_SWIM;
            p.ch.look.hat = HAT_NONE;
            p.ch.state = CS_WALK;
            return;
        }
    }
    // 1) activity spots (benches, towels, loungers, volleyball)
    if (r < (beachy ? 0.62f : 0.18f) && g_spots.count > 0) {
        int cand[24], nc = 0;
        for (int tries = 0; tries < 60 && nc < 24; tries++) {
            int si = rng_int(&g_crowdRng, g_spots.count);
            if (g_spots[si].ped >= 0 || g_spots[si].kind == SPOT_VOLLEY) continue;
            if (dist_xz(g_spots[si].p, center) > 175.0f) continue;
            cand[nc++] = si;
        }
        // closest first
        for (int a = 0; a < nc; a++)
            for (int b = a + 1; b < nc; b++)
                if (dist2(g_spots[cand[b]].p, center) < dist2(g_spots[cand[a]].p, center)) { int t = cand[a]; cand[a] = cand[b]; cand[b] = t; }
        for (int ci = 0; ci < nc; ci++) {
            int si = cand[ci];
            Spot& s = g_spots[si];
            if (s.ped >= 0 || !spawn_far_enough(s.p, center, true)) continue;
            if (s.kind == SPOT_TOWEL_LIE || s.kind == SPOT_TOWEL_SIT || s.kind == SPOT_LOUNGER)
                if (G.hours < 7.5f || G.hours > 19.5f) continue;   // nobody sunbathes at night
            int act;
            int pi = crowd_new_ped(s.p, s.yaw, DIST_BEACH * (s.kind != SPOT_BENCH) + district * (s.kind == SPOT_BENCH), &act);
            if (pi < 0) return;
            Ped& p = g_peds[pi];
            p.spot = si;
            s.ped = pi;
            p.actT = rng_range(&g_crowdRng, 40, 160);
            Character& c = p.ch;
            c.held = HELD_NONE;
            if (s.kind == SPOT_BENCH) {
                c.state = CS_SIT; c.pose = POSE_NONE; p.act = ACT_SIT;
                if (rng_chance(&g_crowdRng, 0.3f)) { c.held = HELD_PHONE; }
            } else if (s.kind == SPOT_TOWEL_SIT) {
                c.state = CS_SIT; c.pose = POSE_SIT_GROUND; p.act = ACT_SIT;
            } else if (s.kind == SPOT_TOWEL_LIE || s.kind == SPOT_LOUNGER) {
                c.state = CS_LIE; p.act = ACT_LIE;
                c.pose = rng_chance(&g_crowdRng, 0.4f) ? POSE_SUNBATHE_HANDS : POSE_SUNBATHE;
                // on the back, head towards the lounger's backrest
                c.tumble = qyaw(s.yaw + PI) * qaxis(V3(1, 0, 0), PI * 0.5f);
                c.look.top = TOP_SWIM; c.look.bottom = BOT_SWIM; c.look.shoeStyle = SHOE_SANDAL;
                if (c.look.hat == HAT_CAP) c.look.hat = HAT_NONE;
            } else if (s.kind == SPOT_VOLLEY) {
                Court& ct = g_courts[s.court];
                int slot = s.slot;
                ct.players[slot] = pi;
                p.courtSlot = slot;
                p.act = ACT_VOLLEY;
                c.look.top = rng_chance(&g_crowdRng, 0.5f) ? TOP_SWIM : TOP_TANK;
                c.look.bottom = BOT_SWIM;
                c.state = CS_WALK;
            }
            return;
        }
    }
    // 2) swimmers off the beach
    if (beachy && r < 0.66f && G.hours > 8.0f && G.hours < 19.0f && crowd_count_act(ACT_SWIM) < want / 7) {
        for (int tries = 0; tries < 15; tries++) {
            v3 sp = center + V3(rng_range(&g_crowdRng, -120, 160), 0, rng_range(&g_crowdRng, -150, 150));
            float th = terrain_height(sp.x, sp.z);
            if (th > -0.9f || th < -2.6f) continue;
            if (!spawn_far_enough(sp, center, true)) continue;
            int act;
            int pi = crowd_new_ped(sp, rng_range(&g_crowdRng, 0, TAU), DIST_BEACH, &act);
            if (pi < 0) return;
            Ped& p = g_peds[pi];
            p.act = ACT_SWIM;
            p.ch.state = CS_SWIM;
            p.ch.look.top = TOP_SWIM; p.ch.look.bottom = BOT_SWIM; p.ch.held = HELD_NONE; p.ch.pose = POSE_NONE;
            p.ch.look.hat = HAT_NONE; p.ch.look.glasses = 0;
            p.target = sp;
            p.actT = 0;
            p.keepSwim = true;
            return;
        }
    }
    // 3) sidewalk walkers, chatting groups, workers
    if (W.pedPoints.count == 0) return;
    for (int tries = 0; tries < 30; tries++) {
        int pi0 = rng_int(&g_pedRng, W.pedPoints.count);
        v3 sp = W.pedPoints[pi0];
        if (!spawn_far_enough(sp, center)) continue;
        sp += V3(rng_range(&g_pedRng, -2, 2), 0, rng_range(&g_pedRng, -2, 2));
        sp.y = world_ground(sp + V3(0, 1, 0), 1.0f);
        int d = district_at(sp.x, sp.z);
        bool night = G.hours > 21.0f || G.hours < 4.0f;
        bool group = rng_chance(&g_crowdRng, d == DIST_BEACH ? 0.12f : 0.07f) && crowd_count_act(ACT_CHAT) + crowd_count_act(ACT_DANCE) < want / 6;
        if (group) {
            int n = 2 + rng_int(&g_crowdRng, 2);
            float baseA = rng_range(&g_crowdRng, 0, TAU);
            bool dance = night && rng_chance(&g_crowdRng, 0.5f) && (d == DIST_DOWNTOWN || d == DIST_BEACH);
            bool free = spot_clear(sp);
            for (int k = 0; k < n && free; k++) {
                float a = baseA + k * TAU / n;
                free = spot_clear(sp + V3(cosf(a), 0, sinf(a)) * 0.75f);
            }
            if (!free) continue;
            for (int k = 0; k < n; k++) {
                float a = baseA + k * TAU / n;
                v3 pp = sp + V3(cosf(a), 0, sinf(a)) * 0.75f;
                pp.y = world_ground(pp + V3(0, 1, 0), 1.0f);
                int act;
                int pi = crowd_new_ped(pp, 0, d, &act);
                if (pi < 0) return;
                Ped& p = g_peds[pi];
                v3 toC = flat(sp - pp);
                p.chatYaw = atan2f(-toC.x, -toC.z);
                p.ch.yaw = p.chatYaw;
                p.act = dance ? ACT_DANCE : ACT_CHAT;
                p.ch.state = dance ? CS_DANCE : CS_WALK;
                p.actT = rng_range(&g_crowdRng, 20, 70);
                p.timer = k * 3.0f;
                if (p.ch.held == HELD_SURFBOARD || p.ch.held == HELD_SUITCASE) p.ch.held = HELD_NONE;
            }
            return;
        }
        if (!spot_clear(sp)) continue;
        int act;
        int pi = crowd_new_ped(sp, rng_range(&g_pedRng, 0, TAU), d, &act);
        if (pi < 0) return;
        Ped& p = g_peds[pi];
        p.act = act;
        if (act == ACT_WORK) { p.home = sp; p.target = sp; p.actT = 0; }
        else if (!start_sidewalk_nav(p)) { p.act = ACT_WANDER; ped_pick_wander_target(p); }
        if (act == ACT_JOG && p.act != ACT_JOG) p.act = ACT_JOG;
        return;
    }
}

// ---------------------------------------------------------------------
//  Rendering: towels, volleyball nets and balls
// ---------------------------------------------------------------------
static void crowd_update_courts(float dt) {
    if (g_crowdWarm > 0) g_crowdWarm -= dt;
    for (int i = 0; i < g_nCourts; i++) {
        Court& c = g_courts[i];
        int alive[4], n = 0;
        for (int k = 0; k < 4; k++) if (c.players[k] >= 0 && g_peds[c.players[k]].active && g_peds[c.players[k]].act == ACT_VOLLEY) alive[n++] = k;
        if (n < 2) { c.ballT = 0; continue; }
        c.ballT += dt;
        if (c.ballT >= c.ballDur) {
            c.ballT = 0;
            c.hitter = c.target;
            // hit to someone on the other side if possible
            int tgt = alive[rng_int(&g_crowdRng, n)];
            for (int t = 0; t < 4; t++) {
                int cand = alive[rng_int(&g_crowdRng, n)];
                if ((cand < 2) != (c.hitter < 2)) { tgt = cand; break; }
            }
            c.target = tgt;
            Ped& h = g_peds[c.players[c.hitter] >= 0 ? c.players[c.hitter] : c.players[alive[0]]];
            Ped& t = g_peds[c.players[tgt]];
            c.ballFrom = h.ch.pos + V3(0, 1.9f, 0);
            c.ballTo = t.ch.pos + V3(0, 1.4f, 0);
            c.ballDur = rng_range(&g_crowdRng, 1.1f, 1.7f);
        }
    }
}

static void crowd_render(v3 cam, float t) {
    for (int i = 0; i < g_spots.count; i++) {
        const Spot& s = g_spots[i];
        if (s.kind != SPOT_TOWEL_LIE && s.kind != SPOT_TOWEL_SIT) continue;
        if (dist2(s.p, cam) > 220.0f * 220.0f) continue;
        quat q = qyaw(s.yaw);
        dyn_add(MESH_BOX_CENTER, inst_make(s.p + V3(0, 0.02f, 0), q, V3(0.95f, 0.02f, 1.9f), V4(hex3(s.color), 1), V4((float)MAT_CLOTH, 0, 0, 0)));
        dyn_add(MESH_BOX_CENTER, inst_make(s.p + V3(0, 0.025f, 0) + qrot(q, V3(0, 0, 0.75f)), q, V3(0.96f, 0.021f, 0.12f), V4(1, 1, 1, 1), V4((float)MAT_CLOTH, 0, 0, 0)));
    }
    for (int i = 0; i < g_nCourts; i++) {
        Court& c = g_courts[i];
        if (dist2(c.c, cam) > 300.0f * 300.0f) continue;
        quat q = qyaw(c.yaw);
        for (int k = -1; k <= 1; k += 2) {
            v3 post = c.c + qrot(q, V3(0, 1.2f, k * 4.2f));
            dyn_add(MESH_CYL, inst_make(post - V3(0, 1.2f, 0), q, V3(0.05f, 2.45f, 0.05f), V4(0.9f, 0.9f, 0.9f, 1), V4((float)MAT_METAL, 0, 0, 0)));
        }
        dyn_add(MESH_BOX_CENTER, inst_make(c.c + V3(0, 2.15f, 0), q, V3(0.02f, 0.6f, 8.4f), V4(0.15f, 0.15f, 0.18f, 1), V4((float)MAT_CLOTH, 0, 0, 0)));
        dyn_add(MESH_BOX_CENTER, inst_make(c.c + V3(0, 2.46f, 0), q, V3(0.03f, 0.06f, 8.4f), V4(1, 1, 1, 1), V4((float)MAT_CLOTH, 0, 0, 0)));
        // court lines
        dyn_add(MESH_BOX_CENTER, inst_make(c.c + V3(0, 0.03f, 0), q, V3(16.0f, 0.01f, 8.0f), V4(0.92f, 0.86f, 0.7f, 1), V4((float)MAT_SAND, 0, 0, 0)));
        if (c.ballT > 0 || c.ballDur > 0) {
            float u = saturate(c.ballT / maxf(c.ballDur, 0.01f));
            v3 bp = lerp(c.ballFrom, c.ballTo, u) + V3(0, sinf(u * PI) * 3.2f, 0);
            if (len2(c.ballFrom) > 1.0f) dyn_add(MESH_SPHERE, inst_make(bp, qaxis(V3(1, 0, 0), t * 6.0f), V3(0.11f, 0.11f, 0.11f), V4(0.97f, 0.94f, 0.85f, 1), V4((float)MAT_PLAIN, 0, 0, 0)));
        }
    }
}
