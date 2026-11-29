// =====================================================================
//  NEON PALMS - world_sim.cpp
//  Living world: spawning/despawning traffic, parked vehicles and
//  pedestrians around the player, police response to the wanted level,
//  weather and time of day, and feeding the audio engine.
// =====================================================================

static float g_popTimer;
static bool g_spawnedStatic[512];
static int g_trafficTarget = 26;
static int g_pedTarget = 55;

static void wanted_crime(int stars, v3 where, float witnessRadius) {
    if (stars <= 0 || !G.settings.police || G.noPolice) return;
    bool seen = witnessRadius >= 999.0f || cop_nearby(where, witnessRadius) || rng_chance(&g_gameRng, 0.35f);
    if (!seen) return;
    wanted_add(stars);
    g_wanted.lastSeen = where;
}

static void on_vehicle_hit_vehicle(int a, int b, float dv) {
    int pv = G.player.vehicle;
    if (pv < 0 || dv < 3.0f) return;
    int other = a == pv ? b : (b == pv ? a : -1);
    if (other < 0) return;
    Vehicle& o = g_veh[other];
    if (o.type == VT_POLICE && o.ai == AI_POLICE) {
        if (g_wanted.stars == 0) wanted_crime(1, o.rb.pos, 1000.0f);
    } else if (o.type == VT_POLICE && g_wanted.stars == 0) {
        wanted_crime(1, o.rb.pos, 1000.0f);
    }
    if (o.ai == AI_TRAFFIC && dv > 6.0f) o.ai = AI_PANIC;
}

// ---------------------------------------------------------------------
//  Static spawns (parked cars, airport aircraft, boats, helipads)
// ---------------------------------------------------------------------
static int g_spawnVeh[512];

static int spawn_kind_vehicle(int kind) {
    switch (kind) {
        case SPAWN_HELIPAD: case SPAWN_HELI_AIRPORT: return VT_HELI;
        case SPAWN_PLANE: return VT_PLANE;
        case SPAWN_JET: return VT_JET;
        case SPAWN_BOAT: return VT_BOAT;
        case SPAWN_SPORTS: return VT_SPORTS;
        case SPAWN_POLICE: return VT_POLICE;
        case SPAWN_BEACH_CAR: return VT_SPORTS;
        default: {
            float r = rng_f(&g_gameRng);
            return r < 0.3f ? VT_SEDAN : r < 0.55f ? VT_COMPACT : r < 0.7f ? VT_SUV : r < 0.8f ? VT_PICKUP : r < 0.9f ? VT_VAN : VT_SPORTS;
        }
    }
}

static void manage_static_spawns(v3 center) {
    int total = mini(W.spawns.count + W.helipads.count, 512);
    for (int i = 0; i < total; i++) {
        v3 p;
        float yaw;
        int kind;
        if (i < W.spawns.count) { p = W.spawns[i].p; yaw = W.spawns[i].yaw; kind = W.spawns[i].kind; }
        else {
            const Helipad& h = W.helipads[i - W.spawns.count];
            if ((i - W.spawns.count) % 3 != 0) continue;  // a helicopter on every third helipad
            p = h.p; yaw = 0.3f * i; kind = SPAWN_HELIPAD;
        }
        float d = dist_xz(p, center);
        bool important = kind != SPAWN_PARKED_CAR;
        float range = important ? 700.0f : 260.0f;
        int vi = g_spawnVeh[i] - 1;
        if (vi >= 0 && (!g_veh[vi].active || g_veh[vi].spawnTime < -1e8f)) { g_spawnVeh[i] = 0; vi = -1; }
        if (vi < 0 && d < range && !g_spawnedStatic[i]) {
            int t = spawn_kind_vehicle(kind);
            v3 sp = p;
            if (kind == SPAWN_BOAT) sp.y = 0.0f;
            int nv = vehicle_spawn(t, sp + V3(0, 0.05f, 0), yaw);
            if (nv >= 0) {
                Vehicle& v = g_veh[nv];
                v.ai = AI_PARKED;
                v.sleeping = kind != SPAWN_BOAT;
                v.inHandbrake = 1;
                v.spawnTime = (float)i;
                if (kind == SPAWN_BOAT) v.rb.pos.y = 0.5f;
                g_spawnVeh[i] = nv + 1;
                g_spawnedStatic[i] = true;
            }
        } else if (vi >= 0 && d > range + 120.0f && g_veh[vi].driver < 0 && i != -1) {
            // despawn far parked vehicles (unless the player used them recently)
            if (vi != G.player.vehicle && !g_veh[vi].persistent) {
                vehicle_remove(vi);
                g_spawnVeh[i] = 0;
                g_spawnedStatic[i] = false;
            }
        } else if (vi < 0 && d > range + 150.0f) {
            g_spawnedStatic[i] = false;
        }
    }
}

