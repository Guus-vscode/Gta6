// =====================================================================
//  NEON PALMS - ai.cpp
//  Traffic driving on the road graph (lanes, traffic lights, following
//  distance), police pursuit, and the wanted level system.
// =====================================================================

enum AiMode { AI_NONE = 0, AI_TRAFFIC, AI_POLICE, AI_PARKED, AI_PANIC, AI_POLICE_HELI, AI_RACER };

static Rng g_aiRng = {0xA11CE};

static int light_state(const RoadNode& n, int axis, float t) {
    float tt = fmodf(t + n.lightPhase, 26.0f);
    if (axis == 0) return tt < 10.0f ? 2 : (tt < 13.0f ? 1 : 0);
    return tt < 13.0f ? 0 : (tt < 23.0f ? 2 : 1);
}

// point on edge e at distance s measured from the start node in travel direction dir
static v3 edge_point(const RoadEdge& e, float s, int dir, v3* tangent) {
    float d = dir > 0 ? s : e.length - s;
    d = clampf(d, 0, e.length);
    int i = 0;
    // binary search in cumulative distance
    int lo = e.p0, hi = e.p0 + e.np - 1;
    while (hi - lo > 1) {
        int mid = (lo + hi) / 2;
        if (W.ptDist[mid] <= d) lo = mid; else hi = mid;
    }
    i = lo;
    float d0 = W.ptDist[i], d1 = W.ptDist[i + 1];
    float t = d1 > d0 ? (d - d0) / (d1 - d0) : 0;
    v3 a = W.pts[i], b = W.pts[i + 1];
    v3 p = lerp(a, b, t);
    v3 tg = norm(flat(b - a));
    if (dir < 0) tg = -tg;
    if (tangent) *tangent = tg;
    return p;
}

static float lane_offset(const RoadEdge& e, int lane) {
    if (e.lanes <= 0) return 0;
    return 3.4f * (lane + 0.5f);
}

static int edge_start_node(const RoadEdge& e, int dir) { return dir > 0 ? e.a : e.b; }
static int edge_end_node(const RoadEdge& e, int dir) { return dir > 0 ? e.b : e.a; }

static float node_trim(const RoadNode& n) { return n.grid ? maxf(n.hx, n.hz) + 1.0f : 2.0f; }

static bool edge_drivable(const RoadEdge& e) { return e.speed > 0; }

static void ai_choose_next(Vehicle& v, v3 goal, bool towardGoal) {
    const RoadEdge& e = W.edges[v.aiEdge];
    int node = edge_end_node(e, v.aiDir);
    const RoadNode& n = W.nodes[node];
    int cands[8], nc = 0;
    for (int k = 0; k < n.nEdge; k++) {
        int ei = n.edge[k];
        if (ei == v.aiEdge) continue;
        if (!edge_drivable(W.edges[ei])) continue;
        cands[nc++] = ei;
    }
    if (nc == 0) {
        v.aiNext = v.aiEdge;
        v.aiNextDir = -v.aiDir;
        return;
    }
    int pick = cands[rng_int(&g_aiRng, nc)];
    if (v.type == VT_BUS) {
        // bus lines run straight along the streets; turn only where the street ends
        v3 tIn;
        edge_point(e, e.length - 0.5f, v.aiDir, &tIn);
        float bestDot = -2.0f;
        for (int k = 0; k < nc; k++) {
            const RoadEdge& c = W.edges[cands[k]];
            int cdir = c.a == node ? 1 : -1;
            v3 tOut;
            edge_point(c, minf(2.0f, c.length), cdir, &tOut);
            // straight on is best; a wide left turn beats a tight right turn for a 12 m bus
            float dd = dot(tIn, tOut) + (c.grid ? 0.3f : 0.0f) + (c.lanes >= 2 ? 0.2f : 0.0f) - 0.6f * maxf(0.0f, dot(tOut, V3(-tIn.z, 0, tIn.x)));
            if (dd > bestDot) { bestDot = dd; pick = cands[k]; }
        }
    }
    if (towardGoal) {
        float best = 1e18f;
        for (int k = 0; k < nc; k++) {
            const RoadEdge& c = W.edges[cands[k]];
            int other = c.a == node ? c.b : c.a;
            float d = dist2(W.nodes[other].p, goal);
            if (d < best) { best = d; pick = cands[k]; }
        }
    }
    v.aiNext = pick;
    v.aiNextDir = W.edges[pick].a == node ? 1 : -1;
}

