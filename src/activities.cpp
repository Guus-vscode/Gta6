// =====================================================================
//  NEON PALMS - activities.cpp
//  Things to do: hidden neon palm collectibles, stunt jumps with slow
//  motion, checkpoint races (car, boat, plane, helicopter) and the
//  sandbox phone menu (spawn vehicles, time, weather, teleport).
// =====================================================================

// ---------------------------------------------------------------------
//  Collectibles
// ---------------------------------------------------------------------
static v3 g_collect[NUM_COLLECTIBLES];

static void collectibles_init() {
    Rng r = rng_make(4242);
    int n = 0;
    // fixed special spots
    v3 fixed[] = {
        W.lighthouseTop + V3(4, -30, 4), W.ferrisCenter + V3(0, -20, 6), W.radioTowerTop + V3(6, -70, 6),
        V3(-250, 0, -1760), V3(-450, 0, -1300), V3(-1380, 0, 180), V3(-640, 0, 790), V3(-1420, 0, 915),
        V3(900, 0, -980), V3(1500, 0, -500), V3(1480, 0, 900), V3(-1000, 0, -850)};
    for (int i = 0; i < ARRAY_COUNT(fixed) && n < NUM_COLLECTIBLES; i++) {
        v3 p = fixed[i];
        if (p.y == 0) p.y = world_ground(V3(p.x, 400, p.z), 0) + 1.2f;
        else p.y = world_ground(p + V3(0, 3, 0), 3.0f) + 1.2f;
        g_collect[n++] = p;
    }
    // rooftops of tall buildings and helipads
    for (int i = 0; i < W.helipads.count && n < 20; i += 2) g_collect[n++] = W.helipads[i].p + V3(4, 1.2f, 4);
    int guard = 0;
    while (n < NUM_COLLECTIBLES && guard++ < 20000) {
        int ci = rng_int(&r, W.cols.count);
        const Collider& c = W.cols[ci];
        float kind = rng_f(&r);
        if (kind < 0.5f) {
            if (!(c.flags & COLF_BUILDING) || c.bmax.y - c.bmin.y < 25) continue;
            g_collect[n++] = V3(c.c.x, c.bmax.y + 1.2f, c.c.z);
        } else {
            // somewhere on the ground: beach, park, alley
            float x = rng_range(&r, -1500, 1500), z = rng_range(&r, -1300, 1300);
            if (land_sdf_at(x, z) > -5) continue;
            v3 p = V3(x, 0, z);
            p.y = world_ground(V3(x, 400, z), 0) + 1.2f;
            bool ok = true;
            for (int k = 0; k < n; k++) if (dist_xz(g_collect[k], p) < 200) ok = false;
            if (!ok) continue;
            g_collect[n++] = p;
        }
    }
}

static int collectibles_found() {
    int c = 0;
    for (int i = 0; i < NUM_COLLECTIBLES; i++) if (G.save.collected & (1ull << i)) c++;
    return c;
}

static void collectibles_update(v3 pp, float t) {
    for (int i = 0; i < NUM_COLLECTIBLES; i++) {
        if (G.save.collected & (1ull << i)) continue;
        v3 c = g_collect[i];
        float d2 = dist2(c, pp);
        if (d2 < (G.player.vehicle >= 0 ? 16.0f : 6.0f)) {
            G.save.collected |= (1ull << i);
            int found = collectibles_found();
            char buf[64];
            snprintf(buf, sizeof(buf), "NEON PALM %d/%d", found, NUM_COLLECTIBLES);
            msg_big(buf, 2.5f, rgba8(255, 80, 200, 255));
            add_money(250);
            audio_play_2d(SND_PICKUP, 0.9f);
            if (found == NUM_COLLECTIBLES) msg_sub("You found every neon palm! +$25000", 5.0f), add_money(25000);
            game_save();
            continue;
        }
        if (d2 > 350.0f * 350.0f) continue;
        float bob = sinf(t * 2.0f + i) * 0.25f;
        v3 col = hex3(NEON_COLS[i % 5]);
        dyn_add(MESH_PICKUP_ITEM, inst_make(c + V3(0, bob, 0), qyaw(t * 1.6f + i), V3(1.3f, 1.3f, 1.3f), V4(col, 1), V4(0, 0, (float)i, 0)));
        sprite_add(c + V3(0, bob + 0.5f, 0), 2.2f, V4(col * 1.5f, 0.6f), 2);
    }
}

// ---------------------------------------------------------------------
//  Stunt jumps
// ---------------------------------------------------------------------
struct StuntState {
    bool active;
    int ramp;
    v3 start;
    float air;
    float maxH;
    float slowmo;
    float rotation;
};
static StuntState g_stunt;

