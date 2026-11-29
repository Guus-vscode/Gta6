// =====================================================================
//  NEON PALMS - player.cpp
//  Player controller (on foot, swimming, parachute), entering/exiting
//  vehicles, driving/flying controls, weapons and the camera.
// =====================================================================

static void wanted_crime(int stars, v3 where, float witnessRadius);
static void ped_damage(int idx, float dmg, v3 dir, int shooter, bool head);
static void player_damage(float dmg, v3 from);
static int g_blame;

static float camera_yaw_forward(v3* fwd, v3* right) {
    float y = G.cam.yaw;
    *fwd = V3(-sinf(y), 0, -cosf(y));
    *right = V3(cosf(y), 0, -sinf(y));
    return y;
}

static void player_spawn(v3 pos, float yaw) {
    Player& p = G.player;
    character_init(p.ch, pos, yaw, hero_look(G.hero));
    p.vehicle = -1;
    p.ch.health = 100;
    p.ch.weapon = p.weapon;
    p.invuln = 2.0f;
    G.cam.yaw = yaw;
    G.cam.pitch = -0.2f;
}

// --- vehicles ---------------------------------------------------------
static int nearest_enterable_vehicle(v3 p, float maxDist) {
    int best = -1;
    float bd = maxDist;
    for (int i = 0; i < MAX_VEHICLES; i++) {
        Vehicle& v = g_veh[i];
        if (!v.active || v.wrecked) continue;
        const VehicleDef& d = vdef(&v);
        v3 lp = rb_dir_to_local(&v.rb, p - v.rb.pos);
        float ext = d.cls == VC_PLANE ? 2.0f : 0.0f;
        float dx = maxf(fabsf(lp.x) - d.halfExt.x - ext, 0.0f), dz = maxf(fabsf(lp.z) - d.halfExt.z, 0.0f);
        float dy = fabsf(lp.y) - d.halfExt.y - 1.5f;
        if (dy > 0) continue;
        float dd = sqrtf(dx * dx + dz * dz);
        if (dd < bd) { bd = dd; best = i; }
    }
    return best;
}

static void player_enter_vehicle(int vi) {
    Player& p = G.player;
    Vehicle& v = g_veh[vi];
    if (!v.persistent) G.st->carsStolen++;
    if (v.driver > 0) {
        // carjack: throw the driver out
        int pi = ped_alloc();
        v3 door = rb_local_to_world(&v.rb, V3(-vdef(&v).halfExt.x - 0.8f, 0, -0.3f));
        door.y = world_ground(door + V3(0, 1, 0), 1.0f);
        if (pi >= 0) {
            Ped& pd = g_peds[pi];
            character_init(pd.ch, door, 0, random_look(&g_pedRng));
            pd.speed = 1.4f;
            character_ragdoll(pd.ch, rb_dir_to_world(&v.rb, V3(-3, 2, 0)));
            ped_flee_from(pd, p.ch.pos, 10.0f);
        }
        wanted_crime(v.type == VT_POLICE ? 2 : 1, v.rb.pos, v.type == VT_POLICE ? 1000.0f : 45.0f);
        msg_sub("Carjacked!", 2.0f);
    } else if (v.type == VT_POLICE) {
        wanted_crime(1, v.rb.pos, 60.0f);
    }
    v.driver = 0;
    v.ai = AI_NONE;
    v.sleeping = false;
    v.sleepTimer = 0;
    v.persistent = true;
    v.inHandbrake = 0;
    p.vehicle = vi;
    p.ch.state = CS_IN_VEHICLE;
    p.aiming = false;
    audio_play_at(SND_DOOR, v.rb.pos, 0.8f);
    const VehicleDef& d = vdef(&v);
    if (d.cls == VC_HELI) msg_sub("Helicopter: W/S tilt, A/D roll, Q/E turn, SHIFT up, CTRL down", 6.0f);
    else if (d.cls == VC_PLANE) msg_sub("Plane: SHIFT/CTRL throttle, W/S pitch, A/D roll, Q/E rudder. LMB fire", 7.0f);
    else if (d.cls == VC_BOAT) msg_sub("Boat: W/S throttle, A/D steer", 4.0f);
    else msg_sub(d.name, 2.0f);
    G.cam.autoTimer = 2.0f;
    G.stationTimer = 3.0f;
    if (!G.settings.radioAuto) G.station = 3;
}