// ---------------------------------------------------------------------
//  Traffic + police + peds
// ---------------------------------------------------------------------
static v3 g_camFwdFlat;

static void spawn_police_unit(v3 center) {
    int vi = traffic_spawn_one(center, G.cam.pos, g_camFwdFlat, VT_POLICE, AI_POLICE);
    if (vi >= 0) {
        g_veh[vi].siren = true;
        g_veh[vi].persistent = false;
    }
}

static void police_heli_update(float dt) {
    Wanted& w = g_wanted;
    v3 pp = G.player.vehicle >= 0 ? g_veh[G.player.vehicle].rb.pos : G.player.ch.pos;
    if (w.stars >= 3) {
        if (w.heli < 0 || !g_veh[w.heli].active || g_veh[w.heli].ai != AI_POLICE_HELI) {
            v3 sp = pp + V3(rng_range(&g_aiRng, -300, 300), 0, rng_range(&g_aiRng, -300, 300));
            sp.y = maxf(terrain_height(sp.x, sp.z), 0.0f) + 90.0f;
            int vi = vehicle_spawn(VT_HELI, sp, 0, 0x1C2A4A);
            if (vi >= 0) {
                g_veh[vi].ai = AI_POLICE_HELI;
                g_veh[vi].driver = 1;
                g_veh[vi].rotor = 1;
                w.heli = vi;
            }
        }
    }
    if (w.heli >= 0 && g_veh[w.heli].active && g_veh[w.heli].ai == AI_POLICE_HELI) {
        Vehicle& h = g_veh[w.heli];
        if (w.stars < 3 && dist_xz(h.rb.pos, pp) > 400) { vehicle_remove(w.heli); w.heli = -1; return; }
        if (h.wrecked) return;
        // hover above and behind the player
        float ground = maxf(terrain_height(pp.x, pp.z), 0.0f);
        v3 goal = pp + V3(sinf(g_gameClock * 0.2f) * 35.0f, 0, cosf(g_gameClock * 0.2f) * 35.0f);
        if (w.stars < 3) goal = pp + V3(500, 0, 500);
        goal.y = maxf(ground + 55.0f, pp.y + 40.0f);
        v3 d = goal - h.rb.pos;
        v3 desiredVel = d * 0.25f;
        float dl = len(desiredVel);
        if (dl > 40) desiredVel = desiredVel * (40 / dl);
        v3 dv = desiredVel - h.rb.vel;
        v3 local = rb_dir_to_local(&h.rb, dv);
        h.inPitch = clampf(-local.z * 0.08f, -1, 1);
        h.inRoll = clampf(local.x * 0.08f, -1, 1);
        h.inLift = clampf(dv.y * 0.15f, -1, 1);
        v3 toP = flat(pp - h.rb.pos);
        float wantYaw = atan2f(-toP.x, -toP.z);
        float yaw = yaw_of(qforward(h.rb.rot));
        h.inYaw = clampf(-wrap_angle(wantYaw - yaw) * 1.5f, -1, 1);
        // spotlight
        if (g_sky.night > 0.3f) {
            v3 spot = pp;
            spot.y = world_ground(pp + V3(0, 2, 0), 2.0f) + 0.2f;
            sprite_add(spot, 9.0f, V4(1.0f, 1.0f, 0.9f, 0.35f * g_sky.night), 2);
            for (int k = 1; k < 8; k++) {
                v3 q = lerp(h.rb.pos, spot, k / 8.0f);
                sprite_add(q, 1.0f + k * 0.8f, V4(0.6f, 0.65f, 0.7f, 0.05f * g_sky.night), 2);
            }
        }
    }
    (void)dt;
}