static void stunts_update(float dtReal) {
    Player& p = G.player;
    if (p.vehicle < 0) { g_stunt.active = false; return; }
    Vehicle& v = g_veh[p.vehicle];
    if (vdef(&v).cls != VC_CAR) return;
    if (!g_stunt.active) {
        if (v.groundedWheels > 0) return;
        float speed = len(v.rb.vel);
        if (speed < 14.0f) return;
        for (int i = 0; i < W.ramps.count; i++) {
            const Ramp& r = W.ramps[i];
            if (dist_xz(r.p, v.rb.pos) < r.len * 0.6f + 3.0f && v.rb.pos.y > r.p.y + r.height * 0.5f) {
                g_stunt.active = true;
                g_stunt.ramp = i;
                g_stunt.start = v.rb.pos;
                g_stunt.air = 0;
                g_stunt.maxH = v.rb.pos.y;
                g_stunt.slowmo = 1.2f;
                g_stunt.rotation = 0;
                audio_play_2d(SND_WHOOSH, 0.8f);
                break;
            }
        }
        return;
    }
    g_stunt.air += dtReal * G.timeScale;
    g_stunt.maxH = maxf(g_stunt.maxH, v.rb.pos.y);
    g_stunt.rotation += len(v.rb.angVel) * dtReal * G.timeScale;
    if (g_stunt.slowmo > 0) {
        g_stunt.slowmo -= dtReal;
        G.timeScale = 0.38f;
    } else {
        G.timeScale = minf(1.0f, G.timeScale + dtReal * 1.5f);
    }
    if (v.groundedWheels >= 2 && g_stunt.air > 0.2f) {
        g_stunt.active = false;
        G.timeScale = 1.0f;
        float distance = dist_xz(g_stunt.start, v.rb.pos);
        float height = g_stunt.maxH - g_stunt.start.y;
        bool upright = !vehicle_upside_down(v);
        if (g_stunt.air > 0.8f && upright) {
            int flips = (int)(g_stunt.rotation / TAU);
            int bonus = (int)(distance * 6 + height * 20 + g_stunt.air * 100) + flips * 500;
            bool first = !(G.save.stuntsDone & (1u << (g_stunt.ramp & 31)));
            if (first) bonus += 1000;
            if (!(G.save.stuntsDone & (1u << (g_stunt.ramp & 31)))) G.st->stuntsDone++;
            G.save.stuntsDone |= 1u << (g_stunt.ramp & 31);
            char buf[96];
            snprintf(buf, sizeof(buf), flips > 0 ? "INSANE STUNT  x%d FLIP" : "STUNT JUMP!", flips);
            msg_big(buf, 2.5f, rgba8(255, 210, 60, 255));
            snprintf(buf, sizeof(buf), "%.0f m  |  %.1f s air  |  +$%d", distance, g_stunt.air, bonus);
            msg_sub(buf, 3.5f);
            add_money(bonus);
            audio_play_2d(SND_JINGLE, 0.7f);
        } else if (!upright) {
            msg_sub("Stunt failed - landed on the roof!", 2.5f);
        }
    }
    if (!g_stunt.active) G.timeScale = 1.0f;
}

// ---------------------------------------------------------------------
//  Races
// ---------------------------------------------------------------------
struct Race {
    const char* name;
    int vehicle;          // VehicleType
    int nCp;
    v3 cp[24];
    v3 start;
    float startYaw;
    float gold;           // target seconds
    bool air;
};
static Race g_races[NUM_RACES];
static int g_nRaces;

struct RaceState {
    int race;             // -1 none
    int next;
    float time;
    float countdown;
    int vehicle;
    float failTimer;
};
static RaceState g_rs = {-1, 0, 0, 0, -1, 0};

static v3 node_pos(int gi, int gj) {
    int n = W.gridNode[gi + GRID_R][gj + GRID_R];
    if (n < 0) return V3(gi * GRID_S, 5, gj * GRID_S);
    return W.nodes[n].p;
}