static void ai_place_on_edge(Vehicle& v, int edge, int dir, float s, int lane) {
    v.aiEdge = edge;
    v.aiDir = dir;
    v.aiS = s;
    v.aiLane = lane;
    v.aiNext = -1;
}

// project vehicle onto its current edge (update aiS)
static void ai_track_progress(Vehicle& v) {
    const RoadEdge& e = W.edges[v.aiEdge];
    // search nearby s values
    float bestS = v.aiS, bestD = 1e9f;
    for (int k = -6; k <= 12; k++) {
        float s = v.aiS + k * 1.0f;
        if (s < 0 || s > e.length) continue;
        v3 p = edge_point(e, s, v.aiDir, 0);
        float d = dist2(p, v.rb.pos);
        if (d < bestD) { bestD = d; bestS = s; }
    }
    v.aiS = bestS;
}

// returns the speed limit we want because of something ahead (vehicles, peds, player)
static float ai_obstacle_speed(Vehicle& v, v3 fwd, float speed, int selfIndex);
static v3 g_playerPosForAI;
static int g_playerVehicleForAI = -1;
static float g_gameClock;

static inline v3 lane_right(v3 tg) { return V3(-tg.z, 0, tg.x); }
static inline v3 cubic_bezier(v3 a, v3 b, v3 c, v3 d, float u) {
    float iu = 1 - u;
    return a * (iu * iu * iu) + b * (3 * iu * iu * u) + c * (3 * iu * u * u) + d * (u * u * u);
}

// geometry of the turn from the current lane into the next lane
struct TurnGeo { v3 p0, t0, p1, t1, c0, c1; float sEnd, st, curveLen; int lane2; };
static void ai_turn_geo(const Vehicle& v, TurnGeo* g) {
    const RoadEdge& e = W.edges[v.aiEdge];
    const RoadEdge& ne = W.edges[v.aiNext];
    float trimEnd = node_trim(W.nodes[edge_end_node(e, v.aiDir)]);
    g->sEnd = maxf(e.length - trimEnd, 0.0f);
    g->p0 = edge_point(e, g->sEnd, v.aiDir, &g->t0);
    g->p0 += lane_right(g->t0) * lane_offset(e, v.aiLane);
    g->st = minf(node_trim(W.nodes[edge_start_node(ne, v.aiNextDir)]), ne.length);
    g->lane2 = mini(v.aiLane, ne.lanes - 1);
    g->p1 = edge_point(ne, g->st, v.aiNextDir, &g->t1);
    g->p1 += lane_right(g->t1) * lane_offset(ne, g->lane2);
    float chord = dist(g->p0, g->p1);
    g->c0 = g->p0 + g->t0 * (chord * 0.42f);
    g->c1 = g->p1 - g->t1 * (chord * 0.42f);
    g->curveLen = chord * 1.12f + 0.2f;
}

// point `ahead` meters further along the planned path (lane -> curve -> next lane)
static v3 ai_path_point(const Vehicle& v, const TurnGeo& g, float ahead) {
    const RoadEdge& e = W.edges[v.aiEdge];
    float s = v.aiS + ahead;
    v3 tg;
    if (s <= g.sEnd) {
        v3 p = edge_point(e, s, v.aiDir, &tg);
        return p + lane_right(tg) * lane_offset(e, v.aiLane);
    }
    float rem = s - g.sEnd;
    if (rem <= g.curveLen) return cubic_bezier(g.p0, g.c0, g.c1, g.p1, rem / g.curveLen);
    rem -= g.curveLen;
    const RoadEdge& ne = W.edges[v.aiNext];
    v3 p = edge_point(ne, minf(g.st + rem, ne.length), v.aiNextDir, &tg);
    return p + lane_right(tg) * lane_offset(ne, g.lane2);
}

static void crowd_bus_stop(int stop, int vi);   // crowd.cpp: people get on and off

