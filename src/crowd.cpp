// =====================================================================
//  NEON PALMS - crowd.cpp
//  Ambient people that behave differently per place: office workers
//  downtown, sunbathers on towels and swimmers at the beach, workers in
//  the port, joggers in the suburbs, travellers at the airport. City
//  pedestrians walk corner to corner on the sidewalks and cross at the
//  zebra crossings when their light turns red for the cars.
// =====================================================================

enum SpotKind { SPOT_BENCH, SPOT_TOWEL_LIE, SPOT_TOWEL_SIT, SPOT_LOUNGER, SPOT_VOLLEY, SPOT_CAFE, SPOT_BUS_SIT, SPOT_BUS_STAND };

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

static bool spot_clear(v3 p);
static bool spot_open_now(const Spot& s);
struct Ped;
static void spot_occupy(Ped& p, int pi, int si, bool fresh);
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
        } else if (pr.type == PROP_CAFE) {
            // two chairs facing each other across the table
            for (int k = -1; k <= 1; k += 2) {
                Spot s;
                s.p = pr.p + qrot(qyaw(pr.yaw), V3(0, 0, k * 0.63f));
                s.yaw = pr.yaw + (k < 0 ? PI : 0.0f);
                s.kind = SPOT_CAFE; s.ped = -1; s.color = 0; s.court = -1; s.slot = 0;
                g_spots.push(s);
            }
        } else if (pr.type == PROP_SHELTER) {
            quat q = qyaw(pr.yaw);
            for (int k = -1; k <= 1; k++) {
                Spot s;
                s.p = pr.p + qrot(q, V3(k * 0.85f, 0, 0.33f));
                s.yaw = pr.yaw; s.kind = SPOT_BUS_SIT; s.ped = -1; s.color = 0; s.court = -1; s.slot = 0;
                g_spots.push(s);
            }
            for (int k = 0; k < 2; k++) {
                Spot s;
                s.p = pr.p + qrot(q, V3(k ? -2.3f : 2.35f, 0, k ? 0.1f : -0.05f));
                s.p.y = world_ground(s.p + V3(0, 1, 0), 1.0f);
                if (!spot_clear(s.p)) continue;
                s.yaw = pr.yaw + (k ? 0.35f : -0.35f);
                s.kind = SPOT_BUS_STAND; s.ped = -1; s.color = 0; s.court = -1; s.slot = 0;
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
    int nCafe = 0, nBus = 0;
    for (int i = 0; i < g_spots.count; i++) { nCafe += g_spots[i].kind == SPOT_CAFE; nBus += g_spots[i].kind == SPOT_BUS_SIT || g_spots[i].kind == SPOT_BUS_STAND; }
    log_msg("crowd: %d activity spots (%d cafe seats, %d at bus stops), %d volleyball courts", g_spots.count, nCafe, nBus, g_nCourts);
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
    // people notice you: turn the head towards the player when close, or glance around while idle
    {
        v3 toP = flat(G.player.ch.pos - c.pos);
        float d2 = len2(toP);
        float want = 0;
        if (d2 < 64.0f && d2 > 0.3f && G.player.ch.state != CS_IN_VEHICLE) {
            float a = wrap_angle(atan2f(-toP.x, -toP.z) - c.yaw);
            if (fabsf(a) < 1.8f) want = clampf(a, -1.05f, 1.05f);
        } else if (c.state == CS_SIT || p.act == ACT_WAIT || p.act == ACT_WORK) {
            float g = sinf(c.poseT * 0.37f + (float)self * 1.3f);
            want = g > 0.75f ? 0.65f : (g < -0.8f ? -0.55f : 0.0f);
        }
        if (c.pose == POSE_PHONE || p.act == ACT_SWIM || c.state == CS_LIE) want = 0;
        c.headYaw += (want - c.headYaw) * saturate(dt * 3.5f);
    }
    // rain: umbrellas up, and nobody stays on a towel or an open bench
    if (G.weather.rain > 0.35f) {
        u32 h = hash_u32((u32)self * 7919u + 17u);
        bool walking = c.state == CS_WALK && (p.act == ACT_SIDEWALK || p.act == ACT_WANDER || p.act == ACT_WAIT || p.act == ACT_CHAT || p.act == ACT_BOARD);
        if (walking && (c.held == HELD_NONE || c.held == HELD_COFFEE) && (h & 255) < 175) { c.held = HELD_UMBRELLA; if (c.pose == POSE_PHONE) c.pose = POSE_NONE; }
        bool exposed = p.act == ACT_LIE || p.act == ACT_VOLLEY ||
                       (p.act == ACT_SIT && p.spot >= 0 && (g_spots[p.spot].kind == SPOT_TOWEL_SIT || g_spots[p.spot].kind == SPOT_BENCH));
        if (exposed && p.actT > 6.0f) p.actT = 1.0f + (float)((h >> 8) & 63) * 0.08f;
    } else if (c.held == HELD_UMBRELLA && G.weather.rain < 0.08f) {
        c.held = HELD_NONE;
    }
    switch (p.act) {
        case ACT_SIT: case ACT_LIE: {
            if (p.spot >= 0) {
                Spot& s = g_spots[p.spot];
                c.pos = s.p;
                c.yaw = s.yaw;
                c.vel = V3(0, 0, 0);
            }
            if (p.actT <= 0) {
                // get up and walk away (city people back onto the sidewalk)
                bool city = p.spot >= 0 && (g_spots[p.spot].kind == SPOT_BENCH || g_spots[p.spot].kind == SPOT_CAFE || g_spots[p.spot].kind == SPOT_BUS_SIT);
                if (p.spot >= 0 && g_spots[p.spot].kind == SPOT_CAFE) {
                    // step out from behind the table first
                    c.pos += qrot(qyaw(c.yaw), V3(0, 0, 0.45f));
                }
                spot_release(p);
                c.state = CS_WALK;
                c.pose = c.held == HELD_PHONE ? POSE_PHONE : POSE_NONE;
                if (c.held == HELD_COFFEE && rng_chance(&g_crowdRng, 0.5f)) c.held = HELD_NONE;
                c.tumble = qidentity();
                c.pos.y = world_ground(c.pos + V3(0, 1, 0), 1.0f);
                p.act = ACT_WANDER;
                p.mode = PED_WANDER;
                p.sitCool = rng_range(&g_crowdRng, 90, 240);
                if (city) { p.act = ACT_SIDEWALK; if (!start_sidewalk_nav(p)) { p.act = ACT_WANDER; ped_pick_wander_target(p); } }
                else ped_pick_wander_target(p);
            }
            return true;
        }
        case ACT_WAIT: {
            // waiting for the bus: stand still, look up the street now and then
            c.vel = V3(0, 0, 0);
            c.animSpeed = 0;
            if (p.spot >= 0) {
                Spot& s = g_spots[p.spot];
                c.pos.x = s.p.x; c.pos.z = s.p.z;
                float lookAway = sinf(c.poseT * 0.23f + (float)self) > 0.55f ? 1.1f : 0.0f;
                c.yaw += wrap_angle(s.yaw + lookAway - c.yaw) * saturate(dt * 2.5f);
                if (c.held != HELD_PHONE) {
                    float ph = fmodf(c.poseT + (float)self * 2.0f, 16.0f);
                    c.pose = ph < 7.0f ? POSE_CROSSED : (ph < 9.0f ? POSE_HIPS : POSE_NONE);
                }
            }
            if (p.actT <= 0) {
                spot_release(p);
                p.sitCool = rng_range(&g_crowdRng, 90, 240);
                c.pose = c.held == HELD_PHONE ? POSE_PHONE : POSE_NONE;
                p.act = ACT_SIDEWALK;
                if (!start_sidewalk_nav(p)) { p.act = ACT_WANDER; ped_pick_wander_target(p); }
            }
            return true;
        }
        case ACT_BOARD: {
            // walk to the front door of the waiting bus and get on
            const Vehicle& bv = g_veh[p.boardVeh];
            bool open = p.boardVeh >= 0 && p.boardVeh < MAX_VEHICLES && bv.active && bv.type == VT_BUS && bv.aiWait > 0.0f && !bv.wrecked;
            if (!open || p.actT <= 0) {
                c.pose = c.held == HELD_PHONE ? POSE_PHONE : POSE_NONE;
                p.act = ACT_SIDEWALK;
                if (!start_sidewalk_nav(p)) { p.act = ACT_WANDER; ped_pick_wander_target(p); }
                return true;
            }
            v3 door = rb_local_to_world(&bv.rb, V3(1.7f, 0, -4.8f));
            c.pose = POSE_NONE;
            ped_steer_to(p, door, p.speed * 1.3f, dt);
            if (dist_xz(c.pos, door) < 0.75f) { ped_despawn(p); return true; }
            break;
        }
        case ACT_GOTO: {
            // walking up to a cafe chair, a bench or the bus stop
            if (p.spot < 0 || p.spot >= g_spots.count) {
                p.act = ACT_SIDEWALK;
                if (!start_sidewalk_nav(p)) { p.act = ACT_WANDER; return false; }
                break;
            }
            Spot& s = g_spots[p.spot];
            v3 goal = s.p;
            if (s.kind == SPOT_BENCH || s.kind == SPOT_BUS_SIT) goal = s.p + qrot(qyaw(s.yaw), V3(0, 0, -0.5f));
            else if (s.kind == SPOT_CAFE) {
                // come in from the open side of the chair
                v3 a = s.p + qrot(qyaw(s.yaw), V3(0.55f, 0, 0.05f)), b = s.p + qrot(qyaw(s.yaw), V3(-0.55f, 0, 0.05f));
                goal = dist2(a, c.pos) < dist2(b, c.pos) ? a : b;
            }
            ped_steer_to(p, goal, p.speed * 0.9f, dt);
            float dg = dist_xz(c.pos, goal);
            if (dg < 0.35f) { spot_occupy(p, self, p.spot, false); return true; }
            if (p.actT <= 0) {
                spot_release(p);
                p.sitCool = 30.0f;
                p.act = ACT_SIDEWALK;
                if (!start_sidewalk_nav(p)) { p.act = ACT_WANDER; return false; }
            }
            break;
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
            float speed = p.speed * (p.act == ACT_JOG ? 2.3f : 1.0f) * (G.weather.rain > 0.35f ? 1.22f : 1.0f);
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
                // now and then a passer-by sits down at a cafe, on a bench, or waits for the bus
                p.sitCool -= dt;
                if (p.act == ACT_SIDEWALK && p.sitCool <= 0 && G.weather.rain < 0.35f) {
                    p.sitCool = rng_range(&g_crowdRng, 1.5f, 3.0f);
                    int best = -1;
                    float bd = 16.0f;
                    for (int si = 0; si < g_spots.count; si++) {
                        const Spot& sp = g_spots[si];
                        if (sp.ped >= 0 || (sp.kind != SPOT_CAFE && sp.kind != SPOT_BENCH && sp.kind != SPOT_BUS_SIT && sp.kind != SPOT_BUS_STAND)) continue;
                        float d2 = sqr(sp.p.x - c.pos.x) + sqr(sp.p.z - c.pos.z);
                        if (d2 < bd) { bd = d2; best = si; }
                    }
                    if (best >= 0 && spot_open_now(g_spots[best])) {
                        int k = g_spots[best].kind;
                        float chance = k == SPOT_CAFE ? 0.10f : (k == SPOT_BENCH ? 0.06f : 0.16f);
                        if (rng_chance(&g_crowdRng, chance)) {
                            p.spot = best;
                            g_spots[best].ped = self;
                            p.act = ACT_GOTO;
                            p.actT = 14.0f;
                            p.sitCool = rng_range(&g_crowdRng, 90, 200);
                        }
                    }
                }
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
            bool aStill = a.act == ACT_CHAT || a.act == ACT_SIT || a.act == ACT_LIE || a.act == ACT_WAIT;
            bool bStill = b.act == ACT_CHAT || b.act == ACT_SIT || b.act == ACT_LIE || b.act == ACT_WAIT;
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
    p.sitCool = rng_range(&g_crowdRng, 5, 40);
    // older people: grey hair, slower, some with a walking cane
    float elderChance = district == DIST_SUBURB ? 0.16f : district == DIST_BEACH ? 0.12f : district == DIST_MIDTOWN ? 0.1f : district == DIST_DOWNTOWN ? 0.05f : 0.06f;
    if (act != ACT_JOG && act != ACT_WORK && rng_chance(&g_crowdRng, elderChance)) {
        Character& c = p.ch;
        static const u32 GREYS[] = {0xBDBDBD, 0xD8D8D8, 0xEDEDED, 0x9E9E9E, 0x6E6E6E};
        c.look.hair = GREYS[rng_int(&g_crowdRng, ARRAY_COUNT(GREYS))];
        if (!c.look.female && rng_chance(&g_crowdRng, 0.3f)) c.look.hairStyle = HAIR_BALD;
        else if (c.look.hairStyle == HAIR_AFRO || c.look.hairStyle == HAIR_PONY) c.look.hairStyle = c.look.female ? HAIR_BOB : HAIR_SHORT;
        if (c.look.hat == HAT_CAP && rng_chance(&g_crowdRng, 0.6f)) c.look.hat = HAT_SUN;
        c.look.bulk = maxf(c.look.bulk, 1.0f) * rng_range(&g_crowdRng, 1.0f, 1.12f);
        c.look.height *= 0.97f;
        if (c.look.top == TOP_TANK || c.look.top == TOP_SWIM) c.look.top = TOP_SHIRT;
        c.elder = rng_chance(&g_crowdRng, 0.35f) ? 2 : 1;
        if (c.elder == 2 && (c.held == HELD_COFFEE || c.held == HELD_SURFBOARD)) c.held = HELD_NONE;
        p.speed *= 0.68f;
    }
    // some people walk their dog
    float dogChance = district == DIST_SUBURB ? 0.16f : district == DIST_BEACH ? 0.09f : district == DIST_MIDTOWN ? 0.07f : district == DIST_DOWNTOWN ? 0.03f : 0.0f;
    if ((act == ACT_SIDEWALK || act == ACT_WANDER) && held != HELD_SURFBOARD && held != HELD_SUITCASE && rng_chance(&g_crowdRng, dogChance)) {
        static const u32 DOG_COLS[] = {0xD9A441, 0x1A1A1A, 0x7A4A21, 0xF2EEE6, 0x8C8C8C, 0xE8D5B0, 0xB5651D, 0x3B2A1E};
        p.dog = true;
        p.dogCol = DOG_COLS[rng_int(&g_crowdRng, ARRAY_COUNT(DOG_COLS))];
        p.dogCol2 = rng_chance(&g_crowdRng, 0.4f) ? 0xF2EEE6 : p.dogCol;
        p.dogSize = rng_range(&g_crowdRng, 0.6f, 1.25f);
        p.dogEars = (u8)rng_int(&g_crowdRng, 2);
        p.dogPos = pos + qrot(qyaw(yaw), V3(-0.6f, 0, -1.0f));
        p.dogYaw = yaw;
        if (p.ch.held == HELD_BAG || p.ch.held == HELD_BRIEFCASE) p.ch.held = HELD_NONE;
    }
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

// is this spot in use at this time of day / in this weather?
static bool spot_open_now(const Spot& s) {
    bool sunSpot = s.kind == SPOT_TOWEL_LIE || s.kind == SPOT_TOWEL_SIT || s.kind == SPOT_LOUNGER;
    if (sunSpot && (G.hours < 7.5f || G.hours > 19.5f)) return false;   // nobody sunbathes at night
    if ((sunSpot || s.kind == SPOT_BENCH) && G.weather.rain > 0.25f) return false;   // or in the rain
    if (s.kind == SPOT_CAFE && (G.hours < 7.0f || G.hours > 23.5f)) return false;
    if ((s.kind == SPOT_BUS_SIT || s.kind == SPOT_BUS_STAND) && G.hours > 1.0f && G.hours < 5.5f) return false;
    return true;
}

// put ped pi on spot si (fresh = just spawned there, otherwise it walked up and keeps what it carries)
static void spot_occupy(Ped& p, int pi, int si, bool fresh) {
    Spot& s = g_spots[si];
    p.spot = si;
    s.ped = pi;
    p.actT = rng_range(&g_crowdRng, 40, 160);
    Character& c = p.ch;
    c.vel = V3(0, 0, 0);
    if (fresh || c.held == HELD_SURFBOARD || c.held == HELD_SUITCASE || c.held == HELD_BALL) c.held = HELD_NONE;
    if (!fresh && s.kind != SPOT_BUS_STAND) { c.pos = s.p; c.yaw = s.yaw; }
    if (s.kind == SPOT_BENCH) {
        c.state = CS_SIT; c.pose = POSE_NONE; p.act = ACT_SIT;
        if (c.held == HELD_PHONE || (fresh && rng_chance(&g_crowdRng, 0.3f))) { c.held = HELD_PHONE; c.pose = POSE_PHONE; }
    } else if (s.kind == SPOT_CAFE) {
        c.state = CS_SIT; p.act = ACT_SIT;
        float rr = rng_f(&g_crowdRng);
        if (c.held == HELD_PHONE && rr < 0.5f) c.pose = POSE_PHONE;
        else if (rr < 0.6f) { c.held = HELD_COFFEE; c.pose = POSE_TABLE; }
        else if (rr < 0.8f) { c.held = HELD_PHONE; c.pose = POSE_PHONE; }
        else { if (c.held != HELD_COFFEE) c.held = HELD_NONE; c.pose = POSE_TABLE; }
        p.actT = rng_range(&g_crowdRng, 60, 220);
    } else if (s.kind == SPOT_BUS_SIT) {
        c.state = CS_SIT; p.act = ACT_SIT;
        if (fresh) {
            c.pose = rng_chance(&g_crowdRng, 0.45f) ? POSE_PHONE : POSE_NONE;
            c.held = c.pose == POSE_PHONE ? HELD_PHONE : (rng_chance(&g_crowdRng, 0.3f) ? HELD_BAG : HELD_NONE);
        } else c.pose = c.held == HELD_PHONE ? POSE_PHONE : POSE_NONE;
        p.actT = rng_range(&g_crowdRng, 40, 140);
    } else if (s.kind == SPOT_BUS_STAND) {
        c.state = CS_WALK; p.act = ACT_WAIT;
        if (fresh) {
            c.pos.y = world_ground(c.pos + V3(0, 1, 0), 1.0f);
            c.held = rng_chance(&g_crowdRng, 0.4f) ? HELD_PHONE : (rng_chance(&g_crowdRng, 0.4f) ? HELD_BAG : HELD_NONE);
        }
        c.pose = c.held == HELD_PHONE ? POSE_PHONE : POSE_NONE;
        p.actT = rng_range(&g_crowdRng, 40, 140);
    } else if (s.kind == SPOT_TOWEL_SIT) {
        c.state = CS_SIT; c.pose = POSE_SIT_GROUND; p.act = ACT_SIT;
        p.dog = false;
    } else if (s.kind == SPOT_TOWEL_LIE || s.kind == SPOT_LOUNGER) {
        p.dog = false;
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
        p.dog = false;
        c.look.top = rng_chance(&g_crowdRng, 0.5f) ? TOP_SWIM : TOP_TANK;
        c.look.bottom = BOT_SWIM;
        c.state = CS_WALK;
    }
}

static void crowd_spawn(v3 center, int count, int want) {
    if (dist_xz(center, g_crowdLastCenter) > 150.0f) g_crowdWarm = 4.0f;   // teleported
    g_crowdLastCenter = center;
    int district = district_at(center.x, center.z);
    bool beachy = district == DIST_BEACH || (terrain_height(center.x, center.z) < 6.0f && center.x > 1100);
    if (beachy) want = want * 8 / 5;
    if (G.weather.rain > 0.35f) want = want * 3 / 5;   // fewer people out in the rain
    if (count >= want) return;
    float r = rng_f(&g_crowdRng);
    // volleyball courts nearby get their four players first
    for (int ci = 0; ci < g_nCourts && G.hours > 8.0f && G.hours < 19.5f && G.weather.rain < 0.25f; ci++) {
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
            p.dog = false;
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
    if (r < (beachy ? 0.62f : 0.36f) && g_spots.count > 0) {
        int cand[24], nc = 0;
        int start = rng_int(&g_crowdRng, g_spots.count);
        for (int k = 0; k < g_spots.count && nc < 24; k++) {
            int si = (start + k * 7) % g_spots.count;
            const Spot& sp = g_spots[si];
            if (sp.ped >= 0 || sp.kind == SPOT_VOLLEY) continue;
            if (sqr(sp.p.x - center.x) + sqr(sp.p.z - center.z) > 175.0f * 175.0f) continue;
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
            if (!spot_open_now(s)) continue;
            bool sunSpot = s.kind == SPOT_TOWEL_LIE || s.kind == SPOT_TOWEL_SIT || s.kind == SPOT_LOUNGER;
            int act;
            int pi = crowd_new_ped(s.p, s.yaw, sunSpot ? DIST_BEACH : district_at(s.p.x, s.p.z), &act);
            if (pi < 0) return;
            spot_occupy(g_peds[pi], pi, si, true);
            return;
        }
    }
    // 2) swimmers off the beach
    if (beachy && r < 0.66f && G.hours > 8.0f && G.hours < 19.0f && G.weather.rain < 0.25f && crowd_count_act(ACT_SWIM) < want / 7) {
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
            p.dog = false;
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

// a bus stopped at a stop: the people waiting there get on, a few get off
static void crowd_bus_stop(int stop, int vi) {
    if (stop < 0 || stop >= W.busStops.count || vi < 0) return;
    const BusStop& bs = W.busStops[stop];
    const Vehicle& v = g_veh[vi];
    if (dist_xz(v.rb.pos, G.cam.pos) > 220.0f) return;
    v3 door = rb_local_to_world(&v.rb, V3(1.7f, 0, -4.8f));
    for (int i = 0; i < MAX_PEDS; i++) {
        Ped& p = g_peds[i];
        if (!p.active || p.dead || p.keep || p.spot < 0) continue;
        const Spot& s = g_spots[p.spot];
        if (s.kind != SPOT_BUS_SIT && s.kind != SPOT_BUS_STAND) continue;
        if (dist_xz(s.p, bs.p) > 7.0f) continue;
        if (p.act == ACT_GOTO && dist_xz(p.ch.pos, s.p) > 6.0f) continue;
        if (rng_chance(&g_crowdRng, 0.15f)) continue;   // waiting for another line
        crowd_interrupt(p);
        p.ch.state = CS_WALK;
        p.act = ACT_BOARD;
        p.boardVeh = vi;
        p.actT = 9.0f;
    }
    // passengers getting off walk away along the sidewalk
    int n = rng_int(&g_crowdRng, 3);
    v3 side = rb_dir_to_world(&v.rb, V3(1, 0, 0));
    v3 fwd = rb_dir_to_world(&v.rb, V3(0, 0, -1));
    for (int k = 0; k < n; k++) {
        v3 sp = door + side * (0.9f + 0.5f * k) + fwd * (0.6f * k - 0.3f);
        sp.y = world_ground(sp + V3(0, 1.5f, 0), 2.0f);
        int act;
        int pi = crowd_new_ped(sp, atan2f(-side.x, -side.z), district_at(sp.x, sp.z), &act);
        if (pi < 0) break;
        Ped& p = g_peds[pi];
        if (p.ch.held == HELD_SURFBOARD || p.ch.held == HELD_SUITCASE) p.ch.held = HELD_BAG;
        p.act = ACT_SIDEWALK;
        if (!start_sidewalk_nav(p)) { p.act = ACT_WANDER; ped_pick_wander_target(p); }
    }
}

// ---------------------------------------------------------------------
//  Dogs on a leash: trot a little ahead of their owner, lie down when the
//  owner stops, sits or waits.
// ---------------------------------------------------------------------
static void crowd_dogs_update(float dt) {
    for (int i = 0; i < MAX_PEDS; i++) {
        Ped& p = g_peds[i];
        if (!p.active || !p.dog) continue;
        const Character& c = p.ch;
        if (c.state == CS_IN_VEHICLE || c.state == CS_SWIM) { p.dog = false; continue; }
        float ownerSpeed = len_xz(c.vel);
        bool still = ownerSpeed < 0.25f || c.state == CS_SIT || c.state == CS_LIE || p.dead;
        p.dogStill = still ? p.dogStill + dt : 0.0f;
        quat oq = qyaw(c.yaw);
        v3 want = c.pos + qrot(oq, still ? V3(-0.75f, 0, -0.35f) : V3(-0.55f, 0, -1.25f));
        if (c.state == CS_SIT && p.spot >= 0 && g_spots[p.spot].kind == SPOT_CAFE) want = c.pos + qrot(oq, V3(-0.7f, 0, 0.25f));
        v3 d = flat(want - p.dogPos);
        float dl = len(d);
        if (dl > 6.0f) { p.dogPos = want; dl = 0; d = V3(0, 0, 0); }   // got left behind: catch up
        float maxSp = maxf(ownerSpeed * 1.4f, 1.2f) + (p.mode == PED_FLEE ? 3.0f : 0.0f);
        float sp = minf(dl * 2.2f, maxSp);
        if (dl < 0.08f) sp = 0;
        v3 vel = dl > 1e-4f ? d / dl * sp : V3(0, 0, 0);
        p.dogSpeed += (sp - p.dogSpeed) * saturate(dt * 6.0f);
        p.dogPos += vel * dt;
        p.dogPos.y = world_ground(p.dogPos + V3(0, 1.0f, 0), 1.2f);
        float ty = sp > 0.15f ? atan2f(-vel.x, -vel.z) : c.yaw;
        p.dogYaw += wrap_angle(ty - p.dogYaw) * saturate(dt * 6.0f);
        p.dogPhase += p.dogSpeed * dt * 7.0f / maxf(p.dogSize, 0.5f);
    }
}

static void dog_render(const Ped& p, float t) {
    float k = p.dogSize;
    bool lying = p.dogStill > 2.0f && p.dogSpeed < 0.2f;
    Bone root;
    root.p = p.dogPos;
    root.q = qyaw(p.dogYaw);
    u32 col = p.dogCol, col2 = p.dogCol2;
    float bodyY = lying ? 0.17f * k : 0.42f * k;
    float bob = lying ? sinf(t * 1.3f + k * 9.0f) * 0.004f : fabsf(sinf(p.dogPhase)) * 0.02f * k * minf(p.dogSpeed, 1.0f);
    // body + chest
    add_rbox(root, V3(0, bodyY + bob, 0.02f * k), qidentity(), V3(0.12f * k, 0.11f * k, 0.28f * k), col, MAT_CLOTH);
    add_rbox(root, V3(0, bodyY + bob - 0.02f * k, -0.2f * k), qidentity(), V3(0.11f * k, 0.12f * k, 0.1f * k), col2, MAT_CLOTH);
    // head, snout, nose, ears
    v3 neck = V3(0, bodyY + bob + 0.1f * k, -0.3f * k);
    float look = lying ? 0.0f : sinf(t * 0.7f + k * 13.0f) * 0.25f;
    quat hq = qaxis(V3(0, 1, 0), look) * qaxis(V3(1, 0, 0), lying ? 0.25f : 0.0f);
    v3 head = neck + qrot(hq, V3(0, 0.08f * k, -0.1f * k));
    add_seg(root, V3(0, bodyY + bob, -0.24f * k), head, 0.07f * k, col, MAT_CLOTH);
    add_rbox(root, head, hq, V3(0.085f * k, 0.08f * k, 0.095f * k), col, MAT_CLOTH);
    add_rbox(root, head + qrot(hq, V3(0, -0.025f * k, -0.12f * k)), hq, V3(0.048f * k, 0.042f * k, 0.065f * k), col2, MAT_CLOTH);
    add_sphere(root, head + qrot(hq, V3(0, -0.005f * k, -0.185f * k)), V3(0.022f, 0.018f, 0.018f) * k, 0x111111, MAT_PLAIN);
    for (int sd = -1; sd <= 1; sd += 2) {
        add_sphere(root, head + qrot(hq, V3(sd * 0.04f * k, 0.03f * k, -0.085f * k)), V3(0.014f, 0.014f, 0.01f) * k, 0x0A0A0A, MAT_PLAIN);
        if (p.dogEars) add_rbox(root, head + qrot(hq, V3(sd * 0.05f * k, 0.1f * k, 0.0f)), hq * qaxis(V3(0, 0, 1), sd * -0.25f), V3(0.022f * k, 0.05f * k, 0.03f * k), col, MAT_CLOTH);
        else add_rbox(root, head + qrot(hq, V3(sd * 0.085f * k, 0.0f, 0.01f * k)), hq * qaxis(V3(0, 0, 1), sd * 0.2f), V3(0.02f * k, 0.065f * k, 0.04f * k), col == 0xF2EEE6 ? 0xC8A070 : col, MAT_CLOTH);
    }
    // collar
    add_seg(root, V3(-0.07f * k, bodyY + bob + 0.06f * k, -0.3f * k), V3(0.07f * k, bodyY + bob + 0.06f * k, -0.3f * k), 0.018f * k, 0xD93A3A, MAT_PLAIN);
    // legs: diagonal pairs swing together (trot); folded under the body when lying
    for (int leg = 0; leg < 4; leg++) {
        float sx = (leg & 1) ? 0.075f : -0.075f;
        float sz = (leg < 2) ? -0.19f : 0.2f;
        v3 hip = V3(sx * k, bodyY + bob - 0.04f * k, sz * k);
        v3 paw;
        if (lying) paw = hip + V3(0, -0.1f * k, sz < 0 ? -0.2f * k : 0.05f * k);
        else {
            float ph = p.dogPhase + ((leg == 0 || leg == 3) ? 0.0f : PI);
            float sw = sinf(ph) * 0.13f * k * minf(p.dogSpeed, 1.5f);
            float lift = maxf(0.0f, cosf(ph)) * 0.05f * k * minf(p.dogSpeed, 1.5f);
            paw = V3(sx * k, lift, sz * k + sw);
        }
        v3 knee = (hip + paw) * 0.5f + V3(0, 0, (sz < 0 ? 0.03f : -0.04f) * k);
        add_seg(root, hip, knee, 0.03f * k, col, MAT_CLOTH);
        add_seg(root, knee, paw, 0.024f * k, leg < 2 ? col2 : col, MAT_CLOTH);
    }
    // tail wags when the owner stops or the player is close
    float wag = sinf(t * (p.dogStill > 0.5f ? 11.0f : 6.0f)) * (lying ? 0.03f : 0.09f) * k;
    v3 tb = V3(0, bodyY + bob + 0.07f * k, 0.28f * k);
    add_seg(root, tb, tb + V3(wag, 0.1f * k, 0.14f * k), 0.022f * k, col, MAT_CLOTH);
    // leash from the owner's hand to the collar, sagging in the middle
    const Character& c = p.ch;
    if (c.state != CS_SIT && c.state != CS_LIE && !p.dead) {
        Bone w;
        w.p = V3(0, 0, 0);
        w.q = qidentity();
        v3 hand = c.pos + qrot(qyaw(c.yaw), V3(-0.24f, 0.86f * c.look.height, -0.08f));
        v3 collar = bone_pt(root, V3(0, bodyY + bob + 0.06f * k, -0.3f * k));
        float span = dist(hand, collar);
        v3 mid = (hand + collar) * 0.5f - V3(0, maxf(0.0f, 1.6f - span) * 0.18f, 0);
        add_seg(w, hand, mid, 0.006f, 0x202020, MAT_PLAIN);
        add_seg(w, mid, collar, 0.006f, 0x202020, MAT_PLAIN);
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
    for (int i = 0; i < MAX_PEDS; i++) {
        const Ped& p = g_peds[i];
        if (p.active && p.dog && dist2(p.dogPos, cam) < 110.0f * 110.0f) dog_render(p, t);
    }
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