static void races_init() {
    g_nRaces = 0;
    // 1. Downtown Dash: loop through downtown grid nodes
    {
        Race& r = g_races[g_nRaces++];
        memset(&r, 0, sizeof(r));
        r.name = "Downtown Dash";
        r.vehicle = VT_SPORTS;
        int path[][2] = {{2, 0}, {4, 0}, {6, 0}, {6, -2}, {6, -4}, {4, -4}, {2, -4}, {2, -2}, {4, -2}, {4, 2}, {6, 2}, {8, 2}, {8, -2}, {6, -2}, {2, 0}};
        for (int i = 0; i < ARRAY_COUNT(path); i++) r.cp[r.nCp++] = node_pos(path[i][0], path[i][1]);
        r.start = node_pos(1, 0) + V3(-20, 0, 0);
        r.startYaw = -PI * 0.5f;
        r.gold = 95;
    }
    // 2. Coral Coast Run: beach boulevard
    {
        Race& r = g_races[g_nRaces++];
        memset(&r, 0, sizeof(r));
        r.name = "Coral Coast Run";
        r.vehicle = VT_SEDAN;
        for (int j = -4; j <= 7; j++) r.cp[r.nCp++] = node_pos(10, j);
        r.cp[r.nCp++] = node_pos(8, 7);
        r.cp[r.nCp++] = node_pos(6, 7);
        r.cp[r.nCp++] = node_pos(6, 4);
        r.start = node_pos(10, -5) + V3(0, 0, 20);
        r.startYaw = PI;
        r.gold = 70;
    }
    // 3. Monte Sol Hillclimb: along the mountain road edge
    {
        Race& r = g_races[g_nRaces++];
        memset(&r, 0, sizeof(r));
        r.name = "Monte Sol Hillclimb";
        r.vehicle = VT_SPORTS;
        int e = 0;
        for (int i = 0; i < W.edges.count; i++)
            if (!W.edges[i].grid && W.edges[i].type == ROAD_RURAL && W.edges[i].length > 2000) { e = i; break; }
        const RoadEdge& ed = W.edges[e];
        for (int k = 1; k <= 16; k++) {
            float s = ed.length * k / 17.0f;
            r.cp[r.nCp++] = edge_point(ed, s, 1, 0);
        }
        r.cp[r.nCp++] = edge_point(ed, ed.length - 5, 1, 0);
        v3 tg;
        r.start = edge_point(ed, 12, 1, &tg);
        r.startYaw = atan2f(-tg.x, -tg.z);
        r.gold = 120;
    }
    // 4. Sky Rings: plane
    {
        Race& r = g_races[g_nRaces++];
        memset(&r, 0, sizeof(r));
        r.name = "Sky Rings";
        r.vehicle = VT_PLANE;
        r.air = true;
        v3 pts[] = {{-700, 160, 955}, {-200, 180, 700}, {200, 220, 300}, {520, 260, -120}, {800, 200, -500},
                    {1200, 150, -300}, {1500, 120, 260}, {1200, 140, 800}, {600, 160, 1000}, {0, 220, 600},
                    {-600, 300, -200}, {-1000, 360, -850}, {-1400, 250, -300}, {-1100, 150, 400}, {-700, 80, 955}};
        for (int i = 0; i < ARRAY_COUNT(pts); i++) r.cp[r.nCp++] = pts[i];
        r.start = V3(-1300, 5, 955);
        r.startYaw = -PI * 0.5f;
        r.gold = 150;
    }
    // 5. Heli Tour
    {
        Race& r = g_races[g_nRaces++];
        memset(&r, 0, sizeof(r));
        r.name = "Landmark Heli Tour";
        r.vehicle = VT_HELI;
        r.air = true;
        v3 pts[] = {W.ferrisCenter + V3(0, 30, -40), W.lighthouseTop + V3(0, 25, -50), V3(1200, 90, -300), DOWNTOWN_CENTER + V3(0, 200, 0),
                    V3(900, 60, -1150), V3(-200, 80, -1760), W.radioTowerTop + V3(40, 10, 40), V3(-1380, 40, 180), V3(-640, 70, 790)};
        for (int i = 0; i < ARRAY_COUNT(pts); i++) r.cp[r.nCp++] = pts[i];
        r.start = V3(-560, 5.3f, 840);
        r.startYaw = PI * 0.5f;
        r.gold = 210;
    }
    // 6. Bay Sprint: boat
    {
        Race& r = g_races[g_nRaces++];
        memset(&r, 0, sizeof(r));
        r.name = "Bay Sprint";
        r.vehicle = VT_BOAT;
        v3 pts[] = {{900, 0, -1300}, {1150, 0, -1450}, {1600, 0, -1200}, {1700, 0, -600}, {1650, 0, 0},
                    {1700, 0, 600}, {1760, 0, 1300}, {1500, 0, 1500}, {1200, 0, 1450}};
        for (int i = 0; i < ARRAY_COUNT(pts); i++) r.cp[r.nCp++] = pts[i];
        r.start = V3(880, 0.4f, -1220);
        r.startYaw = PI * 0.75f;
        r.gold = 110;
    }
    for (int i = 0; i < g_nRaces; i++) {
        Race& r = g_races[i];
        if (!r.air && r.vehicle != VT_BOAT) {
            for (int k = 0; k < r.nCp; k++) r.cp[k].y = world_ground(r.cp[k] + V3(0, 5, 0), 5.0f);
            r.start.y = world_ground(r.start + V3(0, 5, 0), 5.0f);
        } else if (r.vehicle == VT_BOAT) {
            for (int k = 0; k < r.nCp; k++) r.cp[k].y = 0;
        }
    }
}

static v3 race_marker_pos(int i) {
    Race& r = g_races[i];
    v3 p = r.start + qrot(qyaw(r.startYaw), V3(4, 0, 6));
    if (r.vehicle == VT_BOAT) {
        // marker on the nearest quay
        p = V3(915, 0, -985);
        p.y = world_ground(p + V3(0, 10, 0), 10.0f);
    } else p.y = world_ground(p + V3(0, 10, 0), 10.0f);
    return p;
}