static void population_update(float dt, v3 center) {
    g_popTimer -= dt;
    // ---- vehicles: AI driving ----
    v3 pp = center;
    v3 pvel = G.player.vehicle >= 0 ? g_veh[G.player.vehicle].rb.vel : G.player.ch.vel;
    g_playerPosForAI = G.player.vehicle >= 0 ? g_veh[G.player.vehicle].rb.pos : G.player.ch.pos;
    g_playerVehicleForAI = G.player.vehicle;
    for (int i = 0; i < MAX_VEHICLES; i++) {
        Vehicle& v = g_veh[i];
        if (!v.active || v.driver == 0) continue;
        if (v.wrecked) { v.inThrottle = 0; v.inBrake = 0.5f; v.siren = false; continue; }
        if (v.ai == AI_TRAFFIC || v.ai == AI_PANIC) {
            if (v.sleeping) { v.sleeping = false; }
            ai_drive_traffic(v, i, dt, false, pp);
        } else if (v.ai == AI_POLICE) {
            v.sleeping = false;
            float d = dist_xz(v.rb.pos, pp);
            bool chase = g_wanted.stars > 0;
            if (!chase) {
                v.siren = false;
                ai_drive_traffic(v, i, dt, false, pp);
            } else if (d < 70.0f || v.aiEdge < 0) {
                v.siren = true;
                ai_drive_direct(v, pp, pvel, 55.0f);
            } else {
                v.siren = true;
                ai_drive_traffic(v, i, dt, true, pp);
            }
        }
    }
    // ---- despawn far ambient vehicles ----
    int traffic = 0;
    for (int i = 0; i < MAX_VEHICLES; i++) {
        Vehicle& v = g_veh[i];
        if (!v.active || i == G.player.vehicle) continue;
        float d = dist_xz(v.rb.pos, pp);
        if (v.ai == AI_TRAFFIC || v.ai == AI_PANIC || v.ai == AI_POLICE || (v.ai == AI_NONE && v.driver < 0 && !v.persistent)) {
            bool vis = point_visible_to_camera(v.rb.pos, G.cam.pos, g_camFwdFlat);
            if (d > 480.0f || (d > 380.0f && !vis) || (v.wrecked && d > 150.0f && !vis) || v.rb.pos.y < -20.0f) {
                if (v.ai == AI_POLICE_HELI) continue;
                vehicle_remove(i);
                continue;
            }
            if (v.ai == AI_TRAFFIC || v.ai == AI_PANIC) traffic++;
        }
        if (v.persistent && v.driver < 0 && d > 900.0f) vehicle_remove(i);
    }
    // ---- spawn traffic ----
    if (g_popTimer <= 0) {
        g_popTimer = 0.25f;
        static const int trafficBy[3] = {14, 26, 38};
        int want = trafficBy[clampi(G.settings.traffic, 0, 2)];
        if (G.hours < 5.5f || G.hours > 23.0f) want = want * 2 / 3;
        if (traffic < want) traffic_spawn_one(pp, G.cam.pos, g_camFwdFlat);
        // police units for the wanted level
        int cops = count_police();
        int wantCops = g_wanted.stars == 0 ? 2 : mini(2 + g_wanted.stars * 2, 10);
        if (cops < wantCops && rng_chance(&g_aiRng, g_wanted.stars > 0 ? 0.8f : 0.1f)) spawn_police_unit(pp);
        manage_static_spawns(pp);
    }
    police_heli_update(dt);
}