static void ai_drive_traffic(Vehicle& v, int vi, float dt, bool police, v3 goal) {
    if (v.aiEdge < 0) return;
    const VehicleDef& d = vdef(&v);
    RigidBody& b = v.rb;
    v3 fwd = qforward(b.rot);
    float speed = dot(b.vel, fwd);
    ai_track_progress(v);
    if (v.aiNext < 0) ai_choose_next(v, goal, police);
    TurnGeo g;
    ai_turn_geo(v, &g);
    // inside the turn: progress is measured along the curve; switch edges once we are closer to the exit
    if (v.aiS > g.sEnd - 0.5f) {
        float dIn = dist_xz(b.pos, g.p0), dOut = dist_xz(b.pos, g.p1);
        float ext = v.aiS - g.sEnd;
        if (dOut < dIn || ext > g.curveLen) {
            int lane = g.lane2;
            float startS = maxf(g.st - dOut * 0.8f, 0.0f);
            ai_place_on_edge(v, v.aiNext, v.aiNextDir, startS, lane);
            ai_choose_next(v, goal, police);
            ai_track_progress(v);
            ai_turn_geo(v, &g);
        }
    }
    RoadEdge* e = &W.edges[v.aiEdge];
    int endNode = edge_end_node(*e, v.aiDir);
    float trimEnd = node_trim(W.nodes[endNode]);
    float remain = e->length - v.aiS;
    // while in the curve, estimate progress along it from the distance to the curve start
    float progress = v.aiS;
    if (v.aiS > g.sEnd) progress = g.sEnd + minf(dist_xz(b.pos, g.p0), g.curveLen);
    float look = 4.0f + fabsf(speed) * 0.45f;
    Vehicle tmp = v;
    tmp.aiS = progress;
    v3 target = ai_path_point(tmp, g, look);
    // target speed
    float vmax = e->speed * (police ? 1.6f : 1.0f);
    if (v.ai == AI_PANIC) vmax *= 1.4f;
    // braking curve for the turn at the end of this edge
    {
        v3 t1;
        edge_point(*e, e->length - 1, v.aiDir, &t1);
        v3 t2;
        const RoadEdge& ne = W.edges[v.aiNext];
        edge_point(ne, minf(node_trim(W.nodes[endNode]) + 2.0f, ne.length), v.aiNextDir, &t2);
        float turn = 1.0f - dot(t1, t2);
        float dCorner = maxf(remain - trimEnd, 0.0f);
        if (turn > 0.15f) {
            float vTurn = (police ? 10.0f : 6.0f) + (turn < 0.6f ? 5.0f : 0.0f);
            vmax = minf(vmax, sqrtf(vTurn * vTurn + 2.0f * 3.5f * dCorner));
        }
        // indicate before turning, keep it on until the car points down the new street
        v3 tNow;
        edge_point(*e, minf(v.aiS + 4.0f, e->length), v.aiDir, &tNow);
        bool aligned = dot(flat(fwd), tNow) > 0.92f;
        if (turn > 0.3f && dCorner < 45.0f && !police) v.blink = dot(t2, lane_right(t1)) > 0 ? 1 : -1;
        else if (aligned && v.blink != 2) v.blink = 0;
    }
    // curvature along long rural roads
    if (!e->grid) {
        v3 ta, tb;
        edge_point(*e, v.aiS, v.aiDir, &ta);
        edge_point(*e, minf(v.aiS + 35.0f, e->length), v.aiDir, &tb);
        float c = dot(ta, tb);
        if (c < 0.97f) vmax = minf(vmax, 9.0f + 60.0f * maxf(c - 0.75f, 0.0f));
    }
    // still turning (heading not yet aligned with the lane): keep it slow
    {
        v3 tg2;
        edge_point(*e, minf(v.aiS + 4.0f, e->length), v.aiDir, &tg2);
        float al = dot(flat(fwd), tg2);
        if (al < 0.85f) vmax = minf(vmax, police ? 11.0f : 6.5f);
    }
    // traffic lights
    const RoadNode& en = W.nodes[endNode];
    if (!police && en.light && e->grid) {
        int st = light_state(en, e->axis, g_gameClock);
        float stopDist = remain - trimEnd - 1.0f;
        if (st != 2 && stopDist > -1.0f && stopDist < 40.0f) {
            if (st == 0 || stopDist > 8.0f) vmax = minf(vmax, maxf(0.0f, stopDist * 0.45f - 0.3f));
        }
    }
    // city bus: pull in at the stops on our side of the street, let people on and off
    if (v.type == VT_BUS && v.ai == AI_TRAFFIC && e->grid) {
        for (int i = 0; i < W.busStops.count; i++) {
            const BusStop& bs = W.busStops[i];
            if (bs.edge != v.aiEdge || (bs.side > 0) != (v.aiDir > 0) || v.busLast == i) continue;
            float sStop = v.aiDir > 0 ? bs.s : e->length - bs.s;
            float dStop = sStop - v.aiS;
            if (dStop < -3.0f || dStop > 55.0f) continue;
            vmax = minf(vmax, sqrtf(2.0f * 1.3f * maxf(dStop, 0.0f)));
            if (dStop < 40.0f) v.blink = v.aiWait > 7.0f ? -1 : 1;   // pull in, then signal out
            if (dStop < 1.8f && fabsf(speed) < 0.8f) {
                float before = v.aiWait;
                v.aiWait += dt;
                vmax = 0;
                if (before < 1.2f && v.aiWait >= 1.2f) crowd_bus_stop(i, vi);
                if (v.aiWait > 9.0f) { v.busLast = i; v.aiWait = 0; }
            }
            break;
        }
    }
    float obst = ai_obstacle_speed(v, fwd, speed, vi);
    float targetSpeed = minf(vmax, obst);
    // steering: pure pursuit
    v3 local = rb_dir_to_local(&b, target - b.pos);
    float ang = atan2f(local.x, -local.z);
    v.inSteer = clampf(ang * (1.4f + 6.0f / (6.0f + fabsf(speed))), -1, 1);
    float err = targetSpeed - speed;
    v.inThrottle = clampf(err * 0.35f, 0, 1);
    v.inBrake = clampf(-err * 0.3f, 0, 1);
    v.aiHold = false;
    if (targetSpeed < 0.3f && speed < 0.5f) { v.inThrottle = 0; v.inBrake = 1.0f; v.aiHold = true; }
    v.inHandbrake = 0;
    // stuck handling
    if (targetSpeed > 3.0f && fabsf(speed) < 0.8f) v.aiStuck += dt; else v.aiStuck = maxf(0, v.aiStuck - dt * 2);
    if (v.aiStuck > 2.5f) {
        v.aiReverse = 1.6f;
        v.aiStuck = 0;
    }
    if (v.aiReverse > 0) {
        v.aiReverse -= dt;
        v.inThrottle = 0;
        v.inBrake = 0.8f;
        v.inSteer = -v.inSteer;
        v.aiHold = false;
    }
    if (obst < 1.0f && speed < 1.0f) v.aiHornT += dt; else v.aiHornT = 0;
    v.inHorn = v.aiHornT > 2.5f && fmodf(v.aiHornT, 3.0f) < 0.6f;
    (void)d;
}

