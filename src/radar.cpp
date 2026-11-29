// =====================================================================
//  NEON PALMS - radar.cpp
//  HUD minimap (rotating or north-up radar with blips), GPS route along
//  the road network, and the health / armor bars.
// =====================================================================

// ---------------------------------------------------------------------
//  GPS: shortest path over the road graph (A*)
// ---------------------------------------------------------------------
#define GPS_MAX_PTS 2048
#define GPS_MAX_NODES 4096
struct Gps {
    v3 pts[GPS_MAX_PTS];
    int n;
    v3 dest;
    bool active;
    float timer;
    float length;
    u32 color;
};
static Gps g_gps;

static bool node_is_street(int n) {
    const RoadNode& nd = W.nodes[n];
    for (int k = 0; k < nd.nEdge; k++) {
        int t = W.edges[nd.edge[k]].type;
        if (t != ROAD_RUNWAY && t != ROAD_APRON) return true;
    }
    return false;
}

static bool gps_nearest(v3 p, int* edge, float* sOnEdge, v3* onRoad) {
    RoadHit h;
    if (road_nearest(p.x, p.z, 400.0f, &h) && W.edges[h.edge].type != ROAD_RUNWAY && W.edges[h.edge].type != ROAD_APRON) {
        *edge = h.edge;
        *sOnEdge = h.s;
        const RoadEdge& e = W.edges[h.edge];
        v3 a = W.pts[e.p0 + h.seg], b = W.pts[e.p0 + h.seg + 1];
        *onRoad = lerp(a, b, h.t);
        return true;
    }
    // far from any road: use the closest node
    float bd = 1e18f;
    int bn = -1;
    for (int i = 0; i < W.nodes.count; i++) {
        float d = dist2(W.nodes[i].p, p);
        if (d < bd && W.nodes[i].nEdge > 0 && node_is_street(i)) { bd = d; bn = i; }
    }
    if (bn < 0) return false;
    *edge = W.nodes[bn].edge[0];
    for (int k = 0; k < W.nodes[bn].nEdge; k++) {
        int t = W.edges[W.nodes[bn].edge[k]].type;
        if (t != ROAD_RUNWAY && t != ROAD_APRON) { *edge = W.nodes[bn].edge[k]; break; }
    }
    const RoadEdge& e = W.edges[*edge];
    *sOnEdge = e.a == bn ? 0.0f : e.length;
    *onRoad = W.nodes[bn].p;
    return true;
}

static void gps_push(v3 p) {
    if (g_gps.n >= GPS_MAX_PTS) return;
    if (g_gps.n > 0 && dist2(g_gps.pts[g_gps.n - 1], p) < 0.25f) return;
    g_gps.pts[g_gps.n++] = p;
}

// append the polyline of edge e from distance s0 to s1 (either direction)
static void gps_push_edge(int ei, float s0, float s1) {
    const RoadEdge& e = W.edges[ei];
    if (s0 <= s1) {
        for (int i = 0; i < e.np; i++) {
            float d = W.ptDist[e.p0 + i];
            if (d > s0 && d < s1) gps_push(W.pts[e.p0 + i]);
        }
    } else {
        for (int i = e.np - 1; i >= 0; i--) {
            float d = W.ptDist[e.p0 + i];
            if (d < s0 && d > s1) gps_push(W.pts[e.p0 + i]);
        }
    }
}