static void peds_update(float dt, v3 center) {
    int count = 0;
    for (int i = 0; i < MAX_PEDS; i++) {
        Ped& p = g_peds[i];
        if (!p.active) continue;
        float d = dist_xz(p.ch.pos, center);
        bool vis = point_visible_to_camera(p.ch.pos, G.cam.pos, g_camFwdFlat);
        if (!p.keep && (d > 220.0f || (d > 160.0f && !vis))) { p.active = false; continue; }
        count++;
        if (ped_is_armed_mode(p)) { armed_ped_update(p, i, dt); continue; }
        ped_update(p, i, dt, G.player.ch.pos);
        // react to a fast vehicle heading at them
        if (p.mode != PED_FLEE && p.ch.state == CS_WALK) {
            for (int k = 0; k < MAX_VEHICLES; k++) {
                Vehicle& v = g_veh[k];
                if (!v.active || v.driver < 0) continue;
                v3 dlt = p.ch.pos - v.rb.pos;
                float dd = len(dlt);
                if (dd > 14.0f || dd < 0.1f) continue;
                float sp = len(v.rb.vel);
                if (sp > 6.0f && dot(v.rb.vel / sp, dlt / dd) > 0.8f) {
                    ped_flee_from(p, v.rb.pos, 3.0f);
                    // dive sideways
                    v3 side = norm(cross(V3(0, 1, 0), v.rb.vel));
                    if (dot(side, dlt) < 0) side = -side;
                    p.ch.vel += side * 4.0f;
                }
            }
        }
        // hit by vehicles
        if ((p.ch.state == CS_WALK || p.ch.state == CS_DANCE) && !p.dead) {
            for (int k = 0; k < MAX_VEHICLES; k++) {
                Vehicle& v = g_veh[k];
                if (!v.active) continue;
                if (dist2(v.rb.pos, p.ch.pos) > 64.0f) continue;
                const VehicleDef& vd = vdef(&v);
                for (int s = 0; s < vd.nSph; s++) {
                    v3 sc = rb_local_to_world(&v.rb, V3(vd.sph[s].x, vd.sph[s].y, vd.sph[s].z));
                    v3 cp = p.ch.pos + V3(0, 0.8f, 0);
                    v3 dd = cp - sc;
                    float l = len(dd);
                    float rs = vd.sph[s].w + 0.35f;
                    if (l >= rs) continue;
                    v3 vv = rb_point_vel(&v.rb, sc);
                    if (len(vv) > 3.0f) {
                        character_ragdoll(p.ch, vv * 1.1f + V3(0, 3.0f + len(vv) * 0.1f, 0));
                        audio_play_at(SND_PUNCH, cp, 0.9f);
                        v.rb.vel *= 0.97f;
                        float hitDmg = maxf(0.0f, len(vv) - 4.0f) * 7.0f;
                        if (hitDmg > 0 && !p.dead) {
                            p.ch.health -= hitDmg;
                            if (p.ch.health <= 0) {
                                p.dead = true;
                                if (k == G.player.vehicle) { G.st->pedsRunOver++; on_ped_killed(p, -1); }
                                else on_ped_killed(p, -2);
                            }
                        }
                        if (k == G.player.vehicle) wanted_crime(1, cp, 70.0f);
                    } else {
                        v3 hn = norm(V3(dd.x, 0, dd.z));
                        p.ch.pos += hn * (rs - l);
                    }
                    break;
                }
            }
        }
    }
    // spawn new peds near the player on sidewalks / beach
    static float spawnT = 0;
    spawnT -= dt;
    static const int pedsBy[3] = {30, 55, 85};
    int want = pedsBy[clampi(G.settings.peds, 0, 2)];
    if (G.hours < 6.0f || G.hours > 23.5f) want = want / 3;
    if (spawnT <= 0 && count < want && W.pedPoints.count > 0) {
        spawnT = 0.05f;
        for (int tries = 0; tries < 30; tries++) {
            int pi = rng_int(&g_pedRng, W.pedPoints.count);
            v3 sp = W.pedPoints[pi];
            float d = dist_xz(sp, center);
            if (d < 40.0f || d > 170.0f) continue;
            if (point_visible_to_camera(sp, G.cam.pos, g_camFwdFlat) && d < 90.0f) continue;
            int slot = ped_alloc();
            if (slot < 0) break;
            Ped& p = g_peds[slot];
            sp += V3(rng_range(&g_pedRng, -2, 2), 0, rng_range(&g_pedRng, -2, 2));
            sp.y = world_ground(sp + V3(0, 1, 0), 1.0f);
            character_init(p.ch, sp, rng_range(&g_pedRng, 0, TAU), random_look(&g_pedRng));
            p.speed = rng_range(&g_pedRng, 1.1f, 1.6f);
            p.mode = PED_WANDER;
            p.beach = terrain_height(sp.x, sp.z) < 4.0f && sp.x > 1280;
            if (p.beach && rng_chance(&g_pedRng, 0.4f)) {
                // beach goer: swimwear
                p.ch.look.top = TOP_SWIM;
                p.ch.look.bottom = BOT_SWIM;
                p.ch.look.shirt = PASTELS[rng_int(&g_pedRng, 10)];
                p.ch.look.pants = p.ch.look.female ? p.ch.look.shirt : PASTELS[rng_int(&g_pedRng, 10)];
                p.ch.look.shoeStyle = SHOE_SANDAL;
                if (rng_chance(&g_pedRng, 0.3f)) { p.ch.look.hat = HAT_SUN; p.ch.look.hatCol = 0xF2E6C8; }
                if (rng_chance(&g_pedRng, 0.5f)) p.ch.look.glasses = 1;
            }
            ped_pick_wander_target(p);
            break;
        }
    }
}