static void race_start(int i) {
    Race& r = g_races[i];
    Player& p = G.player;
    if (p.vehicle >= 0) player_exit_vehicle(true);
    // clear the start area
    for (int k = 0; k < MAX_VEHICLES; k++)
        if (g_veh[k].active && !g_veh[k].mission && dist_xz(g_veh[k].rb.pos, r.start) < 12.0f) vehicle_remove(k);
    v3 sp = r.start;
    int vi = vehicle_spawn(r.vehicle, sp + V3(0, 0.3f, 0), r.startYaw, r.vehicle == VT_SPORTS ? 0xFF2E88 : 0);
    if (vi < 0) return;
    if (r.vehicle == VT_BOAT) g_veh[vi].rb.pos.y = 0.6f;
    player_enter_vehicle(vi);
    g_rs.race = i;
    g_rs.next = 0;
    g_rs.time = 0;
    g_rs.countdown = 3.5f;
    g_rs.vehicle = vi;
    g_rs.failTimer = 0;
    g_wanted.stars = 0;
    G.cam.yaw = r.startYaw;
    msg_big(r.name, 2.0f, rgba8(80, 230, 255, 255));
}

static void race_end(bool finished) {
    if (g_rs.race < 0) return;
    Race& r = g_races[g_rs.race];
    if (finished) {
        float t = g_rs.time;
        float& best = G.save.bestTimes[g_rs.race];
        bool record = best <= 0 || t < best;
        if (record) best = t;
        const char* medal = t <= r.gold ? "GOLD" : (t <= r.gold * 1.2f ? "SILVER" : (t <= r.gold * 1.45f ? "BRONZE" : "FINISHED"));
        int reward = t <= r.gold ? 3000 : (t <= r.gold * 1.2f ? 1500 : (t <= r.gold * 1.45f ? 800 : 300));
        char buf[96];
        snprintf(buf, sizeof(buf), "%s - %d:%05.2f", medal, (int)(t / 60), fmodf(t, 60.0f));
        msg_big(buf, 4.0f, rgba8(255, 215, 80, 255));
        snprintf(buf, sizeof(buf), "%s  +$%d%s", r.name, reward, record ? "  NEW RECORD!" : "");
        msg_sub(buf, 4.0f);
        add_money(reward);
        G.st->racesWon++;
        G.st->moneyEarned += reward;
        audio_play_2d(SND_JINGLE, 0.8f);
        game_save();
    } else {
        msg_big("RACE FAILED", 2.5f, rgba8(255, 70, 70, 255));
        audio_play_2d(SND_FAIL, 0.7f);
    }
    g_rs.race = -1;
}

static void races_update(float dt, v3 pp) {
    Player& p = G.player;
    if (g_rs.race < 0) {
        // start markers
        for (int i = 0; i < g_nRaces; i++) {
            v3 m = race_marker_pos(i);
            float d = dist(m, pp);
            if (d < 600) {
                float pulse = 0.7f + 0.3f * sinf(G.time * 3.0f);
                dyn_add(MESH_CYL, inst_make(m, qidentity(), V3(1.6f, 0.15f, 1.6f), V4(0.2f, 0.9f, 1.0f, 1), V4(MAT_NEON, 0, 0, 0)));
                for (int k = 0; k < 6; k++) sprite_add(m + V3(0, 0.5f + k * 1.2f, 0), 1.2f, V4(0.2f * pulse, 0.8f * pulse, 1.0f * pulse, 0.25f), 2);
            }
            if (d < 3.0f && p.vehicle < 0) {
                char buf[96];
                snprintf(buf, sizeof(buf), "Press E to start: %s", g_races[i].name);
                msg_help(buf);
                if (keyp(KEY_E) || padp(PAD_X)) race_start(i);
            }
        }
        return;
    }
    Race& r = g_races[g_rs.race];
    if (g_rs.countdown > 0) {
        float before = g_rs.countdown;
        g_rs.countdown -= dt;
        if (p.vehicle >= 0) {
            Vehicle& v = g_veh[p.vehicle];
            if (vdef(&v).cls == VC_CAR) { v.inThrottle = 0; v.inBrake = 1; v.inHandbrake = 1; }
            v.rb.vel.x *= 0.9f;
            v.rb.vel.z *= 0.9f;
        }
        int a = (int)ceilf(before), b = (int)ceilf(g_rs.countdown);
        if (a != b) {
            if (b > 0) {
                char buf[16];
                snprintf(buf, sizeof(buf), "%d", b);
                msg_big(buf, 0.9f, rgba8(255, 255, 255, 255));
                audio_play_2d(SND_BLIP, 0.8f);
            } else {
                msg_big("GO!", 1.0f, rgba8(80, 255, 120, 255));
                audio_play_2d(SND_CHECKPOINT, 0.9f);
            }
        }
        return;
    }
    g_rs.time += dt;
    if (p.vehicle != g_rs.vehicle) {
        g_rs.failTimer += dt;
        msg_help("Get back in your vehicle!");
        if (g_rs.failTimer > 10.0f || !g_veh[g_rs.vehicle].active || g_veh[g_rs.vehicle].wrecked) race_end(false);
    } else g_rs.failTimer = 0;
    if (g_rs.race < 0) return;
    v3 cp = r.cp[g_rs.next];
    float radius = r.air ? 22.0f : 12.0f;
    v3 cpos = cp;
    if (r.vehicle == VT_BOAT) cpos.y = 0;
    float d = r.air ? dist(pp, cpos) : dist_xz(pp, cpos);
    if (d < radius) {
        g_rs.next++;
        audio_play_2d(SND_CHECKPOINT, 0.8f);
        if (g_rs.next >= r.nCp) { race_end(true); return; }
    }
    // render current + next checkpoint
    for (int k = g_rs.next; k < mini(g_rs.next + 2, r.nCp); k++) {
        v3 c = r.cp[k];
        bool cur = k == g_rs.next;
        v3 col = cur ? V3(1.0f, 0.85f, 0.2f) : V3(0.3f, 0.7f, 1.0f);
        if (r.air) {
            // ring facing the previous checkpoint
            v3 prev = k > 0 ? r.cp[k - 1] : r.start;
            v3 dir = norm(c - prev);
            quat q = qfrom_to(V3(0, 0, -1), dir);
            int segs = 20;
            for (int s = 0; s < segs; s++) {
                float a = TAU * s / segs;
                v3 off = qrot(q, V3(cosf(a), sinf(a), 0) * 16.0f);
                quat sq = q * qaxis(V3(0, 0, 1), a);
                dyn_add(MESH_BOX_CENTER, inst_make(c + off, sq, V3(1.0f, 5.2f, 1.0f), V4(col, 1), V4(MAT_NEON, 0, 0, 0)));
            }
            sprite_add(c, 4.0f, V4(col, 0.4f), 2);
        } else {
            float h = r.vehicle == VT_BOAT ? 0.0f : c.y;
            for (int s = 0; s < 10; s++) sprite_add(V3(c.x, h + 1.0f + s * 2.0f, c.z), 3.5f, V4(col * 0.8f, 0.3f), 2);
            dyn_add(MESH_CYL, inst_make(V3(c.x, h - 0.5f, c.z), qidentity(), V3(radius * 0.8f, 0.7f, radius * 0.8f), V4(col, 1), V4(MAT_NEON, 0, 0, 0)));
        }
    }
}