static bool gps_route(v3 from, v3 to) {
    g_gps.n = 0;
    int ea, eb;
    float sa, sb;
    v3 ra, rb;
    if (!gps_nearest(from, &ea, &sa, &ra) || !gps_nearest(to, &eb, &sb, &rb)) return false;
    int N = mini(W.nodes.count, GPS_MAX_NODES);
    static float gcost[GPS_MAX_NODES];
    static int prevNode[GPS_MAX_NODES], prevEdge[GPS_MAX_NODES];
    static bool closed[GPS_MAX_NODES];
    for (int i = 0; i < N; i++) { gcost[i] = 1e18f; prevNode[i] = -1; prevEdge[i] = -1; closed[i] = false; }
    const RoadEdge& EA = W.edges[ea];
    const RoadEdge& EB = W.edges[eb];
    gcost[EA.a] = sa; prevEdge[EA.a] = -2;
    gcost[EA.b] = EA.length - sa; prevEdge[EA.b] = -2;
    // same edge: direct
    if (ea == eb) {
        gps_push(from); gps_push(ra);
        gps_push_edge(ea, sa, sb);
        gps_push(rb); gps_push(to);
        return true;
    }
    int goalNode = -1;
    float bestTotal = 1e18f;
    for (int iter = 0; iter < N; iter++) {
        // pick the open node with the lowest f = g + h
        int cur = -1;
        float bf = 1e18f;
        for (int i = 0; i < N; i++) {
            if (closed[i] || gcost[i] >= 1e17f) continue;
            float f = gcost[i] + dist(W.nodes[i].p, rb) * 0.9f;
            if (f < bf) { bf = f; cur = i; }
        }
        if (cur < 0 || bf >= bestTotal) break;
        closed[cur] = true;
        // reaching the destination edge
        if (cur == EB.a || cur == EB.b) {
            float tail = cur == EB.a ? sb : EB.length - sb;
            if (gcost[cur] + tail < bestTotal) { bestTotal = gcost[cur] + tail; goalNode = cur; }
        }
        const RoadNode& n = W.nodes[cur];
        for (int k = 0; k < n.nEdge; k++) {
            int ei = n.edge[k];
            const RoadEdge& e = W.edges[ei];
            int o = e.a == cur ? e.b : e.a;
            if (o < 0 || o >= N || closed[o]) continue;
            float c = gcost[cur] + e.length * (e.type == ROAD_RUNWAY || e.type == ROAD_APRON ? 5.0f : 1.0f);
            if (c < gcost[o]) { gcost[o] = c; prevNode[o] = cur; prevEdge[o] = ei; }
        }
    }
    bool partial = false;
    if (goalNode < 0) {
        // the destination is not connected: route to the reachable node closest to it
        float bd = 1e18f;
        for (int i = 0; i < N; i++) {
            if (!closed[i]) continue;
            float d = dist2(W.nodes[i].p, rb);
            if (d < bd) { bd = d; goalNode = i; }
        }
        if (goalNode < 0) return false;
        partial = true;
    }
    // walk back from the goal node to a start node
    static int chain[GPS_MAX_NODES];
    int cn = 0;
    for (int c = goalNode; c >= 0 && cn < GPS_MAX_NODES; c = prevNode[c]) {
        chain[cn++] = c;
        if (prevEdge[c] == -2) break;
    }
    // chain[cn-1] is the start node (an end of EA)
    gps_push(from);
    gps_push(ra);
    int startNode = chain[cn - 1];
    gps_push_edge(ea, sa, startNode == EA.a ? 0.0f : EA.length);
    gps_push(W.nodes[startNode].p);
    for (int i = cn - 1; i > 0; i--) {
        int a = chain[i], b = chain[i - 1];
        int ei = prevEdge[b];
        const RoadEdge& e = W.edges[ei];
        if (e.a == a) gps_push_edge(ei, 0.0f, e.length);
        else gps_push_edge(ei, e.length, 0.0f);
        gps_push(W.nodes[b].p);
    }
    if (!partial) {
        gps_push_edge(eb, goalNode == EB.a ? 0.0f : EB.length, sb);
        gps_push(rb);
    }
    gps_push(to);
    g_gps.length = bestTotal;
    return true;
}

static void gps_update(float dt) {
    v3 dest;
    u32 col;
    bool want = false;
    if (mission_active() && g_m.hasGoal) { dest = g_m.goal; col = rgba8(255, 205, 70, 255); want = true; }
    else if (G.hasWaypoint) { dest = G.waypoint; col = rgba8(255, 80, 200, 255); want = true; }
    if (!want || !G.settings.gps) { g_gps.active = false; return; }
    // flying or boating: no road route
    if (G.player.vehicle >= 0) {
        int cls = vdef(&g_veh[G.player.vehicle]).cls;
        if (cls != VC_CAR) { g_gps.active = false; return; }
    }
    g_gps.timer -= dt;
    v3 from = player_pos();
    bool moved = g_gps.n > 0 && dist_xz(from, g_gps.pts[0]) > 30.0f;
    if (!g_gps.active || g_gps.timer <= 0 || dist_xz(dest, g_gps.dest) > 15.0f || moved) {
        g_gps.timer = 1.0f;
        g_gps.dest = dest;
        g_gps.active = gps_route(from, dest);
    }
    g_gps.color = col;
    // keep the first point glued to the player
    if (g_gps.active && g_gps.n > 0) g_gps.pts[0] = from;
}

// ---------------------------------------------------------------------
//  Minimap
// ---------------------------------------------------------------------
struct Radar {
    float cx, cy, R, range, rot;
    v3 center;
};
static Radar g_radar;