static float ai_obstacle_speed(Vehicle& v, v3 fwd, float speed, int self) {
    float limit = 1e9f;
    float range = 8.0f + fabsf(speed) * 1.6f;
    v3 p = v.rb.pos + fwd * 2.0f;
    for (int i = 0; i < MAX_VEHICLES; i++) {
        if (i == self || !g_veh[i].active) continue;
        v3 dlt = g_veh[i].rb.pos - p;
        float dd = len(dlt);
        if (dd > range || dd < 0.1f) continue;
        float ahead = dot(dlt, fwd);
        if (ahead < 0) continue;
        float lat = len(dlt - fwd * ahead);
        if (lat > 2.3f) continue;
        float other = dot(g_veh[i].rb.vel, fwd);
        float gap = ahead - 3.0f;
        limit = minf(limit, maxf(0.0f, minf(other + gap * 0.5f, gap * 0.6f)));
    }
    for (int i = 0; i < MAX_PEDS; i++) {
        if (!g_peds[i].active || g_peds[i].ch.state == CS_IN_VEHICLE) continue;
        v3 dlt = g_peds[i].ch.pos - p;
        float ahead = dot(dlt, fwd);
        if (ahead < 0 || ahead > range) continue;
        float lat = len(flat(dlt - fwd * ahead));
        if (lat > 1.8f) continue;
        limit = minf(limit, maxf(0.0f, (ahead - 2.5f) * 0.5f));
    }
    if (g_playerVehicleForAI < 0) {
        v3 dlt = g_playerPosForAI - p;
        float ahead = dot(dlt, fwd);
        if (ahead > 0 && ahead < range && len(flat(dlt - fwd * ahead)) < 1.8f) limit = minf(limit, maxf(0.0f, (ahead - 2.5f) * 0.5f));
    }
    return limit;
}