// ---------------------------------------------------------------------
//  Wanted level logic (arrest, cops shooting, losing the cops)
// ---------------------------------------------------------------------
static void wanted_update(float dt) {
    Wanted& w = g_wanted;
    if (w.flash > 0) w.flash -= dt;
    Player& p = G.player;
    v3 pp = p.vehicle >= 0 ? g_veh[p.vehicle].rb.pos : p.ch.pos;
    if (!G.settings.police) w.stars = 0;
    if (w.stars <= 0) { w.stars = 0; w.arrestTimer = 0; return; }
    if (w.stars > G.st->wantedMax) G.st->wantedMax = w.stars;
    G.st->wantedTime += dt;
    // seen by any cop?
    bool seen = false;
    float seeRange = 90.0f + w.stars * 25.0f;
    for (int i = 0; i < MAX_VEHICLES && !seen; i++) {
        Vehicle& v = g_veh[i];
        if (!v.active || v.wrecked || (v.ai != AI_POLICE && v.ai != AI_POLICE_HELI)) continue;
        float d = dist(v.rb.pos, pp);
        if (d > seeRange * (v.ai == AI_POLICE_HELI ? 2.0f : 1.0f)) continue;
        RayHit h;
        v3 dir = (pp - v.rb.pos) / maxf(d, 0.01f);
        if (!world_raycast(v.rb.pos + V3(0, 1.5f, 0), dir, d - 2.0f, &h, COLF_PROP | COLF_TREE)) seen = true;
    }
    if (seen) {
        w.lostTimer = 0;
        w.lastSeen = pp;
    } else {
        w.lostTimer += dt;
        float need = 8.0f + w.stars * 4.0f;
        if (w.lostTimer > need) {
            w.stars--;
            w.lostTimer = 0;
            if (w.stars == 0) {
                msg_sub("You lost the cops.", 3.0f);
                for (int i = 0; i < MAX_VEHICLES; i++)
                    if (g_veh[i].active && g_veh[i].ai == AI_POLICE) g_veh[i].siren = false;
            }
        }
    }
    // arrest: slow / stopped next to a cop car
    float speed = p.vehicle >= 0 ? len(g_veh[p.vehicle].rb.vel) : len_xz(p.ch.vel);
    bool copClose = false;
    for (int i = 0; i < MAX_VEHICLES; i++) {
        Vehicle& v = g_veh[i];
        if (!v.active || v.wrecked || v.ai != AI_POLICE) continue;
        if (dist(v.rb.pos, pp) < (p.vehicle >= 0 ? 7.0f : 6.0f) && len(v.rb.vel) < 6.0f) copClose = true;
    }
    if (copClose && speed < 2.0f && p.ch.state != CS_RAGDOLL) {
        w.arrestTimer += dt;
        if (w.arrestTimer > 1.0f) msg_help("Get moving or you'll be arrested!");
    } else w.arrestTimer = maxf(0.0f, w.arrestTimer - dt * 2.0f);
    // cops shoot at higher levels
    if (w.stars >= 3 && seen) {
        w.shootTimer -= dt;
        if (w.shootTimer <= 0) {
            w.shootTimer = rng_range(&g_aiRng, 0.6f, 1.6f) / (w.stars - 1);
            for (int i = 0; i < MAX_VEHICLES; i++) {
                Vehicle& v = g_veh[i];
                if (!v.active || v.wrecked || (v.ai != AI_POLICE && v.ai != AI_POLICE_HELI)) continue;
                float d = dist(v.rb.pos, pp);
                if (d > 60.0f && v.ai != AI_POLICE_HELI) continue;
                if (d > 130.0f) continue;
                v3 from = v.rb.pos + V3(0, 1.4f, 0);
                v3 dir = norm(pp + V3(0, 1, 0) - from + rng_unit(&g_aiRng) * (2.5f + d * 0.04f));
                audio_play_at(SND_GUNSHOT, from, 0.7f, 25.0f, 1.1f);
                // did it hit?
                bool hit = rng_chance(&g_aiRng, 0.25f + 0.05f * w.stars - d * 0.002f);
                if (hit && p.invuln <= 0) {
                    if (p.vehicle >= 0) vehicle_damage(g_veh[p.vehicle], 35.0f);
                    else { p.ch.health -= 7.0f; G.damageFlash = 0.4f; }
                }
                for (int k = 1; k < 5; k++) sprite_add(from + dir * (d * k / 5.0f), 0.07f, V4(3, 2.4f, 1.2f, 0.6f), 2);
                break;
            }
        }
    }
}