static bool radar_xy(v3 w, float* sx, float* sy, bool clampToRim = false, float rimPad = 7) {
    Radar& r = g_radar;
    v3 d = w - r.center;
    float c = cosf(r.rot), sn = sinf(r.rot);
    float x = d.x * c - d.z * sn, z = d.x * sn + d.z * c;
    *sx = r.cx + x / r.range * r.R;
    *sy = r.cy + z / r.range * r.R;
    float dx = *sx - r.cx, dy = *sy - r.cy;
    float l = sqrtf(dx * dx + dy * dy);
    float lim = r.R - rimPad * g_ui.scale;
    if (l > lim) {
        if (!clampToRim) return false;
        *sx = r.cx + dx / l * lim;
        *sy = r.cy + dy / l * lim;
    }
    return true;
}

static void blip_dot(float x, float y, float r, u32 col) {
    ui_circle(x, y, r + 1.6f * g_ui.scale, rgba8(0, 0, 0, 170), 12);
    ui_circle(x, y, r, col, 12);
}
static void blip_square(float x, float y, float r, u32 col) {
    ui_rect(x - r - 1.5f * g_ui.scale, y - r - 1.5f * g_ui.scale, (r + 1.5f * g_ui.scale) * 2, (r + 1.5f * g_ui.scale) * 2, rgba8(0, 0, 0, 170));
    ui_rect(x - r, y - r, r * 2, r * 2, col);
}
static void blip_letter(float x, float y, float r, u32 col, const char* letter) {
    ui_circle(x, y, r + 2 * g_ui.scale, rgba8(0, 0, 0, 200), 16);
    ui_circle(x, y, r, col, 16);
    ui_text(x, y + r * 0.55f, r * 1.5f, letter, rgba8(20, 16, 10, 255), ALIGN_CENTER);
}