// direct chase steering (police close to the target / off-road)
static void ai_drive_direct(Vehicle& v, v3 target, v3 targetVel, float maxSpeed) {
    RigidBody& b = v.rb;
    v.aiHold = false;
    v3 fwd = qforward(b.rot);
    float speed = dot(b.vel, fwd);
    float dist = dist_xz(b.pos, target);
    v3 aim = target + targetVel * clampf(dist / 30.0f, 0.0f, 1.5f);
    v3 local = rb_dir_to_local(&b, aim - b.pos);
    float ang = atan2f(local.x, -local.z);
    bool behind = local.z > 0 && fabsf(ang) > 2.0f;
    float tSpeed = maxSpeed;
    if (fabsf(ang) > 0.8f) tSpeed = minf(tSpeed, 12.0f);
    v.inSteer = clampf(ang * 2.0f, -1, 1);
    float err = tSpeed - speed;
    v.inThrottle = clampf(err * 0.4f, 0, 1);
    v.inBrake = clampf(-err * 0.3f, 0, 1);
    v.inHandbrake = fabsf(ang) > 1.2f && speed > 12.0f ? 1.0f : 0.0f;
    if (behind && dist < 12.0f) { v.inThrottle = 0; v.inBrake = 0.7f; v.inSteer = -v.inSteer; }
    if (fabsf(speed) < 1.0f && v.inThrottle > 0.5f) v.aiStuck += 1.0f / 60.0f; else v.aiStuck = maxf(0.0f, v.aiStuck - 0.02f);
    if (v.aiStuck > 2.0f) { v.aiReverse = 1.2f; v.aiStuck = 0; }
    if (v.aiReverse > 0) { v.aiReverse -= 1.0f / 60.0f; v.inThrottle = 0; v.inBrake = 0.9f; v.inSteer = -v.inSteer; }
}

// ---------------------------------------------------------------------
//  Traffic spawning
// ---------------------------------------------------------------------
static int traffic_vehicle_type(int district) {
    float r = rng_f(&g_aiRng);
    if (district == DIST_DOWNTOWN && r < 0.22f) return VT_TAXI;
    if (district == DIST_INDUSTRIAL && r < 0.35f) return rng_chance(&g_aiRng, 0.5f) ? VT_VAN : VT_PICKUP;
    r = rng_f(&g_aiRng);
    if (r < 0.30f) return VT_SEDAN;
    if (r < 0.50f) return VT_COMPACT;
    if (r < 0.64f) return VT_SUV;
    if (r < 0.72f) return VT_TAXI;
    if (r < 0.80f) return VT_PICKUP;
    if (r < 0.86f) return VT_VAN;
    if (r < 0.90f) return VT_MUSCLE;
    if (r < 0.94f) return VT_CONVERT;
    if (r < 0.97f) return VT_BIKE;
    if (r < 0.985f) return VT_SUPER;
    return VT_SPORTS;
}

static bool spot_free(v3 p, float r) {
    for (int i = 0; i < MAX_VEHICLES; i++)
        if (g_veh[i].active && dist2(g_veh[i].rb.pos, p) < r * r) return false;
    return true;
}

static bool point_visible_to_camera(v3 p, v3 camPos, v3 camFwd) {
    v3 d = p - camPos;
    float l = len(d);
    if (l < 1e-3f) return true;
    return dot(d / l, camFwd) > 0.45f && l < 420.0f;
}