static void player_exit_vehicle(bool force = false) {
    Player& p = G.player;
    if (p.vehicle < 0) return;
    Vehicle& v = g_veh[p.vehicle];
    const VehicleDef& d = vdef(&v);
    float speed = len(v.rb.vel);
    v3 side = rb_local_to_world(&v.rb, V3(-d.halfExt.x - (d.cls == VC_PLANE ? 0.5f : 0.9f), 0.2f, d.cls == VC_PLANE ? 0.8f : -0.3f));
    float g = world_ground(side + V3(0, 1.5f, 0), 1.5f);
    p.ch.state = CS_WALK;
    p.ch.pos = side;
    p.ch.vel = v.rb.vel;
    p.ch.yaw = yaw_of(qforward(v.rb.rot));
    float agl = side.y - g;
    if (agl > 3.0f) {
        // jumping out of something in the air
        p.ch.state = CS_AIR;
        p.ch.pos = side + V3(0, -0.5f, 0);
        p.ch.fallStartY = p.ch.pos.y;
        msg_sub("Press SPACE to open your parachute", 4.0f);
    } else if (d.cls == VC_CAR && speed > 11.0f && !force) {
        character_ragdoll(p.ch, v.rb.vel * 0.65f + V3(0, 2, 0));
        p.ch.health -= minf(speed * 0.8f, 40.0f);
        p.bailed = true;
    } else {
        p.ch.pos.y = maxf(g, side.y - 0.5f);
        if (p.ch.pos.y < g) p.ch.pos.y = g;
        p.ch.vel = V3(0, 0, 0);
    }
    v.driver = -1;
    v.inThrottle = v.inBrake = v.inSteer = v.inPitch = v.inRoll = v.inYaw = v.inLift = 0;
    v.inHandbrake = d.cls == VC_CAR ? 1.0f : 0.0f;
    v.siren = v.siren && v.type == VT_POLICE;
    p.vehicle = -1;
    audio_play_at(SND_DOOR, v.rb.pos, 0.7f);
}