// ---------------------------------------------------------------------
//  Phone / sandbox menu
// ---------------------------------------------------------------------
static const char* PHONE_ITEMS[] = {
    "Spawn Vipera GT (sports car)", "Spawn Patrol (police)", "Spawn Hypernova (supercar)", "Spawn Hummingbird (helicopter)",
    "Spawn Skylark (plane, in the air)", "Spawn Stingray (jet, in the air)", "Spawn Marlin (speedboat)",
    "Time: next part of the day", "Weather: change", "Clear wanted level", "Teleport: next landmark", "Heal + armor up",
    "Next radio station", "Close"};
static const int PHONE_COUNT = ARRAY_COUNT(PHONE_ITEMS);
static int g_teleportIdx;

static int spawn_in_front(int type, float distance) {
    Player& p = G.player;
    v3 base = p.vehicle >= 0 ? g_veh[p.vehicle].rb.pos : p.ch.pos;
    float yaw = G.cam.yaw;
    v3 f = V3(-sinf(yaw), 0, -cosf(yaw));
    v3 sp = base + f * distance;
    sp.y = world_ground(sp + V3(0, 3, 0), 3.0f) + 0.2f;
    return vehicle_spawn(type, sp, yaw + PI * 0.5f);
}

static void phone_action(int item) {
    Player& p = G.player;
    v3 base = p.vehicle >= 0 ? g_veh[p.vehicle].rb.pos : p.ch.pos;
    switch (item) {
        case 0: case 1: case 2: {
            int t = item == 0 ? VT_SPORTS : item == 1 ? VT_POLICE : VT_SUPER;
            int vi = spawn_in_front(t, 7.0f);
            if (vi >= 0) { g_veh[vi].persistent = true; msg_sub("Vehicle delivered!", 2.0f); }
        } break;
        case 3: {
            if (p.vehicle >= 0) player_exit_vehicle(true);
            int vi = spawn_in_front(VT_HELI, 12.0f);
            if (vi >= 0) { g_veh[vi].persistent = true; msg_sub("Helicopter delivered!", 2.0f); }
        } break;
        case 4: case 5: {
            if (p.vehicle >= 0) player_exit_vehicle(true);
            int t = item == 4 ? VT_PLANE : VT_JET;
            v3 f = V3(-sinf(G.cam.yaw), 0, -cosf(G.cam.yaw));
            v3 sp = base + V3(0, 260, 0);
            sp.y = maxf(sp.y, terrain_height(sp.x, sp.z) + 220);
            int vi = vehicle_spawn(t, sp, G.cam.yaw);
            if (vi >= 0) {
                Vehicle& v = g_veh[vi];
                v.rb.vel = f * (t == VT_JET ? 120.0f : 55.0f);
                v.throttleLevel = 0.7f;
                v.rotor = 0.7f;
                v.persistent = true;
                player_enter_vehicle(vi);
            }
        } break;
        case 6: {
            // find water nearby
            v3 found = V3(0, 0, 0);
            bool ok = false;
            for (float r = 10; r < 600 && !ok; r += 10)
                for (int a = 0; a < 16 && !ok; a++) {
                    float ang = a * TAU / 16;
                    v3 q = base + V3(cosf(ang) * r, 0, sinf(ang) * r);
                    // open water, not the surf line (so the boat does not start beached)
                    if (terrain_height(q.x, q.z) < -3.5f && terrain_height(q.x + 8, q.z) < -3.0f && terrain_height(q.x - 8, q.z) < -3.0f &&
                        terrain_height(q.x, q.z + 8) < -3.0f && terrain_height(q.x, q.z - 8) < -3.0f) { found = q; ok = true; }
                }
            if (!ok) { msg_sub("No water nearby.", 2.0f); break; }
            if (p.vehicle >= 0) player_exit_vehicle(true);
            int vi = vehicle_spawn(VT_BOAT, V3(found.x, 0.3f, found.z), G.cam.yaw);
            if (vi >= 0) { g_veh[vi].persistent = true; player_enter_vehicle(vi); }
        } break;
        case 7: {
            float stops[4] = {8.0f, 13.0f, 17.6f, 22.5f};
            int k = 0;
            while (k < 4 && G.hours >= stops[k] - 0.01f) k++;
            G.hours = stops[k % 4];
            static const char* names[4] = {"Morning", "Noon", "Sunset", "Night"};
            msg_sub(names[k % 4], 2.0f);
            sky_update(G.hours, G.cam.pos.y, G.weather.cloud * 0.5f, SKY_H, 1.0f);
        } break;
        case 8: {
            weather_set((G.weather.kind + 1) % 4);
            G.weather.cloud = G.weather.cloudTarget;
            static const char* names[4] = {"Clear skies", "Cloudy", "Rain", "Thunderstorm"};
            msg_sub(names[G.weather.kind], 2.0f);
        } break;
        case 9: g_wanted.stars = 0; msg_sub("Wanted level cleared.", 2.0f); break;
        case 10: {
            struct TP { v3 p; const char* name; };
            TP tps[] = {{V3(-800, 6, 830), "Brava International Airport"}, {V3(1350, 6, 150), "Coral Beach"},
                        {V3(-990, 245, -830), "Monte Sol summit"}, {V3(900, 4, -960), "Port Brava"},
                        {V3(1755, 4, 1440), "Lighthouse islet"}, {V3(512, 6, -128), "Downtown"},
                        {V3(-1300, 3, 160), "Mangrove Bayou"}};
            int n = ARRAY_COUNT(tps);
            TP& t = tps[g_teleportIdx % n];
            g_teleportIdx++;
            if (p.vehicle >= 0) player_exit_vehicle(true);
            v3 q = t.p;
            q.y = world_ground(V3(q.x, 400, q.z), 0) + 0.1f;
            p.ch.pos = q;
            p.ch.vel = V3(0, 0, 0);
            p.ch.state = CS_WALK;
            msg_sub(t.name, 2.5f);
            for (int i = 0; i < MAX_VEHICLES; i++)
                if (g_veh[i].active && (g_veh[i].ai == AI_TRAFFIC || g_veh[i].ai == AI_POLICE)) vehicle_remove(i);
            for (int i = 0; i < MAX_PEDS; i++) g_peds[i].active = false;
        } break;
        case 11: p.ch.health = 100; if (p.vehicle >= 0) { g_veh[p.vehicle].health = 1000; g_veh[p.vehicle].burnTime = 0; } msg_sub("Patched up!", 2.0f); break;
        case 12: G.station = (G.station + 1) % 4; G.stationTimer = 3.0f; break;
        default: break;
    }
}