static int traffic_spawn_one(v3 center, v3 camPos, v3 camFwd, int type = -1, int mode = AI_TRAFFIC) {
    for (int tries = 0; tries < 40; tries++) {
        int ei = rng_int(&g_aiRng, W.edges.count);
        const RoadEdge& e = W.edges[ei];
        if (!edge_drivable(e)) continue;
        float s = rng_range(&g_aiRng, 0, e.length);
        int dir = rng_chance(&g_aiRng, 0.5f) ? 1 : -1;
        v3 tg;
        v3 p = edge_point(e, s, dir, &tg);
        float dd = dist_xz(p, center);
        if (dd < 140.0f || dd > 340.0f) continue;
        if (point_visible_to_camera(p, camPos, camFwd) && dd < 260.0f) continue;
        int lane = e.lanes > 1 ? rng_int(&g_aiRng, e.lanes) : 0;
        v3 sp = p + V3(-tg.z, 0, tg.x) * lane_offset(e, lane);
        if (!spot_free(sp, 14.0f)) continue;
        float trimA = node_trim(W.nodes[edge_start_node(e, dir)]), trimB = node_trim(W.nodes[edge_end_node(e, dir)]);
        if (s < trimA + 2 || s > e.length - trimB - 2) continue;
        int t = type >= 0 ? type : traffic_vehicle_type(e.district);
        float yaw = atan2f(-tg.x, -tg.z);
        sp.y = terrain_height(sp.x, sp.z);
        int vi = vehicle_spawn(t, sp + V3(0, 0.15f, 0), yaw);
        if (vi < 0) return -1;
        Vehicle& v = g_veh[vi];
        v.ai = mode;
        v.driver = 1;
        v.rb.vel = tg * (e.speed * 0.7f);
        ai_place_on_edge(v, ei, dir, s, lane);
        v.spawnTime = g_gameClock;
        return vi;
    }
    return -1;
}

// a city bus somewhere on a street with stops, out of sight
static int bus_spawn_one(v3 center, v3 camPos, v3 camFwd) {
    if (W.busStops.count == 0) return -1;
    for (int tries = 0; tries < 30; tries++) {
        const BusStop& bs = W.busStops[rng_int(&g_aiRng, W.busStops.count)];
        const RoadEdge& e = W.edges[bs.edge];
        int dir = bs.side > 0 ? 1 : -1;
        float s = rng_range(&g_aiRng, 0, e.length);
        v3 tg;
        v3 p = edge_point(e, s, dir, &tg);
        float dd = dist_xz(p, center);
        if (dd < 150.0f || dd > 330.0f) continue;
        if (point_visible_to_camera(p, camPos, camFwd) && dd < 260.0f) continue;
        float trimA = node_trim(W.nodes[edge_start_node(e, dir)]), trimB = node_trim(W.nodes[edge_end_node(e, dir)]);
        if (s < trimA + 7 || s > e.length - trimB - 7) continue;
        int lane = maxi(e.lanes - 1, 0);
        v3 sp = p + V3(-tg.z, 0, tg.x) * lane_offset(e, lane);
        if (!spot_free(sp, 18.0f)) continue;
        sp.y = terrain_height(sp.x, sp.z);
        int vi = vehicle_spawn(VT_BUS, sp + V3(0, 0.15f, 0), atan2f(-tg.x, -tg.z));
        if (vi < 0) return -1;
        Vehicle& v = g_veh[vi];
        v.ai = AI_TRAFFIC;
        v.driver = 1;
        v.rb.vel = tg * (e.speed * 0.5f);
        ai_place_on_edge(v, bs.edge, dir, s, lane);
        v.spawnTime = g_gameClock;
        return vi;
    }
    return -1;
}

// ---------------------------------------------------------------------
//  Wanted level
// ---------------------------------------------------------------------
struct Wanted {
    int stars;
    float heat;          // accumulates crimes
    float lostTimer;     // time without being seen
    float spawnTimer;
    float shootTimer;
    float arrestTimer;
    int heli;            // police helicopter vehicle index
    v3 lastSeen;
    float flash;
};
static Wanted g_wanted;

static void wanted_add(int stars) {
    int ns = mini(5, maxi(g_wanted.stars, 0) + stars);
    if (ns > g_wanted.stars) g_wanted.flash = 3.0f;
    g_wanted.stars = ns;
    g_wanted.lostTimer = 0;
}

static bool cop_nearby(v3 p, float r) {
    for (int i = 0; i < MAX_VEHICLES; i++)
        if (g_veh[i].active && (g_veh[i].type == VT_POLICE || g_veh[i].ai == AI_POLICE_HELI) && dist2(g_veh[i].rb.pos, p) < r * r) return true;
    for (int i = 0; i < MAX_PEDS; i++)
        if (g_peds[i].active && g_peds[i].cop && dist2(g_peds[i].ch.pos, p) < r * r) return true;
    return false;
}

static int count_police() {
    int n = 0;
    for (int i = 0; i < MAX_VEHICLES; i++)
        if (g_veh[i].active && g_veh[i].ai == AI_POLICE) n++;
    return n;
}