// ---------------------------------------------------------------------
//  Weather & time
// ---------------------------------------------------------------------
static void weather_set(int kind) {
    Weather& w = G.weather;
    w.kind = kind;
    switch (kind) {
        case 0: w.cloudTarget = 0.28f; w.rainTarget = 0; break;
        case 1: w.cloudTarget = 0.62f; w.rainTarget = 0; break;
        case 2: w.cloudTarget = 0.85f; w.rainTarget = 0.6f; break;
        case 3: w.cloudTarget = 0.95f; w.rainTarget = 1.0f; break;
    }
    w.timer = rng_range(&g_gameRng, 240, 480);
}

static void weather_update(float dt) {
    Weather& w = G.weather;
    w.timer -= dt;
    if (w.timer <= 0) {
        float r = rng_f(&g_gameRng);
        weather_set(r < 0.5f ? 0 : r < 0.78f ? 1 : r < 0.93f ? 2 : 3);
    }
    w.cloud = approach_exp(w.cloud, w.cloudTarget, 0.05f, dt);
    w.rain = approach_exp(w.rain, w.rainTarget * smoothstepf(0.6f, 0.85f, w.cloud), 0.15f, dt);
    w.wetness = approach_exp(w.wetness, w.rain > 0.1f ? 1.0f : 0.0f, w.rain > 0.1f ? 0.08f : 0.02f, dt);
    w.wind = 0.6f + w.cloud * 0.8f + w.rain * 0.8f;
    g_waveScale = 0.8f + w.cloud * 0.4f + w.rain * 0.9f;
    // lightning during storms
    w.lightning = maxf(0.0f, w.lightning - dt * 4.0f);
    if (w.kind == 3) {
        w.lightningTimer -= dt;
        if (w.lightningTimer <= 0) {
            w.lightningTimer = rng_range(&g_gameRng, 6, 18);
            w.lightning = 1.0f;
            audio_play_2d(SND_THUNDER, 0.9f, rng_range(&g_gameRng, -0.5f, 0.5f), rng_range(&g_gameRng, 0.8f, 1.1f));
        }
    }
}