static void minimap_draw() {
    float s = g_ui.scale * G.settings.hudScale;
    static const float sizes[3] = {100, 125, 155};
    float R = sizes[clampi(G.settings.minimapSize, 0, 2)] * s;
    Player& p = G.player;
    v3 pp = player_pos();
    float speed = p.vehicle >= 0 ? len(g_veh[p.vehicle].rb.vel) : 0;
    bool air = p.vehicle >= 0 && (vdef(&g_veh[p.vehicle]).cls == VC_HELI || vdef(&g_veh[p.vehicle]).cls == VC_PLANE);
    static const float zooms[3] = {0.65f, 1.0f, 1.6f};
    float range = (150.0f + clampf(speed * 3.5f, 0.0f, 230.0f) + (air ? 380.0f : 0.0f)) * zooms[clampi(G.settings.minimapZoom, 0, 2)];
    static float smoothRange = 0;
    smoothRange = smoothRange <= 0 ? range : approach_exp(smoothRange, range, 2.0f, 1.0f / 60.0f);
    Radar& r = g_radar;
    r.R = R;
    r.cx = 44 * s + R;
    r.cy = g_ui.h - 64 * s - R;
    r.range = smoothRange;
    r.rot = G.settings.minimapRotate ? G.cam.yaw : 0.0f;
    r.center = pp;
    float uvR = r.range / WORLD_SIZE;
    // frame + map
    ui_circle(r.cx + 3 * s, r.cy + 4 * s, R + 7 * s, rgba8(0, 0, 0, 90), 48);
    ui_circle(r.cx, r.cy, R + 6 * s, rgba8(12, 12, 22, 235), 48);
    ui_map_circle(r.cx, r.cy, R, world_to_map_uv(pp), uvR, -r.rot, rgba8(255, 255, 255, 245), WG.radarTex);
    // GPS route (masked by the circle)
    if (g_gps.active && g_gps.n > 1) {
        float px0 = 0, py0 = 0;
        for (int i = 0; i < g_gps.n; i++) {
            v3 d = g_gps.pts[i] - r.center;
            float c = cosf(r.rot), sn = sinf(r.rot);
            float x = r.cx + (d.x * c - d.z * sn) / r.range * R, y = r.cy + (d.x * sn + d.z * c) / r.range * R;
            if (i > 0) {
                ui_line_masked(V2(px0, py0), V2(x, y), 7.5f * s, rgba8(0, 0, 0, 150));
            }
            px0 = x; py0 = y;
        }
        for (int i = 0; i < g_gps.n; i++) {
            v3 d = g_gps.pts[i] - r.center;
            float c = cosf(r.rot), sn = sinf(r.rot);
            float x = r.cx + (d.x * c - d.z * sn) / r.range * R, y = r.cy + (d.x * sn + d.z * c) / r.range * R;
            if (i > 0) ui_line_masked(V2(px0, py0), V2(x, y), 4.5f * s, g_gps.color);
            px0 = x; py0 = y;
        }
    }
    ui_flush();
    // rim with a soft gradient + compass
    ui_ring(r.cx, r.cy, R - 1 * s, R + 3 * s, rgba8(255, 255, 255, 150), 64);
    {
        float nx, ny;
        v3 north = pp + V3(0, 0, -r.range * 3.0f);
        radar_xy(north, &nx, &ny, true, 0);
        ui_circle(nx, ny, 11 * s, rgba8(20, 20, 30, 235), 16);
        ui_text(nx, ny + 7 * s, 17 * s, "N", rgba8(255, 255, 255, 255), ALIGN_CENTER);
    }
    float bx, by;
    // pickups (only close ones)
    for (int i = 0; i < MAX_PICKUPS; i++) {
        const Pickup& k = g_pick[i];
        if (!k.active) continue;
        if (dist_xz(k.p, pp) > r.range * 0.95f) continue;
        if (!radar_xy(k.p, &bx, &by)) continue;
        u32 c = k.kind == PK_WEAPON || k.kind == PK_AMMO ? rgba8(255, 160, 60) : (k.kind == PK_HEALTH ? rgba8(90, 230, 120) : (k.kind == PK_ARMOR ? rgba8(90, 150, 255) : rgba8(120, 255, 150)));
        blip_dot(bx, by, 3.2f * s, c);
    }
    // races
    if (g_rs.race < 0) {
        for (int i = 0; i < g_nRaces; i++) {
            v3 m = race_marker_pos(i);
            if (dist_xz(m, pp) > r.range * 1.3f) continue;
            if (radar_xy(m, &bx, &by)) blip_square(bx, by, 4.5f * s, rgba8(60, 220, 255));
        }
    } else {
        Race& rc = g_races[g_rs.race];
        radar_xy(rc.cp[g_rs.next], &bx, &by, true);
        blip_dot(bx, by, 7 * s, rgba8(255, 210, 40));
    }
    // story places
    if (radar_xy(SP.shack, &bx, &by)) blip_letter(bx, by, 7.5f * s, rgba8(255, 111, 181), "L");
    if (radar_xy(SP.garage, &bx, &by)) blip_letter(bx, by, 7.5f * s, rgba8(183, 227, 90), "R");
    for (int i = 0; i < NUM_SHOPS; i++)
        if (radar_xy(g_shopPos[i], &bx, &by)) blip_letter(bx, by, 7.0f * s, rgba8(190, 110, 255), "C");
    // people: hostiles red, cops blue, partner in their color
    for (int i = 0; i < MAX_PEDS; i++) {
        const Ped& pd = g_peds[i];
        if (!pd.active || pd.dead || pd.ch.state == CS_IN_VEHICLE) continue;
        bool hostile = pd.mode == PED_COMBAT || pd.mode == PED_GUARD;
        bool cop = pd.faction == FAC_COP && pd.mode == PED_COP;
        bool buddy = pd.faction == FAC_BUDDY;
        if (!hostile && !cop && !buddy) continue;
        if (!radar_xy(pd.ch.pos, &bx, &by, buddy)) continue;
        u32 c = buddy ? rgba_hex(HERO_COLORS[1 - G.hero], 255) : (cop ? rgba8(80, 130, 255) : rgba8(255, 60, 60));
        blip_dot(bx, by, (buddy ? 4.5f : 3.4f) * s, c);
    }
    // police cars + helicopter
    for (int i = 0; i < MAX_VEHICLES; i++) {
        const Vehicle& v = g_veh[i];
        if (!v.active || v.wrecked) continue;
        bool cop = v.ai == AI_POLICE || v.ai == AI_POLICE_HELI;
        bool enemy = v.ai == AI_RACER + 1 || v.ai == AI_RACER + 2;
        if (!cop && !enemy) continue;
        if (!radar_xy(v.rb.pos, &bx, &by, enemy)) continue;
        bool flash = fmodf(G.time * 4.0f, 1.0f) < 0.5f;
        u32 c = enemy ? rgba8(255, 60, 60) : (g_wanted.stars > 0 ? (flash ? rgba8(255, 50, 50) : rgba8(60, 90, 255)) : rgba8(90, 130, 255));
        blip_dot(bx, by, 5 * s, c);
    }
    // mission marker / objective / waypoint (clamped to the rim)
    v3 tgt;
    if (g_m.state == MS_NONE && !story_done()) {
        tgt = mission_start_pos(story_step());
        radar_xy(tgt, &bx, &by, true);
        blip_letter(bx, by, 8.5f * s, rgba8(255, 205, 70), MISSIONS[story_step()].hero == 0 ? "D" : "T");
    }
    if (mission_active() && g_m.hasGoal) {
        radar_xy(g_m.goal, &bx, &by, true);
        blip_dot(bx, by, 6.5f * s, rgba8(255, 205, 70));
    }
    if (G.hasWaypoint) {
        radar_xy(G.waypoint, &bx, &by, true);
        ui_star(bx, by, 9 * s, rgba8(0, 0, 0, 180));
        ui_star(bx, by, 7.5f * s, rgba8(255, 80, 200));
    }
    if (g_taxi.active) {
        radar_xy(g_taxi.stage == 0 ? g_taxi.pickup : g_taxi.dest, &bx, &by, true);
        blip_dot(bx, by, 6.5f * s, rgba8(255, 210, 40));
    }
    // the player arrow
    {
        float pyaw = p.vehicle >= 0 ? yaw_of(qforward(g_veh[p.vehicle].rb.rot)) : p.ch.yaw;
        float a = -(pyaw - r.rot) - PI * 0.5f;
        float ar = 10 * s;
        v2 tip = V2(r.cx + cosf(a) * ar * 1.35f, r.cy + sinf(a) * ar * 1.35f);
        v2 lft = V2(r.cx + cosf(a + 2.45f) * ar, r.cy + sinf(a + 2.45f) * ar);
        v2 rgt = V2(r.cx + cosf(a - 2.45f) * ar, r.cy + sinf(a - 2.45f) * ar);
        v2 back = V2(r.cx - cosf(a) * ar * 0.35f, r.cy - sinf(a) * ar * 0.35f);
        ui_tri(V2(tip.x + 1.5f * s, tip.y + 1.5f * s), V2(lft.x + 1.5f * s, lft.y + 1.5f * s), V2(back.x + 1.5f * s, back.y + 1.5f * s), rgba8(0, 0, 0, 150));
        ui_tri(tip, lft, back, rgba8(255, 255, 255));
        ui_tri(tip, back, rgt, rgba8(225, 225, 235));
    }
    // health + armor bars
    float bw = R * 2, hy = r.cy + R + 14 * s, bh = 8 * s;
    float hp = clampf(p.ch.health / 100.0f, 0, 1), ar = clampf(p.ch.armor / 100.0f, 0, 1);
    float hw = bw * 0.62f, aw = bw - hw - 6 * s;
    ui_rect(r.cx - R, hy, hw, bh, rgba8(0, 0, 0, 170));
    bool low = hp < 0.3f && fmodf(G.time * 3.0f, 1.0f) < 0.5f;
    ui_rect(r.cx - R, hy, hw * hp, bh, low ? rgba8(255, 70, 70, 240) : rgba8(90, 215, 120, 240));
    ui_rect(r.cx - R + hw + 6 * s, hy, aw, bh, rgba8(0, 0, 0, 170));
    ui_rect(r.cx - R + hw + 6 * s, hy, aw * ar, bh, rgba8(80, 150, 255, 240));
    if (p.vehicle >= 0) {
        float vh = clampf(g_veh[p.vehicle].health / 1000.0f, 0, 1);
        ui_rect(r.cx - R, hy + bh + 4 * s, bw, 4 * s, rgba8(0, 0, 0, 150));
        ui_rect(r.cx - R, hy + bh + 4 * s, bw * vh, 4 * s, vh > 0.35f ? rgba8(230, 230, 240, 220) : rgba8(255, 150, 60, 230));
    }
    // altimeter for aircraft
    if (air) {
        float alt = pp.y - maxf(terrain_height(pp.x, pp.z), 0.0f);
        float ax = r.cx + R + 16 * s, ah = R * 1.6f, ay = r.cy - ah * 0.5f;
        ui_rect(ax, ay, 6 * s, ah, rgba8(0, 0, 0, 150));
        float t = saturate(alt / 1500.0f);
        ui_rect(ax, ay + ah * (1 - t), 6 * s, ah * t, rgba8(120, 220, 255, 220));
        char buf[32];
        if (G.settings.imperial) snprintf(buf, sizeof(buf), "%d ft", (int)(alt * 3.281f));
        else snprintf(buf, sizeof(buf), "%d m", (int)alt);
        ui_text(ax + 12 * s, ay + ah * (1 - t) + 6 * s, 17 * s, buf, rgba8(200, 240, 255, 230));
    }
}