static void player_vehicle_controls(float dt) {
    Player& p = G.player;
    Vehicle& v = g_veh[p.vehicle];
    const VehicleDef& d = vdef(&v);
    float lx = g_in.pad ? deadzone(g_in.lx) : 0, ly = g_in.pad ? deadzone(g_in.ly) : 0;
    float rt = g_in.pad ? g_in.rt : 0, lt = g_in.pad ? g_in.lt : 0;
    if (d.cls == VC_CAR || d.cls == VC_BOAT) {
        v.inThrottle = maxf(key(KEY_W) || key(KEY_UP) ? 1.0f : 0.0f, rt);
        v.inBrake = maxf(key(KEY_S) || key(KEY_DOWN) ? 1.0f : 0.0f, lt);
        float st = (key(KEY_D) || key(KEY_RIGHT) ? 1.0f : 0.0f) - (key(KEY_A) || key(KEY_LEFT) ? 1.0f : 0.0f);
        if (g_in.pad && fabsf(lx) > fabsf(st)) st = lx;
        v.inSteer = st;
        v.inHandbrake = (key(KEY_SPACE) || padd(PAD_RB) || padd(PAD_X)) ? 1.0f : 0.0f;
        v.inHorn = key(KEY_H) || padd(PAD_LS);
        if ((keyp(KEY_G) || padp(PAD_DOWN)) && v.type == VT_POLICE) v.siren = !v.siren;
        // flip back on wheels
        if (vehicle_upside_down(v) && len(v.rb.vel) < 2.0f && d.cls == VC_CAR) {
            msg_help("Press R to flip the vehicle");
            if (keyp(KEY_R) || padp(PAD_B)) vehicle_flip_upright(v);
        }
    } else if (d.cls == VC_HELI) {
        v.inPitch = in_axis(KEY_S, KEY_W, ly) * (G.settings.invertFlight ? -1.0f : 1.0f);
        v.inRoll = in_axis(KEY_A, KEY_D, lx);
        v.inYaw = in_axis(KEY_Q, KEY_E, (padd(PAD_RB) ? 1.0f : 0.0f) - (padd(PAD_LB) ? 1.0f : 0.0f));
        float up = (key(KEY_LSHIFT) || key(KEY_SPACE) ? 1.0f : 0.0f) - (key(KEY_LCTRL) || key(KEY_C) ? 1.0f : 0.0f);
        if (g_in.pad && fabsf(rt - lt) > fabsf(up)) up = rt - lt;
        v.inLift = up;
    } else if (d.cls == VC_PLANE) {
        v.inPitch = in_axis(KEY_S, KEY_W, ly) * (G.settings.invertFlight ? -1.0f : 1.0f);
        v.inRoll = in_axis(KEY_A, KEY_D, lx);
        v.inYaw = in_axis(KEY_Q, KEY_E, (padd(PAD_RB) ? 1.0f : 0.0f) - (padd(PAD_LB) ? 1.0f : 0.0f));
        float up = (key(KEY_LSHIFT) ? 1.0f : 0.0f) - (key(KEY_LCTRL) ? 1.0f : 0.0f);
        if (g_in.pad && fabsf(rt - lt) > fabsf(up)) up = rt - lt;
        v.inLift = up;
        v.inBrake = key(KEY_SPACE) || padd(PAD_X) ? 1.0f : 0.0f;
        if (v.groundedWheels > 0 && v.throttleLevel < 0.05f && key(KEY_S)) v.inBrake = 1.0f;
    }
    (void)dt;
}

// --- weapons -----------------------------------------------------------
struct Projectile { bool active; v3 p, v; float life; int owner; int kind; };
#define MAX_PROJ 64
static Projectile g_proj[MAX_PROJ];

static void fire_rocket(v3 p, v3 dir, v3 baseVel, int owner) {
    for (int i = 0; i < MAX_PROJ; i++) {
        if (g_proj[i].active) continue;
        g_proj[i].active = true;
        g_proj[i].p = p;
        g_proj[i].v = baseVel + dir * 160.0f;
        g_proj[i].life = 6.0f;
        g_proj[i].owner = owner;
        g_proj[i].kind = 0;
        audio_play_at(SND_WHOOSH, p, 0.9f, 20.0f, 0.8f);
        return;
    }
}