// rain streaks around the camera
static void rain_render(v3 cam, float rain) {
    if (rain < 0.02f) return;
    int n = (int)(rain * 900);
    static Rng rr = rng_make(5);
    for (int i = 0; i < n; i++) {
        v3 p = cam + V3(rng_range(&rr, -25, 25), rng_range(&rr, -10, 20), rng_range(&rr, -25, 25));
        if (p.y < terrain_height(p.x, p.z)) continue;
        sprite_add(p, 0.05f, V4(0.7f, 0.75f, 0.85f, 0.35f), 3, 0, 18.0f);
    }
}

// ---------------------------------------------------------------------
//  Audio state
// ---------------------------------------------------------------------
static void audio_update(float dt) {
    if (!g_audioOk) return;
    v3 camPos = G.cam.pos;
    v3 fwd = norm(G.cam.target - G.cam.pos);
    g_listenerPos = camPos;
    g_listenerRight = norm(cross(fwd, V3(0, 1, 0)));
    // engine voices: player vehicle first, then nearest
    int order[MAX_VEHICLES];
    float dists[MAX_VEHICLES];
    int n = 0;
    for (int i = 0; i < MAX_VEHICLES; i++) {
        Vehicle& v = g_veh[i];
        if (!v.active || v.wrecked) continue;
        bool running = v.driver >= 0 || v.rotor > 0.05f;
        if (!running) continue;
        float d = dist(v.rb.pos, camPos);
        if (i == G.player.vehicle) d = -1;
        if (d > 250.0f) continue;
        order[n] = i;
        dists[n] = d;
        n++;
    }
    // partial sort
    for (int a = 0; a < n; a++)
        for (int b = a + 1; b < n; b++)
            if (dists[b] < dists[a]) {
                float t = dists[a]; dists[a] = dists[b]; dists[b] = t;
                int ti = order[a]; order[a] = order[b]; order[b] = ti;
            }
    float sirenVol = 0, sirenPan = 0, hornVol = 0, hornPan = 0;
    for (int e = 0; e < MAX_ENGINE_VOICES; e++) {
        EngineVoice& ev = g_as.eng[e];
        if (e >= n) { ev.vol = 0; continue; }
        Vehicle& v = g_veh[order[e]];
        const VehicleDef& d = vdef(&v);
        ev.active = 1;
        int kind = ENG_CAR;
        if (d.cls == VC_BOAT) kind = ENG_BOAT;
        else if (d.cls == VC_HELI) kind = ENG_HELI;
        else if (v.type == VT_JET) kind = ENG_JET;
        else if (d.cls == VC_PLANE) kind = ENG_PROP;
        else if (v.type == VT_SPORTS || v.type == VT_POLICE) kind = ENG_SPORTS;
        else if (v.type == VT_VAN || v.type == VT_PICKUP || v.type == VT_SUV) kind = ENG_BIG;
        if (ev.kind != kind) ev.kind = kind;
        float vol, pan;
        spatial(v.rb.pos, order[e] == G.player.vehicle ? 30.0f : 10.0f, &vol, &pan);
        float load = clampf(fabsf(v.inThrottle) + (d.cls == VC_HELI ? 0.5f + fabsf(v.inLift) * 0.3f : 0.0f) + (d.cls == VC_PLANE ? v.throttleLevel : 0.0f), 0.0f, 1.0f);
        float base = d.cls == VC_HELI ? 0.9f : (d.cls == VC_PLANE ? 0.8f : 0.55f);
        if (order[e] == G.player.vehicle) base *= 0.8f;
        ev.vol = vol * base * (0.6f + 0.4f * load) * (d.cls == VC_HELI || d.cls == VC_PLANE ? maxf(v.rotor, 0.1f) : 1.0f);
        ev.pan = order[e] == G.player.vehicle ? 0 : pan;
        ev.rpm = v.rpm;
        ev.load = load;
        // doppler
        v3 dir = norm(v.rb.pos - camPos);
        v3 lv = G.player.vehicle >= 0 ? g_veh[G.player.vehicle].rb.vel : G.player.ch.vel;
        float rel = dot(v.rb.vel - lv, dir);
        ev.pitch = clampf(343.0f / (343.0f + rel), 0.7f, 1.4f);
        if (order[e] == G.player.vehicle) ev.pitch = 1.0f;
        if (v.siren) {
            float sv = vol * 0.9f;
            if (sv > sirenVol) { sirenVol = sv; sirenPan = pan; }
        }
        if (v.inHorn) {
            float hv = vol;
            if (hv > hornVol) { hornVol = hv; hornPan = pan; }
        }
    }
    g_as.siren = sirenVol;
    g_as.sirenPan = sirenPan;
    g_as.hornVol = hornVol;
    g_as.hornPan = hornPan;
    // ambience
    float speed = G.player.vehicle >= 0 ? len(g_veh[G.player.vehicle].rb.vel) : len(G.player.ch.vel);
    float alt = camPos.y - maxf(terrain_height(camPos.x, camPos.z), 0.0f);
    g_as.wind = clampf(speed / 60.0f, 0.0f, 1.0f) * 0.5f + clampf(alt / 300.0f, 0.0f, 0.3f) + G.weather.wind * 0.05f;
    float sdf = land_sdf_at(camPos.x, camPos.z);
    g_as.waves = clampf(1.0f - fabsf(sdf) / 160.0f, 0.0f, 1.0f) * 0.5f * clampf(1.0f - alt / 120.0f, 0.0f, 1.0f);
    int dist_ = district_at(camPos.x, camPos.z);
    g_as.city = (dist_ == DIST_DOWNTOWN || dist_ == DIST_MIDTOWN) ? 0.12f * clampf(1.0f - alt / 150.0f, 0, 1) : 0.03f;
    g_as.rain = G.weather.rain;
    g_as.radioVol = (G.player.vehicle >= 0 && G.station < 3 && G.mode == GM_PLAY) ? 1.0f : 0.0f;
    if (G.mode == GM_TITLE) g_as.radioVol = 0.85f;
    g_as.station = G.station;
    g_as.master = G.settings.volume * ((G.settings.muteUnfocused && !g_in.focused) ? 0.0f : 1.0f);
    g_as.musicVol = G.settings.music;
    g_as.sfxVol = G.settings.sfx * ((G.mode == GM_PLAY || G.mode == GM_WASTED) ? 1.0f : 0.35f);
    g_as.ambVol = G.settings.ambience * ((G.mode == GM_PLAY || G.mode == GM_WASTED || G.mode == GM_TITLE) ? 1.0f : 0.35f);
    g_as.underwater = camPos.y < wave_height(camPos.x, camPos.z) - 0.2f ? 1.0f : 0.0f;
    g_as.slowmo = G.timeScale < 0.9f ? 1.0f : 0.0f;
    (void)dt;
}