// ---------------------------------------------------------------------
//  Taxi job: get in any taxi, pick up waving passengers, drive them
//  to their destination before the meter runs out.
// ---------------------------------------------------------------------
struct TaxiJob {
    bool active;
    int stage;           // 0 = drive to the passenger, 1 = passenger aboard
    int fares;
    int earned;
    v3 pickup, dest;
    float timer;
    int ped;             // waiting passenger (ped slot) or -1
    int vehicle;
};
static TaxiJob g_taxi = {false, 0, 0, 0, {0, 0, 0}, {0, 0, 0}, 0, -1, -1};

static v3 taxi_random_point(v3 from, float dmin, float dmax) {
    for (int tries = 0; tries < 200; tries++) {
        v3 p = W.pedPoints[rng_int(&g_gameRng, W.pedPoints.count)];
        float d = dist_xz(p, from);
        if (d >= dmin && d <= dmax && p.y > 1.0f) return p;
    }
    return W.pedPoints[rng_int(&g_gameRng, W.pedPoints.count)];
}

static void taxi_new_fare(v3 from) {
    g_taxi.stage = 0;
    g_taxi.pickup = taxi_random_point(from, 70.0f, 200.0f);
    int slot = ped_alloc();
    g_taxi.ped = slot;
    if (slot >= 0) {
        Ped& p = g_peds[slot];
        character_init(p.ch, g_taxi.pickup, rng_range(&g_gameRng, 0, TAU), random_look(&g_pedRng));
        p.mode = PED_IDLE;
        p.timer = 1e9f;
        p.ch.state = CS_DANCE;   // waving both arms
        p.speed = 1.3f;
        p.keep = true;
    }
    msg_sub("Pick up the waving passenger (yellow marker)", 3.5f);
}