static void explosion_at(v3 p, float radius, float power) {
    spawn_explosion(p, radius / 8.0f);
    audio_play_at(SND_EXPLOSION, p, 1.0f, 45.0f, 1.0f);
    G.cam.shake = maxf(G.cam.shake, clampf(40.0f / (dist(p, G.cam.pos) + 5.0f), 0.0f, 1.5f));
    for (int i = 0; i < MAX_VEHICLES; i++) {
        Vehicle& o = g_veh[i];
        if (!o.active) continue;
        v3 d = o.rb.pos - p;
        float dd = len(d);
        if (dd > radius) continue;
        o.sleeping = false;
        if (g_blame == -1) o.playerHitT = G.time + 0.001f;
        float f = (radius - dd) / radius;
        o.rb.vel += norm(d + V3(0, 1.5f, 0)) * f * power;
        o.rb.angVel += rng_unit(&g_prng) * f * 2.0f;
        vehicle_damage(o, f * 900.0f);
    }
    for (int i = 0; i < MAX_PEDS; i++) {
        Ped& pd = g_peds[i];
        if (!pd.active || pd.ch.state == CS_IN_VEHICLE) continue;
        v3 d = pd.ch.pos - p;
        float dd = len(d);
        if (dd < radius) {
            float dmg = (radius - dd) / radius * 160.0f;
            ped_damage(i, dmg, norm(d + V3(0, 1.0f, 0)), g_blame, false);
            if (!pd.dead || pd.ch.state != CS_RAGDOLL) character_ragdoll(pd.ch, norm(d + V3(0, 1.0f, 0)) * (radius - dd) * 1.5f);
        }
        else if (dd < radius * 5) ped_flee_from(pd, p, 10.0f);
    }
    for (int i = 0; i < W.props.count; i++)
        if (W.props[i].state == 0 && dist2(W.props[i].p, p) < radius * radius * 0.5f) prop_knock(i, W.props[i].p - p);
    Player& pl = G.player;
    if (pl.vehicle < 0 && pl.invuln <= 0) {
        v3 d = pl.ch.pos - p;
        float dd = len(d);
        if (dd < radius) {
            player_damage((radius - dd) / radius * 90.0f, p);
            character_ragdoll(pl.ch, norm(d + V3(0, 1.5f, 0)) * (radius - dd) * 1.3f);
        }
    }
    if (g_blame == -1) wanted_crime(1, p, 120.0f);
    g_blame = -2;
}

static void projectiles_update(float dt) {
    for (int i = 0; i < MAX_PROJ; i++) {
        Projectile& pr = g_proj[i];
        if (!pr.active) continue;
        pr.life -= dt;
        if (pr.kind == 1) {
            // grenade: bounce around, explode when the fuse runs out
            pr.v.y -= GRAVITY * dt;
            v3 np = pr.p + pr.v * dt;
            RayHit h;
            v3 d = np - pr.p;
            float L = len(d);
            if (L > 1e-4f && world_raycast(pr.p, d / L, L + 0.06f, &h, COLF_PROP)) {
                np = h.p + h.n * 0.07f;
                pr.v = (pr.v - h.n * (2.0f * dot(pr.v, h.n))) * 0.4f;
                if (len(pr.v) > 2.0f) audio_play_at(SND_BOUNCE, np, 0.6f, 10.0f);
            }
            float g = world_ground(np + V3(0, 0.5f, 0), 0.5f);
            if (np.y < g + 0.06f) {
                np.y = g + 0.06f;
                if (pr.v.y < -2.0f) audio_play_at(SND_BOUNCE, np, 0.6f, 10.0f);
                pr.v.y = fabsf(pr.v.y) * 0.35f;
                pr.v.x *= 0.7f; pr.v.z *= 0.7f;
            }
            pr.p = np;
            if (pr.life <= 0) {
                pr.active = false;
                g_blame = pr.owner;
                explosion_at(pr.p, 8.0f, 12.0f);
                continue;
            }
            dyn_add(MESH_WEAP0 + WP_GRENADE, inst_make(pr.p, qaxis(norm(V3(1, 0.3f, 0.2f)), pr.life * 9.0f), V3(1.3f, 1.3f, 1.3f), V4(1, 1, 1, 1), V4(0, 0, 0, 0)));
            if (fmodf(pr.life, 0.5f) < 0.08f) sprite_add(pr.p + V3(0, 0.1f, 0), 0.25f, V4(3, 0.3f, 0.2f, 1), 2);
            continue;
        }
        v3 np = pr.p + pr.v * dt;
        pr.v.y -= 2.0f * dt;
        // smoke trail
        if (rng_chance(&g_prng, 0.9f)) spawn_smoke(pr.p, V3(0, 0.5f, 0), 0.5f, 1.5f, V3(0.8f, 0.8f, 0.8f), 0.5f);
        RayHit hit;
        v3 d = np - pr.p;
        float L = len(d);
        bool boom = false;
        v3 bp = np;
        if (L > 0 && world_raycast(pr.p, d / L, L, &hit, COLF_PROP)) { boom = true; bp = hit.p; }
        if (np.y < wave_height(np.x, np.z) && terrain_height(np.x, np.z) < 0) { boom = true; bp = np; spawn_spray(np, V3(0, 12, 0), 2.0f, 1.5f); }
        for (int k = 0; k < MAX_VEHICLES && !boom; k++) {
            if (!g_veh[k].active || k == pr.owner) continue;
            if (dist2(g_veh[k].rb.pos, np) < sqr(len(vdef(&g_veh[k]).halfExt) * 0.8f)) { boom = true; bp = np; }
        }
        if (boom || pr.life <= 0) {
            pr.active = false;
            if (g_blame == -2) g_blame = pr.owner >= 0 && pr.owner == G.player.vehicle ? -1 : -2;
            explosion_at(bp, 9.0f, 14.0f);
            continue;
        }
        pr.p = np;
        sprite_add(pr.p, 0.9f, V4(3.0f, 1.6f, 0.6f, 1.0f), 2);
    }
}

// --- on foot ------------------------------------------------------------
static void player_hit_by_vehicles(float dt) {
    Player& p = G.player;
    Character& c = p.ch;
    for (int i = 0; i < MAX_VEHICLES; i++) {
        Vehicle& v = g_veh[i];
        if (!v.active) continue;
        if (dist2(v.rb.pos, c.pos) > 100.0f) continue;
        const VehicleDef& d = vdef(&v);
        for (int s = 0; s < d.nSph; s++) {
            v3 sc = rb_local_to_world(&v.rb, V3(d.sph[s].x, d.sph[s].y, d.sph[s].z));
            for (int k = 0; k < 2; k++) {
                v3 cp = c.pos + V3(0, k == 0 ? 0.5f : 1.3f, 0);
                v3 dd = cp - sc;
                float l = len(dd);
                float rs = d.sph[s].w + 0.35f;
                if (l >= rs || l < 1e-4f) continue;
                v3 n = dd / l;
                v3 vv = rb_point_vel(&v.rb, sc);
                float rel = dot(vv - c.vel, -n);
                if (rel > 4.5f && c.state != CS_RAGDOLL && p.invuln <= 0) {
                    character_ragdoll(c, vv * 1.05f + V3(0, 3.0f + rel * 0.15f, 0));
                    c.health -= minf(rel * 2.8f, 60.0f);
                    audio_play_at(SND_PUNCH, cp, 1.0f);
                    G.damageFlash = 0.5f;
                } else {
                    v3 hn = norm(V3(n.x, 0, n.z));
                    c.pos += hn * (rs - l);
                    // standing on top of a vehicle
                    if (n.y > 0.7f && k == 0) { c.pos.y = sc.y + d.sph[s].w; c.vel.y = maxf(c.vel.y, 0.0f); c.onGround = true; }
                }
            }
        }
    }
    (void)dt;
}