static void taxi_update(float dt, v3 pp) {
    Player& pl = G.player;
    bool inTaxi = pl.vehicle >= 0 && g_veh[pl.vehicle].type == VT_TAXI && !g_veh[pl.vehicle].wrecked;
    if (!g_taxi.active) {
        if (inTaxi && g_rs.race < 0) {
            g_taxi.active = true;
            g_taxi.fares = 0;
            g_taxi.earned = 0;
            g_taxi.vehicle = pl.vehicle;
            msg_big("TAXI SHIFT", 2.0f, rgba8(255, 210, 40, 255));
            taxi_new_fare(pp);
        }
        return;
    }
    if (!inTaxi || pl.vehicle != g_taxi.vehicle) {
        if (g_taxi.ped >= 0 && g_peds[g_taxi.ped].active && g_taxi.stage == 0) {
            g_peds[g_taxi.ped].mode = PED_WANDER;
            g_peds[g_taxi.ped].ch.state = CS_WALK;
            g_peds[g_taxi.ped].keep = false;
        }
        char buf[96];
        snprintf(buf, sizeof(buf), "Taxi shift over: %d fares, $%d", g_taxi.fares, g_taxi.earned);
        msg_sub(buf, 3.0f);
        g_taxi.active = false;
        return;
    }
    Vehicle& v = g_veh[pl.vehicle];
    float speed = len(v.rb.vel);
    if (g_taxi.stage == 0) {
        // keep the passenger alive near the player
        if (g_taxi.ped < 0 || !g_peds[g_taxi.ped].active) { taxi_new_fare(pp); return; }
        Ped& pd = g_peds[g_taxi.ped];
        pd.ch.state = CS_DANCE;
        pd.mode = PED_IDLE;
        pd.timer = 1e9f;
        g_taxi.pickup = pd.ch.pos;
        float d = dist_xz(pp, pd.ch.pos);
        for (int k = 0; k < 6; k++) sprite_add(pd.ch.pos + V3(0, 2.4f + k * 1.0f, 0), 0.9f, V4(1.0f, 0.8f, 0.1f, 0.35f), 2);
        if (d < 9.0f && speed < 2.5f) {
            pd.active = false;   // boards the cab
            g_taxi.ped = -1;
            g_taxi.stage = 1;
            g_taxi.dest = taxi_random_point(pp, 300.0f, 950.0f);
            g_taxi.timer = dist_xz(pp, g_taxi.dest) / 11.0f + 25.0f;
            audio_play_at(SND_DOOR, pp, 0.8f);
            msg_sub("Passenger on board - drive to the destination!", 3.0f);
            G.hasWaypoint = true;
            G.waypoint = g_taxi.dest;
        } else if (d < 30.0f) msg_help("Stop next to the passenger");
    } else {
        g_taxi.timer -= dt;
        v3 d3 = g_taxi.dest;
        for (int k = 0; k < 10; k++) sprite_add(d3 + V3(0, 1.0f + k * 2.0f, 0), 3.0f, V4(1.0f, 0.75f, 0.1f, 0.3f), 2);
        dyn_add(MESH_CYL, inst_make(d3 - V3(0, 0.4f, 0), qidentity(), V3(6.0f, 0.6f, 6.0f), V4(1.0f, 0.8f, 0.2f, 1), V4(MAT_NEON, 0, 0, 0)));
        float d = dist_xz(pp, d3);
        if (d < 12.0f && speed < 3.0f) {
            int pay = 60 + (int)(dist_xz(g_taxi.pickup, d3) * 0.35f) + (int)(maxf(g_taxi.timer, 0.0f) * 2.0f);
            g_taxi.fares++;
            G.st->taxiFares++;
            G.st->goodDeeds++;
            g_taxi.earned += pay;
            add_money(pay);
            char buf[64];
            snprintf(buf, sizeof(buf), "FARE +$%d", pay);
            msg_big(buf, 2.0f, rgba8(255, 210, 40, 255));
            audio_play_2d(SND_PICKUP, 0.8f);
            // drop the passenger off on the sidewalk
            int slot = ped_alloc();
            if (slot >= 0) {
                v3 side = rb_local_to_world(&v.rb, V3(vdef(&v).halfExt.x + 1.0f, 0, 0));
                side.y = world_ground(side + V3(0, 2, 0), 2.0f);
                character_init(g_peds[slot].ch, side, 0, random_look(&g_pedRng));
                g_peds[slot].mode = PED_WANDER;
                g_peds[slot].speed = 1.3f;
            }
            G.hasWaypoint = false;
            taxi_new_fare(pp);
        } else if (g_taxi.timer <= 0) {
            msg_big("TOO SLOW!", 2.0f, rgba8(255, 80, 80, 255));
            msg_sub("The passenger jumped out without paying.", 3.0f);
            audio_play_2d(SND_FAIL, 0.6f);
            G.hasWaypoint = false;
            taxi_new_fare(pp);
        }
    }
}