static void player_update_on_foot(float dt) {
    Player& p = G.player;
    Character& c = p.ch;
    if (c.state == CS_RAGDOLL) {
        if (character_ragdoll_step(c, dt)) {
            c.state = CS_WALK;
            c.vel = V3(0, 0, 0);
            p.bailed = false;
        }
        return;
    }
    v3 fwd, right;
    camera_yaw_forward(&fwd, &right);
    float mx = in_axis(KEY_A, KEY_D, g_in.pad ? deadzone(g_in.lx) : 0);
    float my = in_axis(KEY_S, KEY_W, g_in.pad ? deadzone(g_in.ly) : 0);
    v3 wish = fwd * my + right * mx;
    float wl = len(wish);
    if (wl > 1) wish = wish / wl;
    bool sprint = in_sprint();
    float ground = world_ground(c.pos + V3(0, 0.7f, 0), 0.7f);
    float ws = water_surface_at(c.pos.x, c.pos.z);
    // hysteresis: once swimming, stay afloat until the water gets shallow
    bool inWater = ws > ground + 1.0f && c.pos.y < (c.state == CS_SWIM ? ws + 0.4f : ws - 0.9f);
    if (inWater || c.state != CS_WALK) p.aiming = false;

    if (c.state == CS_PARACHUTE) {
        c.vel.y = approach_exp(c.vel.y, my < -0.5f ? -10.0f : -6.0f, 3.0f, dt);
        float turn = mx;
        c.yaw -= turn * 1.2f * dt;
        v3 f = V3(-sinf(c.yaw), 0, -cosf(c.yaw));
        float fs = 9.0f + maxf(my, 0.0f) * 5.0f - (my < -0.5f ? 5.0f : 0.0f);
        c.vel.x = approach_exp(c.vel.x, f.x * fs, 2.0f, dt);
        c.vel.z = approach_exp(c.vel.z, f.z * fs, 2.0f, dt);
        c.pos += c.vel * dt;
        if (c.pos.y <= ground + 0.05f || (ws > ground && c.pos.y < ws)) {
            c.state = inWater ? CS_SWIM : CS_WALK;
            c.vel = V3(0, 0, 0);
            if (c.pos.y < ground) c.pos.y = ground;
        }
        character_collide_static(c, 0.35f);
        c.stateTime += dt;
        return;
    }

    float speed = sprint ? 8.2f : 5.0f;
    if (p.aiming) speed = 3.0f;
    if (inWater || c.state == CS_SWIM) speed = sprint ? 4.0f : 2.8f;
    v3 target = wish * speed;
    float accel = c.onGround || c.state == CS_SWIM ? 14.0f : 2.5f;
    c.vel.x = approach_exp(c.vel.x, target.x, accel, dt);
    c.vel.z = approach_exp(c.vel.z, target.z, accel, dt);

    if (inWater) {
        if (c.state != CS_SWIM) {
            if (c.vel.y < -6) { spawn_spray(c.pos, V3(0, 6, 0), 1.2f, 1.0f); audio_play_at(SND_SPLASH, c.pos, 0.8f); }
            c.state = CS_SWIM;
        }
        c.vel.y = 0;
        c.pos.y = approach_exp(c.pos.y, ws - 0.78f, 6.0f, dt);
        c.onGround = false;
    } else {
        if (c.state == CS_SWIM) c.state = CS_WALK;
        if (c.onGround && in_jump()) {
            c.vel.y = 6.2f;
            c.onGround = false;
            c.state = CS_AIR;
            c.fallStartY = c.pos.y;
        }
        c.vel.y -= 19.0f * dt;
        if (c.vel.y < -55) c.vel.y = -55;
    }
    c.pos += c.vel * dt;
    // ground
    ground = world_ground(c.pos + V3(0, 0.6f, 0), 0.6f);
    if (c.state != CS_SWIM) {
        if (c.pos.y <= ground + 0.02f && c.vel.y <= 0.5f) {
            if (!c.onGround) {
                float impact = -c.vel.y;
                if (impact > 15.0f && p.invuln <= 0) {
                    c.health -= (impact - 15.0f) * 6.0f;
                    if (impact > 22.0f) character_ragdoll(c, V3(c.vel.x, 2, c.vel.z));
                    G.damageFlash = 0.6f;
                }
                if (impact > 3) audio_play_at(SND_STEP, c.pos, 0.8f);
            }
            c.pos.y = ground;
            c.vel.y = 0;
            c.onGround = true;
            if (c.state == CS_AIR) c.state = CS_WALK;
        } else if (c.onGround && c.pos.y - ground < 0.45f && c.vel.y <= 0) {
            c.pos.y = ground;  // stick to slopes / steps down
            c.vel.y = 0;
        } else {
            if (c.onGround) c.fallStartY = c.pos.y;
            c.onGround = false;
            if (c.state == CS_WALK) c.state = CS_AIR;
            // parachute when falling from height
            if (c.pos.y - ground > 18.0f && c.vel.y < -6.0f) {
                msg_help("Press SPACE to open your parachute");
                if (in_jump()) {
                    c.state = CS_PARACHUTE;
                    c.stateTime = 0;
                    audio_play_at(SND_WHOOSH, c.pos, 1.0f);
                }
            }
        }
    }
    character_collide_static(c, 0.35f);
    player_hit_by_vehicles(dt);
    // facing
    float hs = len_xz(c.vel);
    if (p.aiming) c.yaw = G.cam.yaw;
    else if (hs > 0.3f) c.yaw += wrap_angle(atan2f(-c.vel.x, -c.vel.z) - c.yaw) * saturate(dt * 12.0f);
    c.animSpeed = c.state == CS_SWIM ? 1.0f : hs / 2.6f;
    c.animPhase += (c.state == CS_SWIM ? 2.0f : hs * 1.25f + 0.0f) * dt * 2.6f;
    c.aim = approach_exp(c.aim, p.aiming ? 1.0f : 0.0f, 14.0f, dt);
    // footsteps
    static float stepPh = 0;
    if (c.onGround && hs > 1.0f) {
        float before = stepPh;
        stepPh += hs * dt * 0.62f;
        if (floorf(before) != floorf(stepPh)) audio_play_2d(SND_STEP, 0.25f, 0, rng_range(&g_prng, 0.85f, 1.15f));
    }
}

// --- camera ---------------------------------------------------------------
static void camera_update(float dt) {
    CameraState& cam = G.cam;
    Player& p = G.player;
    float sens = 0.0024f * G.settings.mouseSens * (p.aiming ? G.settings.aimSens : 1.0f);
    if (p.aiming && p.weapon == WP_SNIPER) sens *= 0.35f;
    float mdx = g_in.mdx, mdy = g_in.mdy * (G.settings.invertY ? -1.0f : 1.0f);
    float rx = g_in.pad ? deadzone(g_in.rx) : 0, ry = g_in.pad ? deadzone(g_in.ry) : 0;
    bool moved = fabsf(mdx) + fabsf(mdy) > 0.5f || fabsf(rx) + fabsf(ry) > 0.05f;
    cam.yaw -= mdx * sens + rx * 2.6f * dt;
    cam.pitch -= mdy * sens - ry * 1.8f * dt;
    cam.pitch = clampf(cam.pitch, -1.35f, 1.2f);
    if (keyp(KEY_V) || padp(PAD_RS)) cam.mode = (cam.mode + 1) % 3;
    cam.lookBack = (key(KEY_C) && p.vehicle >= 0 && vdef(&g_veh[p.vehicle]).cls == VC_CAR) ? 1.0f : 0.0f;
    v3 pivot;
    float dist, fovBoost = 0;
    v3 vel = V3(0, 0, 0);
    if (p.vehicle >= 0) {
        Vehicle& v = g_veh[p.vehicle];
        const VehicleDef& d = vdef(&v);
        float a = G.alpha;
        v3 vp = lerp(v.prevPos, v.rb.pos, a);
        quat vq = qnlerp(v.prevRot, v.rb.rot, a);
        vel = v.rb.vel;
        pivot = vp + V3(0, d.camHeight * 0.55f, 0);
        float speed = len(vel);
        dist = d.camDist * (cam.mode == 1 ? 1.6f : 1.0f) + speed * 0.04f;
        fovBoost = clampf((speed - 15.0f) * 0.35f, 0.0f, 16.0f);
        if (moved) cam.autoTimer = 0;
        else cam.autoTimer += dt;
        v3 f = qforward(vq);
        float vehYaw = atan2f(-f.x, -f.z);
        bool air = d.cls == VC_HELI || d.cls == VC_PLANE;
        // follow the direction of travel when moving backwards slowly? keep heading
        if (G.settings.autoCenter && cam.autoTimer > 1.0f && (speed > 3.0f || air)) {
            float rate = air ? 2.5f : 3.0f;
            cam.yaw += wrap_angle(vehYaw - cam.yaw) * saturate(dt * rate);
            float tp = d.cls == VC_PLANE ? asinf(clampf(f.y, -1, 1)) - 0.12f : -0.16f;
            if (d.cls == VC_HELI) tp = -0.22f;
            cam.pitch += (tp - cam.pitch) * saturate(dt * 2.5f);
        }
        if (cam.mode == 2) {
            // first person / cockpit
            v3 seat = vp + qrot(vq, V3(d.cls == VC_CAR ? -0.35f : 0.0f, d.seatY - d.comY + 0.25f, d.cls == VC_PLANE ? -1.0f : (d.cls == VC_HELI ? -1.2f : -0.1f)));
            quat look = vq * qaxis(V3(1, 0, 0), 0.0f);
            v3 lf = qforward(look);
            float yawOff = wrap_angle(cam.yaw - vehYaw);
            if (cam.autoTimer > 1.0f) yawOff = 0;
            v3 dir = qrot(vq * qyaw(yawOff) * qaxis(V3(1, 0, 0), cam.pitch * 0.5f + (d.cls == VC_CAR ? -0.05f : 0)), V3(0, 0, -1));
            (void)lf;
            cam.pos = seat;
            cam.target = seat + dir * 10.0f;
            cam.fov = G.settings.fov + fovBoost * 0.5f;
            return;
        }
    } else {
        Character& c = p.ch;
        pivot = c.pos + V3(0, c.state == CS_SWIM ? 0.9f : 1.55f, 0);
        if (c.state == CS_RAGDOLL) pivot = c.pos + V3(0, 1.0f, 0);
        static const float footDist[3] = {3.2f, 4.3f, 5.8f};
        dist = p.aiming ? 2.2f : (cam.mode == 1 ? 6.5f : footDist[clampi(G.settings.camDist, 0, 2)]);
        vel = c.vel;
        if (c.state == CS_PARACHUTE) dist = 9.0f;
        if (p.aiming) {
            v3 r = V3(cosf(cam.yaw), 0, -sinf(cam.yaw));
            pivot += r * 0.65f;
        }
    }
    // smooth the pivot a little (prevents jitter on bumps)
    if (len2(cam.smoothPivot) == 0 || dist2(cam.smoothPivot, pivot) > 400) cam.smoothPivot = pivot;
    cam.smoothPivot = approach_exp(cam.smoothPivot, pivot, 25.0f, dt);
    pivot = V3(pivot.x, cam.smoothPivot.y, pivot.z);
    float yaw = cam.yaw + cam.lookBack * PI;
    v3 dir = V3(-sinf(yaw) * cosf(cam.pitch), sinf(cam.pitch), -cosf(yaw) * cosf(cam.pitch));
    v3 want = pivot - dir * dist;
    // keep the camera out of geometry
    RayHit h;
    v3 toCam = want - pivot;
    float tl = len(toCam);
    if (tl > 0.01f && world_raycast(pivot, toCam / tl, tl + 0.3f, &h, COLF_PROP | COLF_TREE)) {
        want = pivot + toCam / tl * maxf(h.t - 0.35f, 0.4f);
    }
    float th = terrain_height(want.x, want.z);
    if (want.y < th + 0.4f) want.y = th + 0.4f;
    float wsurf = 0;
    (void)wsurf;
    cam.pos = want;
    cam.target = pivot + dir * 20.0f;
    // shake
    if (cam.shake > 0) {
        cam.pos += rng_unit(&g_prng) * cam.shake * 0.3f * G.settings.camShake;
        cam.shake = maxf(0.0f, cam.shake - dt * 2.5f);
    }
    float fovTarget = G.settings.fov + fovBoost - (p.aiming ? 18.0f : 0.0f);
    cam.fov = approach_exp(cam.fov == 0 ? fovTarget : cam.fov, fovTarget, 6.0f, dt);
}