// ---------------------------------------------------------------------
//  Ambient life: seagulls over the beach, sail boats in the bay and a
//  small plane circling the island.
// ---------------------------------------------------------------------
static void ambient_life_render(v3 cam, float t) {
    // seagulls: small flocks circling over the beach and the harbor
    static const v3 flockCenters[4] = {{1420, 26, -100}, {1430, 30, 520}, {950, 34, -1150}, {1500, 22, 260}};
    for (int f = 0; f < 4; f++) {
        v3 c = flockCenters[f];
        if (dist2(c, cam) > 700.0f * 700.0f) continue;
        for (int i = 0; i < 7; i++) {
            float ph = t * (0.18f + 0.03f * i) + i * 0.9f + f * 2.0f;
            float r = 25.0f + i * 6.0f;
            v3 p = c + V3(cosf(ph) * r, sinf(ph * 2.3f + i) * 4.0f, sinf(ph) * r * 0.7f);
            v3 vel = V3(-sinf(ph) * r, 0, cosf(ph) * r * 0.7f);
            float yaw = atan2f(-vel.x, -vel.z);
            float flap = sinf(t * 9.0f + i * 1.7f) * 0.5f;
            quat body = qyaw(yaw) * qaxis(V3(0, 0, 1), -0.25f);
            dyn_add(MESH_BOX_CENTER, inst_make(p, body, V3(0.12f, 0.12f, 0.5f), V4(0.95f, 0.95f, 0.95f, 1), V4(0, 0, 0, 0)));
            for (int sgn = -1; sgn <= 1; sgn += 2) {
                quat wq = body * qaxis(V3(0, 0, 1), sgn * flap);
                v3 wp = p + qrot(wq, V3(sgn * 0.45f, 0, 0));
                dyn_add(MESH_BOX_CENTER, inst_make(wp, wq, V3(0.8f, 0.03f, 0.22f), V4(0.9f, 0.9f, 0.92f, 1), V4(0, 0, 0, 0)));
            }
        }
    }
    // sail boats drifting along the coast
    for (int i = 0; i < 4; i++) {
        float ang = t * 0.006f + i * 1.6f;
        v3 c = V3(1850, 0, 200) + V3(cosf(ang) * 260.0f, 0, sinf(ang) * 700.0f);
        if (i >= 2) c = V3(700 + cosf(ang) * 150.0f, 0, -1280 + sinf(ang) * 90.0f);
        if (dist2(c, cam) > 2500.0f * 2500.0f) continue;
        v3 dir = norm(V3(-sinf(ang) * (i >= 2 ? 150.0f : 260.0f), 0, cosf(ang) * (i >= 2 ? 90.0f : 700.0f)));
        float wh = wave_height(c.x, c.z);
        quat q = qyaw(atan2f(-dir.x, -dir.z)) * qaxis(V3(0, 0, 1), sinf(t * 0.9f + i) * 0.06f) * qaxis(V3(1, 0, 0), sinf(t * 1.3f + i) * 0.04f);
        v3 p = V3(c.x, wh - 0.2f, c.z);
        dyn_add(MESH_BOX_BASE, inst_make(p, q, V3(2.2f, 1.0f, 7.0f), V4(0.95f, 0.95f, 0.97f, 1), V4(0, 0, 0, 0)));
        dyn_add(MESH_CYL, inst_make(p + qrot(q, V3(0, 1.0f, -0.5f)), q, V3(0.08f, 9.0f, 0.08f), V4(0.8f, 0.8f, 0.8f, 1), V4(MAT_METAL, 0, 0, 0)));
        dyn_add(MESH_PRISM, inst_make(p + qrot(q, V3(0, 1.4f, 0.9f)), q * qaxis(V3(0, 0, 1), PI * 0.5f) * qyaw(PI * 0.5f), V3(2.6f, 0.05f, 7.4f), V4(hex3(PASTELS[i * 3 % 10]), 1), V4(MAT_CLOTH, 0, 0, 0)));
    }
    // a small plane circling the island
    {
        float ang = t * 0.045f;
        v3 c = V3(cosf(ang) * 1700.0f, 380.0f + sinf(t * 0.1f) * 30.0f, sinf(ang) * 1500.0f);
        if (dist2(c, cam) < 4000.0f * 4000.0f) {
            v3 vel = V3(-sinf(ang) * 1700.0f, 0, cosf(ang) * 1500.0f);
            quat q = qyaw(atan2f(-vel.x, -vel.z)) * qaxis(V3(0, 0, 1), 0.25f);
            dyn_add(MESH_VEH0 + VT_PLANE, inst_make(c, q, V3(1, 1, 1), V4(0.95f, 0.3f, 0.45f, 1), V4(0, 0, 0, 4)));
            dyn_add(MESH_PROPELLER, inst_make(c + qrot(q, V3(0, 1.28f, -3.5f)), q * qaxis(V3(0, 0, 1), t * 60.0f), V3(1, 1, 1), V4(1, 1, 1, 1), V4(0, 0, 0, 0)));
        }
    }
}
