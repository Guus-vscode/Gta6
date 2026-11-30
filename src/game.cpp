// =====================================================================
//  NEON PALMS - game.cpp
//  Entry point and main loop: fixed-step simulation (120 Hz physics),
//  game modes (title, play, pause, map, phone), respawning, rendering.
// =====================================================================

struct Options {
    const char* shot;
    int frames;
    bool haveCam;
    v3 camPos;
    float camYaw, camPitch;
    float hours;
    int width, height;
    float cloud;
    const char* test;
    bool fullscreen;
    bool noAudio;
    int weather;
    const char* report;   // bot audit: write metrics here at exit
    bool haveArea;
    v3 area;              // --area x,z: place the player there
};

static Options g_opt;
static int g_deathCount;   // for the bot audit

// test switches: --flag BUS (or the environment variable NP_BUS); --flag CAT=3 gives a value
static const char* g_testFlags[8];
static int g_nTestFlags;
static const char* test_flag(const char* name) {
    for (int i = 0; i < g_nTestFlags; i++) {
        size_t n = strlen(name);
        if (!strncmp(g_testFlags[i], name, n) && (g_testFlags[i][n] == 0 || g_testFlags[i][n] == '='))
            return g_testFlags[i][n] == '=' ? g_testFlags[i] + n + 1 : "1";
    }
    char env[32];
    snprintf(env, sizeof(env), "NP_%s", name);
    return getenv(env);
}

static void parse_options(int argc, char** argv, Options* o) {
    memset(o, 0, sizeof(*o));
    o->hours = -1;
    o->width = 1600;
    o->height = 900;
    o->cloud = -1;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--shot") && i + 1 < argc) o->shot = argv[++i];
        else if (!strcmp(argv[i], "--frames") && i + 1 < argc) o->frames = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--time") && i + 1 < argc) o->hours = (float)atof(argv[++i]);
        else if (!strcmp(argv[i], "--cloud") && i + 1 < argc) o->cloud = (float)atof(argv[++i]);
        else if (!strcmp(argv[i], "--res") && i + 1 < argc) sscanf(argv[++i], "%dx%d", &o->width, &o->height);
        else if (!strcmp(argv[i], "--test") && i + 1 < argc) o->test = argv[++i];
        else if (!strcmp(argv[i], "--fullscreen")) o->fullscreen = true;
        else if (!strcmp(argv[i], "--noaudio")) o->noAudio = true;
        else if (!strcmp(argv[i], "--weather") && i + 1 < argc) o->weather = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--report") && i + 1 < argc) o->report = argv[++i];
        else if (!strcmp(argv[i], "--area") && i + 1 < argc) { sscanf(argv[++i], "%f,%f", &o->area.x, &o->area.z); o->haveArea = true; }
        else if (!strcmp(argv[i], "--flag") && i + 1 < argc) { if (g_nTestFlags < 8) g_testFlags[g_nTestFlags++] = argv[++i]; else ++i; }
        else if (!strcmp(argv[i], "--cam") && i + 1 < argc) {
            float yawDeg = 0, pitchDeg = 0;
            sscanf(argv[++i], "%f,%f,%f,%f,%f", &o->camPos.x, &o->camPos.y, &o->camPos.z, &yawDeg, &pitchDeg);
            o->camYaw = yawDeg * DEG2RAD;
            o->camPitch = pitchDeg * DEG2RAD;
            o->haveCam = true;
        }
    }
}

// ---------------------------------------------------------------------
//  Respawn
// ---------------------------------------------------------------------
static void player_respawn(bool arrested) {
    Player& p = G.player;
    if (p.vehicle >= 0) player_exit_vehicle(true);
    v3 spot = arrested ? V3(-120, 0, -230) : V3(-200, 0, 180);
    spot.y = world_ground(V3(spot.x, 300, spot.z), 0) + 0.1f;
    float yaw = p.ch.yaw;
    Look look = p.ch.look;
    player_spawn(spot, yaw);
    p.ch.look = look;
    if (arrested) {
        add_money(-300);
        // the police keep your guns
        player_weapons_reset();
        msg_sub("The police confiscated your weapons.", 4.0f);
        G.st->arrests++;
    } else {
        add_money(-200);
        // keep the guns, lose some ammo
        for (int w = 0; w < WP_COUNT; w++) p.ammo[w] = p.ammo[w] * 2 / 3;
        G.st->deaths++;
    }
    p.ch.armor = 0;
    p.ch.weapon = p.weapon;
    g_wanted.stars = 0;
    g_rs.race = -1;
    G.timeScale = 1.0f;
    for (int i = 0; i < MAX_VEHICLES; i++)
        if (g_veh[i].active && (g_veh[i].ai == AI_POLICE || g_veh[i].ai == AI_POLICE_HELI)) vehicle_remove(i);
    G.hours = fmodf(G.hours + 6.0f, 24.0f);
    sky_update(G.hours, 50, 0, SKY_H, 1.0f);
}

// ---------------------------------------------------------------------
//  Simulation step
// ---------------------------------------------------------------------
static void game_fixed_step(float dt) {
    g_waveTime = G.time;
    g_gameClock = G.time;
    vehicles_physics(dt);
    projectiles_update(dt);
}

static void update_district(v3 pp, float dt) {
    int d = district_at(pp.x, pp.z);
    if (d != G.lastDistrict) {
        G.lastDistrict = d;
        snprintf(G.districtName, sizeof(G.districtName), "%s", DISTRICT_NAMES[d]);
        G.districtTimer = 4.0f;
    }
    if (G.districtTimer > 0) G.districtTimer -= dt;
}

static void game_update(float dtReal) {
    Player& p = G.player;
    float dt = dtReal * G.timeScale;
    G.time += dt;
    // nights pass faster so the sunny part of the day dominates
    float nightBoost = (G.hours >= 21.0f || G.hours < 5.0f) ? 2.5f : 1.0f;
    G.hours = fmodf(G.hours + dt * G.daySpeed * nightBoost, 24.0f);
    G.bigMsg.time += dtReal;
    G.subMsg.time += dtReal;
    G.helpMsg.time += dtReal;
    if (G.stationTimer > 0) G.stationTimer -= dtReal;
    if (G.damageFlash > 0) G.damageFlash -= dtReal * 1.5f;
    if (p.invuln > 0) p.invuln -= dt;

    // ---- player input & controls ----
    if (G.mode == GM_PLAY) {
        if (in_enter()) {
            if (p.vehicle >= 0) player_exit_vehicle();
            else if (p.ch.state == CS_WALK || p.ch.state == CS_SWIM || p.ch.state == CS_AIR) {
                int vi = nearest_enterable_vehicle(p.ch.pos, 2.8f);
                if (vi >= 0) player_enter_vehicle(vi);
            }
        }
        if (keyp(KEY_R) && p.vehicle >= 0 && !(vehicle_upside_down(g_veh[p.vehicle]) && len(g_veh[p.vehicle].rb.vel) < 2)) {
            G.station = (G.station + 1) % 4;
            G.stationTimer = 3.0f;
        }
        if (padp(PAD_RIGHT) && p.vehicle >= 0) { G.station = (G.station + 1) % 4; G.stationTimer = 3.0f; }
        bool directTest = g_opt.test && strcmp(g_opt.test, "walk") != 0 && strcmp(g_opt.test, "para") != 0 && strcmp(g_opt.test, "swim") != 0 && strcmp(g_opt.test, "lineup") != 0 && strcmp(g_opt.test, "garage") != 0 && strcmp(g_opt.test, "mission1") != 0 && !(g_opt.test[0] == 'm' && g_opt.test[1] >= '3' && g_opt.test[1] <= '9' && !g_opt.test[2]);
        if (p.vehicle >= 0 && !directTest) player_vehicle_controls(dt);
        player_weapons(dt);
    }
    // ---- fixed step physics ----
    G.accumulator += dt;
    if (G.accumulator > 0.1f) G.accumulator = 0.1f;
    int steps = 0;
    while (G.accumulator >= PHYS_DT && steps < 12) {
        game_fixed_step(PHYS_DT);
        G.accumulator -= PHYS_DT;
        steps++;
    }
    G.alpha = G.accumulator / PHYS_DT;

    // ---- player (frame rate) ----
    if (p.vehicle >= 0) {
        Vehicle& v = g_veh[p.vehicle];
        if (!v.active) { p.vehicle = -1; p.ch.state = CS_WALK; }
        else {
            p.ch.pos = v.rb.pos;
            // crash damage to the player
            if (v.lastImpulse * v.rb.invMass > 12.0f && p.invuln <= 0) {
                p.ch.health -= (v.lastImpulse * v.rb.invMass - 12.0f) * 1.5f;
                G.damageFlash = 0.4f;
                G.cam.shake = maxf(G.cam.shake, 0.4f);
            }
            if (v.wrecked && v.burnTime > 0.5f && p.ch.health > 0) {
                p.ch.health -= dt * 25.0f;
                msg_help("Get out, the vehicle is on fire!  (F)");
            }
            if (v.submerged > 0.8f && vdef(&v).cls != VC_BOAT) { player_exit_vehicle(true); }
            if (vdef(&v).bike && p.vehicle >= 0 && (v.lastImpulse * v.rb.invMass > 5.5f || qup(v.rb.rot).y < 0.5f)) {
                v3 vel = v.rb.vel;
                player_exit_vehicle(true);
                character_ragdoll(p.ch, vel * 0.9f + V3(0, 3.5f, 0));
                p.ch.health -= minf(len(vel) * 1.2f, 35.0f);
                G.damageFlash = 0.5f;
            }
        }
    } else {
        player_update_on_foot(dt);
    }
    v3 pp = p.vehicle >= 0 ? g_veh[p.vehicle].rb.pos : p.ch.pos;

    // ---- world ----
    v3 cf = norm(G.cam.target - G.cam.pos);
    g_camFwdFlat = cf;
    population_update(dt, pp);
    cops_dismount(dt);
    peds_update(dt, pp);
    cops_arrest_check(dt);
    reports_update(dt);
    story_update(dtReal);
    shops_update(dtReal);
    gps_update(dtReal);
    crowd_update_courts(dt);
    crowd_separation(dt);
    crowd_dogs_update(dt);
    armed_cleanup(pp);
    pickups_update(dt, pp);
    wanted_update(dt);
    weather_update(dt);
    particles_update(dt);
    stunts_update(dtReal);
    races_update(dt, pp);
    taxi_update(dt, pp);
    update_district(pp, dtReal);

    // ---- death / arrest ----
    if (G.mode == GM_PLAY) {
        bool dead = p.ch.health <= 0;
        bool arrested = g_wanted.arrestTimer > 3.0f;
        if (dead || arrested) {
            g_deathCount++;
            story_on_player_down(arrested);
            G.mode = GM_WASTED;
            p.deathTimer = 0;
            p.deathReason = arrested ? 1 : 0;
            G.timeScale = 0.3f;
            if (dead && p.vehicle < 0 && p.ch.state != CS_RAGDOLL) character_ragdoll(p.ch, V3(0, 2, 0));
            audio_play_2d(SND_FAIL, 0.8f);
            if (g_rs.race >= 0) race_end(false);
        }
    } else if (G.mode == GM_WASTED) {
        p.deathTimer += dtReal;
        if (p.deathTimer > 3.5f) {
            G.mode = GM_PLAY;
            player_respawn(p.deathReason == 1);
        }
    }
    G.autosaveTimer += dtReal;
    if (G.autosaveTimer > 60.0f) { G.autosaveTimer = 0; if (G.settings.autosave) game_save(); }
    G.st->playTime += dtReal;
    {
        static float karmaT = 0;
        static const char* lastTitle = 0;
        karmaT += dtReal;
        if (karmaT > 1.0f) {
            karmaT = 0;
            int ks = karma_score();
            const char* title = karma_title(ks);
            if (lastTitle && strcmp(lastTitle, title) != 0 && G.mode == GM_PLAY) {
                char buf[96];
                snprintf(buf, sizeof(buf), "Reputation: %s", title);
                msg_big(buf, 3.0f, karma_color(ks) | 0xFF000000u);
                audio_play_2d(SND_SWOOSH_UI, 0.5f);
            }
            lastTitle = title;
        }
    }
    {
        static const float daySpeeds[3] = {1.0f / 60.0f, 1.0f / 120.0f, 1.0f / 240.0f};
        G.daySpeed = daySpeeds[clampi(G.settings.dayLength, 0, 2)];
    }
    // distance stats
    {
        float sp = p.vehicle >= 0 ? len(g_veh[p.vehicle].rb.vel) : len_xz(p.ch.vel);
        if (p.vehicle >= 0) {
            int cls = vdef(&g_veh[p.vehicle]).cls;
            if (cls == VC_HELI || cls == VC_PLANE) G.st->distFlown += sp * dt; else G.st->distDriven += sp * dt;
        } else G.st->distWalked += sp * dt;
    }
}

// ---------------------------------------------------------------------
//  Rendering
// ---------------------------------------------------------------------
static void submit_world_dynamic(v3 camPos, float t) {
    bool night = g_sky.night > 0.35f;
    for (int i = 0; i < MAX_VEHICLES; i++) {
        Vehicle& v = g_veh[i];
        if (!v.active) continue;
        if (dist2(v.rb.pos, camPos) > 1500.0f * 1500.0f) continue;
        vehicle_render(v, G.alpha, night || G.weather.rain > 0.5f);
    }
    Player& p = G.player;
    // riders on motorbikes and drivers of open cars are visible
    for (int i = 0; i < MAX_VEHICLES; i++) {
        Vehicle& v = g_veh[i];
        if (!v.active || v.wrecked || v.driver < 0) continue;
        const VehicleDef& d = vdef(&v);
        if (!d.bike && !d.open) continue;
        if (dist2(v.rb.pos, camPos) > 180.0f * 180.0f) continue;
        if (i == p.vehicle && G.cam.mode == 2) continue;
        v3 vp = lerp(v.prevPos, v.rb.pos, G.alpha);
        quat vq = qnlerp(v.prevRot, v.rb.rot, G.alpha);
        v3 base = vp + qrot(vq, V3(0, -d.comY, 0));
        Character rider;
        if (i == p.vehicle) rider = p.ch;
        else {
            Rng r = rng_make((u64)i * 7919u + 17u);
            character_init(rider, base, 0, random_look(&r));
            rider.look.hat = d.bike ? HAT_HELMET : rider.look.hat;
            rider.look.hatCol = d.bike ? 0x202020 : rider.look.hatCol;
        }
        rider.state = CS_IN_VEHICLE;
        rider.weapon = WP_FIST;
        rider.aim = 0;
        rider.held = HELD_NONE;
        rider.pose = POSE_NONE;
        float yaw = yaw_of(qforward(vq));
        if (d.bike) {
            rider.riding = true;
            rider.seated = false;
            rider.bikeLean = v.lean;
            rider.yaw = yaw;
            rider.pos = base + qrot(vq * qaxis(V3(0, 0, 1), -v.lean), V3(0, 0.12f, 0.28f));
            if (i == p.vehicle) rider.look.hat = rider.look.hat == HAT_NONE ? HAT_HELMET : rider.look.hat;
        } else {
            rider.riding = false;
            rider.seated = true;
            rider.seatQ = vq;
            rider.yaw = yaw;
            rider.pos = base + qrot(vq, V3(-0.38f, 0.42f, 0.32f));
        }
        character_render(rider, t);
    }
    if (p.vehicle < 0) character_render(p.ch, t);
    else {
        // show the driver's head through the windows
        Vehicle& v = g_veh[p.vehicle];
        const VehicleDef& d = vdef(&v);
        if (d.cls == VC_CAR && G.cam.mode != 2) {
            v3 hp = lerp(v.prevPos, v.rb.pos, G.alpha) + qrot(v.rb.rot, V3(-0.38f, d.seatY - d.comY + 0.05f, 0.1f));
            dyn_add(MESH_HUMAN_HEAD, inst_make(hp, v.rb.rot, V3(0.12f, 0.145f, 0.13f), V4(hex3(p.ch.look.skin), 1), V4(0, 0, 0, 0)));
            dyn_add(MESH_BOX_CENTER, inst_make(hp + qrot(v.rb.rot, V3(0, 0.08f, 0.01f)), v.rb.rot, V3(0.25f, 0.08f, 0.27f), V4(hex3(p.ch.look.hair), 1), V4(0, 0, 0, 0)));
        }
    }
    for (int i = 0; i < MAX_PEDS; i++) {
        Ped& pd = g_peds[i];
        if (!pd.active) continue;
        if (dist2(pd.ch.pos, camPos) > 250.0f * 250.0f) continue;
        character_render(pd.ch, t);
    }
    // ferris wheel
    {
        v3 c = W.ferrisCenter;
        if (dist2(c, camPos) < 2500.0f * 2500.0f) {
            float rot = t * 0.08f;
            const int N = 24;
            float Rr = 21.0f;
            for (int i = 0; i < N; i++) {
                float a = rot + TAU * i / N;
                v3 pnt = c + V3(0, sinf(a) * Rr, cosf(a) * Rr);
                quat q = qaxis(V3(1, 0, 0), -a);
                dyn_add(MESH_BOX_CENTER, inst_make(pnt, q, V3(0.5f, 0.5f, 5.6f), V4(0.95f, 0.95f, 0.98f, 1), V4(0, 0, 0, 0)));
                // spokes
                if (i % 2 == 0) dyn_add(MESH_BOX_CENTER, inst_make(c + V3(0, sinf(a) * Rr * 0.5f, cosf(a) * Rr * 0.5f), qaxis(V3(1, 0, 0), -a + PI * 0.5f), V3(0.25f, 0.25f, Rr), V4(0.9f, 0.9f, 0.9f, 1), V4(0, 0, 0, 0)));
                // gondolas hang down
                if (i % 2 == 1) {
                    v3 g = pnt + V3(0, -2.2f, 0);
                    dyn_add(MESH_BOX_CENTER, inst_make(g, qidentity(), V3(2.2f, 2.0f, 2.2f), V4(hex3(PASTELS[i % 10]), 1), V4(0, 0, 0, 0)));
                }
                // neon lights on the rim
                v3 nc = hex3(NEON_COLS[(i + (int)(t * 2)) % 5]);
                dyn_add(MESH_SPHERE, inst_make(pnt + V3(0.4f, 0, 0), qidentity(), V3(0.25f, 0.25f, 0.25f), V4(nc, 1), V4(MAT_NEON, 0, 0, 0)));
                if (night) sprite_add(pnt + V3(0.6f, 0, 0), 1.2f, V4(nc * 1.5f, 0.6f), 2);
            }
            dyn_add(MESH_CYL, inst_make(c + V3(-3.2f, 0, 0), qaxis(V3(0, 0, 1), PI * 0.5f), V3(1.0f, 6.4f, 1.0f), V4(0.8f, 0.8f, 0.8f, 1), V4(MAT_METAL, 0, 0, 0)));
        }
    }
    // lighthouse beam + street lamp flares at night
    if (night) {
        v3 lt = W.lighthouseTop;
        float a = t * 0.9f;
        v3 d = V3(cosf(a), -0.02f, sinf(a));
        for (int k = 0; k < 14; k++) sprite_add(lt + d * (k * 9.0f + 3.0f), 2.0f + k * 1.1f, V4(1.0f, 0.95f, 0.7f, 0.16f * g_sky.night), 2);
        sprite_add(lt, 3.5f, V4(1.0f, 0.95f, 0.8f, 1.0f), 2);
        sprite_add(W.radioTowerTop, 2.0f, V4(1.0f, 0.1f, 0.1f, fmodf(t, 1.6f) < 0.8f ? 1.0f : 0.1f), 2);
        for (int i = 0; i < W.lampLights.count; i++) {
            v3 lp = W.lampLights[i];
            float d2 = dist2(lp, camPos);
            if (d2 > 700.0f * 700.0f) continue;
            sprite_add(lp - V3(0, 0.3f, 0), 1.1f, V4(1.0f, 0.8f, 0.55f, 0.9f * g_sky.night), 2);
        }
        for (int i = 0; i < W.runwayLights.count; i++) {
            v3 lp = W.runwayLights[i];
            if (dist2(lp, camPos) > 1500.0f * 1500.0f) continue;
            sprite_add(lp, 0.8f, V4(0.9f, 0.95f, 1.0f, 1.0f), 2);
        }
    }
    ambient_life_render(camPos, t);
    pickups_render(camPos, t);
    crowd_render(camPos, t);
    story_render(camPos, t);
    shops_render(camPos, t);
    props_update_and_render(1.0f / 60.0f, camPos);
    collectibles_update(G.player.vehicle >= 0 ? g_veh[G.player.vehicle].rb.pos : G.player.ch.pos, t);
    particles_render(camPos);
    rain_render(camPos, G.weather.rain);
}

static void game_render(float dtReal) {
    CameraState& cam = G.cam;
    RenderParams rp;
    memset(&rp, 0, sizeof(rp));
    rp.camPos = cam.pos;
    rp.fov = cam.fov * DEG2RAD;
    rp.nearZ = 0.25f;
    rp.farZ = 30000.0f;
    rp.view = m4_lookat(cam.pos, cam.target, V3(0, 1, 0));
    rp.proj = m4_perspective(rp.fov, (float)g_in.width / maxi(g_in.height, 1), rp.nearZ, rp.farZ);
    rp.time = G.time;
    rp.hours = G.hours;
    rp.cloudCover = G.weather.cloud;
    rp.cloudDark = saturate((G.weather.cloud - 0.6f) * 2.0f + G.weather.rain * 0.5f);
    rp.cloudOffset = V2(G.time * 7.0f, G.time * 2.5f);
    rp.rain = G.weather.rain;
    rp.wetness = G.weather.wetness;
    rp.wind = G.weather.wind;
    rp.waveScale = g_waveScale;
    rp.lightning = G.weather.lightning;
    float ws = wave_height(cam.pos.x, cam.pos.z);
    rp.underwater = cam.pos.y < ws - 0.15f && terrain_height(cam.pos.x, cam.pos.z) < ws ? 1.0f : 0.0f;
    rp.damageFlash = G.damageFlash * 0.3f;
    float speed = G.player.vehicle >= 0 ? len(g_veh[G.player.vehicle].rb.vel) : 0;
    rp.speedFx = G.settings.speedFx ? clampf((speed - 45.0f) / 60.0f, 0.0f, 0.6f) : 0.0f;
    rp.bloom = G.settings.bloom;
    rp.grain = G.settings.filmGrain ? 0.006f : 0.0f;
    rp.fxaa = G.settings.fxaa;
    // in-cloud fog
    float cloudBase = 1500.0f, cloudTop = 2150.0f;
    float incloud = 0;
    if (cam.pos.y > cloudBase && cam.pos.y < cloudTop) incloud = cloud_coverage_cpu(cam.pos.x, cam.pos.z, G.weather.cloud, rp.cloudOffset);
    rp.fogExtra = incloud * 0.02f;
    rp.shadows = G.settings.shadows;
    rp.resScale = G.settings.autoRes ? G.dynScale : G.settings.resScale;
    rp.lightPollution = 0.6f;
    // sky (time sliced)
    sky_update(G.hours, cam.pos.y, rp.cloudDark * 0.8f + G.weather.rain * 0.2f, 4, 0.6f);
    sky_upload();
    // storms stay moody instead of being brightened back up by the auto exposure
    update_exposure(dtReal, (1.0f - 0.35f * rp.cloudDark - 0.15f * G.weather.rain) * G.settings.brightness);
    dyn_clear();
    submit_world_dynamic(cam.pos, G.time);
    render_scene(rp);
}

static void render_ui() {
    ui_begin();
    switch (G.mode) {
        case GM_TITLE: title_screen_draw(); break;
        case GM_PLAY: hud_draw(); break;
        case GM_PAUSE: pause_menu_draw(); break;
        case GM_MAP: map_screen_draw(); break;
        case GM_PHONE: hud_draw(); phone_draw(); break;
        case GM_SHOP: shop_draw(); break;
        case GM_WASTED: wasted_draw(); break;
    }
    ui_end();
}

// ---------------------------------------------------------------------
//  Menus input
// ---------------------------------------------------------------------
static bool menu_up() { return keyp(KEY_UP) || keyp(KEY_W) || padp(PAD_UP); }
static bool menu_down() { return keyp(KEY_DOWN) || keyp(KEY_S) || padp(PAD_DOWN); }
static bool menu_left() { return keyp(KEY_LEFT) || keyp(KEY_A) || padp(PAD_LEFT); }
static bool menu_right() { return keyp(KEY_RIGHT) || keyp(KEY_D) || padp(PAD_RIGHT); }
static bool menu_ok() { return keyp(KEY_ENTER) || keyp(KEY_SPACE) || padp(PAD_A); }
static bool menu_back() { return keyp(KEY_ESCAPE) || padp(PAD_B) || padp(PAD_START); }

static void apply_settings() {
    plat_set_vsync(G.settings.vsync);
}

static bool menus_input() {
    // returns false when the game should quit
    switch (G.mode) {
        case GM_TITLE:
            if (!title_screen_input()) return false;
            break;
        case GM_PLAY:
            if (keyp(KEY_ESCAPE) || padp(PAD_START)) pause_open(TAB_MAP);
            else if (keyp(KEY_M) || padp(PAD_BACK)) { G.mode = GM_MAP; G.mapZoom = 1; G.mapCenter = V2(0, 0); plat_capture_mouse(false); }
            else if (keyp(KEY_P) || padp(PAD_UP)) { G.mode = GM_PHONE; G.menuSel = 0; plat_capture_mouse(false); }
            else if (keyp(KEY_F1)) { pause_open(TAB_SETTINGS); g_menu.cat = CAT_KEYS; }
            break;
        case GM_PAUSE:
            if (!pause_menu_input()) return false;
            break;
        case GM_SHOP:
            shop_input();
            break;
        case GM_MAP:
            map_screen_input();
            if (keyp(KEY_M) || menu_back()) { G.mode = GM_PLAY; plat_capture_mouse(true); }
            break;
        case GM_PHONE:
            {
                float sc = g_in.height / 1080.0f;
                float pw = 520 * sc, ph = (PHONE_COUNT * 44 + 140) * sc;
                float px = g_in.width - pw - 60 * sc, py = (g_in.height - ph) * 0.5f;
                int hover = (int)floorf((g_in.my - (py + 110 * sc - 30 * sc)) / (44 * sc));
                bool inside = g_in.mx > px && g_in.mx < px + pw && hover >= 0 && hover < PHONE_COUNT;
                static int lastMx = -1, lastMy = -1;
                if (!plat_mouse_captured() && inside && (g_in.mx != lastMx || g_in.my != lastMy)) G.menuSel = hover;
                lastMx = g_in.mx; lastMy = g_in.my;
                if (!plat_mouse_captured() && !inside && g_in.mpressed[0]) g_in.mpressed[0] = 0;
            }
            if (menu_up() || keyp(KEY_UP)) G.menuSel = (G.menuSel + PHONE_COUNT - 1) % PHONE_COUNT;
            if (menu_down() || keyp(KEY_DOWN)) G.menuSel = (G.menuSel + 1) % PHONE_COUNT;
            if (g_in.wheel != 0) G.menuSel = (G.menuSel + PHONE_COUNT - (int)signf(g_in.wheel)) % PHONE_COUNT;
            if (menu_ok() || g_in.mpressed[0]) {
                int sel = G.menuSel;
                G.mode = GM_PLAY;
                plat_capture_mouse(true);
                audio_play_2d(SND_BLIP, 0.5f);
                if (sel != PHONE_COUNT - 1) phone_action(sel);
            }
            if (keyp(KEY_P) || menu_back()) { G.mode = GM_PLAY; plat_capture_mouse(true); }
            break;
        default: break;
    }
    if (keyp(KEY_F11)) plat_set_fullscreen(!plat_is_fullscreen());
    if (keyp(KEY_F3)) G.settings.showFps = !G.settings.showFps;
    return true;
}

// title screen camera fly-over
static void title_camera(float dt) {
    G.titleT += dt;
    float t = G.titleT * 0.04f;
    v3 c = V3(1180 + sinf(t) * 120.0f, 55 + sinf(t * 0.7f) * 12.0f, 620 + cosf(t) * 160.0f);
    G.cam.pos = c;
    G.cam.target = V3(1500, 10, 120 + sinf(t * 0.5f) * 80.0f);
    G.cam.fov = 60;
}

// ---------------------------------------------------------------------
//  Automated test scenarios (used during development; --test <name>)
// ---------------------------------------------------------------------
// ---------------------------------------------------------------------
//  Bot audit: checks the world for problems while a bot plays
// ---------------------------------------------------------------------
struct Audit {
    int frames;
    double frameMsSum, frameMsMax, simMsSum;
    int nan, fell, inBuildings, onRoad, glErrors, deaths, checks;
    int stuckTraffic, trafficSamples;
    int pedSum, vehSum;
    float stuckT[MAX_VEHICLES];
    int maxWanted;
    int missionState;
};
static Audit g_audit;

static bool bad_v3(v3 p) { return !(p.x == p.x && p.y == p.y && p.z == p.z) || fabsf(p.x) > 1e6f || fabsf(p.y) > 1e6f || fabsf(p.z) > 1e6f; }

static void audit_frame(float frameMs, float simMs, float dt) {
    Audit& a = g_audit;
    a.frames++;
    a.frameMsSum += frameMs;
    if (a.frames > 30 && frameMs > a.frameMsMax) a.frameMsMax = frameMs;
    a.simMsSum += simMs;
    if (g_wanted.stars > a.maxWanted) a.maxWanted = g_wanted.stars;
    // per-vehicle stuck timers (traffic that should be moving)
    for (int i = 0; i < MAX_VEHICLES; i++) {
        Vehicle& v = g_veh[i];
        if (!v.active || v.ai != AI_TRAFFIC || v.wrecked) { a.stuckT[i] = 0; continue; }
        if (len(v.rb.vel) < 0.3f) a.stuckT[i] += dt; else a.stuckT[i] = 0;
    }
    if (a.frames % 30 != 0) return;
    a.checks++;
    int peds = 0, vehs = 0;
    if (bad_v3(G.player.ch.pos)) a.nan++;
    for (int i = 0; i < MAX_VEHICLES; i++) {
        Vehicle& v = g_veh[i];
        if (!v.active) continue;
        vehs++;
        if (bad_v3(v.rb.pos) || bad_v3(v.rb.vel)) a.nan++;
        float g = terrain_height(v.rb.pos.x, v.rb.pos.z);
        if (v.rb.pos.y < g - 6.0f && g > 1.0f) a.fell++;
        if (v.ai == AI_TRAFFIC) { a.trafficSamples++; if (a.stuckT[i] > 35.0f) a.stuckTraffic++; }
    }
    static int ids[64];
    for (int i = 0; i < MAX_PEDS; i++) {
        Ped& p = g_peds[i];
        if (!p.active) continue;
        peds++;
        if (bad_v3(p.ch.pos)) { a.nan++; continue; }
        if (p.ch.state != CS_WALK || p.dead) continue;
        float g = world_ground(p.ch.pos + V3(0, 1.0f, 0), 1.0f);
        if (p.ch.pos.y < g - 2.0f) a.fell++;
        // inside a building?
        v3 c = p.ch.pos + V3(0, 1.0f, 0);
        int n = world_query(c - V3(0.3f, 0.3f, 0.3f), c + V3(0.3f, 0.3f, 0.3f), ids, 64);
        for (int k = 0; k < n; k++) {
            const Collider& col = W.cols[ids[k]];
            if (!(col.flags & COLF_BUILDING) || (col.flags & COLF_DISABLED)) continue;
            v3 nrm; float pen;
            if (collide_sphere(col, c, 0.15f, &nrm, &pen) && pen > 0.25f) {
                a.inBuildings++;
                if (a.inBuildings <= 6) log_msg("audit: ped in building at (%.1f %.1f %.1f) act=%d mode=%d state=%d district=%d spot=%d", p.ch.pos.x, p.ch.pos.y, p.ch.pos.z, p.act, p.mode, p.ch.state, district_at(p.ch.pos.x, p.ch.pos.z), p.spot);
                break;
            }
        }
        // standing in a driving lane (not while crossing at a zebra)
        if (p.act == ACT_SIDEWALK && p.navState != 2) {
            RoadHit rh;
            if (road_nearest(p.ch.pos.x, p.ch.pos.z, 20.0f, &rh)) {
                const RoadEdge& e = W.edges[rh.edge];
                if (e.type != ROAD_RUNWAY && e.type != ROAD_APRON && rh.dist < e.halfW - 0.8f) {
                    a.onRoad++;
                    if (a.onRoad <= 4) log_msg("audit: walker on road at (%.1f %.1f) edge=%d sideW=%.1f halfW=%.1f grid=%d navState=%d node=%d", p.ch.pos.x, p.ch.pos.z, rh.edge, e.sideW, e.halfW, (int)e.grid, p.navState, p.navNode);
                }
            }
        }
    }
    a.pedSum += peds;
    a.vehSum += vehs;
    a.missionState = g_m.state;
}

static void audit_write() {
    if (!g_opt.report) return;
    Audit& a = g_audit;
    FILE* f = fopen(g_opt.report, "w");
    if (!f) return;
    int n = maxi(a.frames, 1), c = maxi(a.checks, 1);
    fprintf(f, "test=%s frames=%d avgFrameMs=%.1f maxFrameMs=%.1f simMs=%.3f nan=%d fell=%d inBuildings=%d onRoad=%d glErrors=%d deaths=%d "
               "stuckTraffic=%d trafficSamples=%d avgPeds=%.1f avgVehicles=%.1f maxWanted=%d mission=%d storyStep=%d money=%d hp=%.0f\n",
            g_opt.test ? g_opt.test : "-", a.frames, a.frameMsSum / n, a.frameMsMax, a.simMsSum / n, a.nan, a.fell, a.inBuildings, a.onRoad, a.glErrors,
            g_deathCount, a.stuckTraffic, a.trafficSamples, (float)a.pedSum / c, (float)a.vehSum / c, a.maxWanted, a.missionState, G.save.storyStep, G.money,
            G.player.ch.health);
    fclose(f);
}

static float g_testT;
static double g_simTime;

// ---------------------------------------------------------------------
//  Mission playthrough bots ("--test m3" .. "m9"): skip scenes, take
//  shortcuts by teleporting, and check that every mission step fires
// ---------------------------------------------------------------------
static void place_vehicle(int vi, v3 pos, float yaw) {
    if (vi < 0 || !g_veh[vi].active) return;
    Vehicle& v = g_veh[vi];
    v.rb.pos = pos + V3(0, vdef(&v).comY + 0.3f, 0);
    v.rb.rot = qyaw(yaw);
    v.rb.R = m3_from_quat(v.rb.rot);
    v.rb.vel = V3(0, 0, 0);
    v.rb.angVel = V3(0, 0, 0);
    v.prevPos = v.rb.pos;
    v.prevRot = v.rb.rot;
    v.sleeping = false;
}

static void kill_group(int group) {
    for (int i = 0; i < MAX_PEDS; i++) {
        Ped& e = g_peds[i];
        if (e.active && !e.dead && e.group == group) ped_damage(i, 1000.0f, V3(0, 0, -1), -1, false);
    }
}

static int g_testProp = -1;
static int g_testVeh = -1;
static void test_mission_auto(int id, float dt) {
    static int lastStep = -1;
    static float stepT = 0;
    Player& p = G.player;
    p.invuln = 1.0f;
    if (g_testT < 0.05f || (g_m.state == MS_NONE && g_testT < 1.0f)) {
        if (g_m.state == MS_NONE) {
            G.save.storyStep = id;
            G.hero = MISSIONS[id].hero;
            p.ch.look = hero_look(G.hero);
            p.ch.pos = mission_start_pos(id);
            start_mission(id);
        }
        return;
    }
    if (g_m.buddy >= 0 && g_peds[g_m.buddy].active) g_peds[g_m.buddy].ch.health = 400;
    if (cutscene_active()) { if (fmodf(g_testT, 1.0f) < dt * 1.5f) g_in.pressed[KEY_ENTER] = 1; return; }
    if (g_m.step != lastStep) { lastStep = g_m.step; stepT = 0; }
    stepT += dt;
    if (stepT < 0.6f) return;   // let each step settle first
    bool once = stepT < 0.6f + dt * 1.5f;
    switch (id) {
        case 2:   // High Altitude
            if (g_m.step == 2 && p.vehicle != g_m.veh[0] && g_m.veh[0] >= 0) player_enter_vehicle(g_m.veh[0]);
            if (g_m.step == 3 && once) {
                v3 lz = SP.observatory + V3(20, 0, 25);
                lz.y = terrain_height(lz.x, lz.z);
                place_vehicle(g_m.veh[0], lz, 0);
            }
            if (g_m.step == 4 && once) {
                g_wanted.stars = 0;
                v3 pad = SP.garage + V3(25, 0, 22);
                pad.y = world_ground(pad + V3(0, 30, 0), 30.0f);
                place_vehicle(g_m.veh[0], pad, 0);
            }
            if (g_m.step == 4) g_wanted.stars = 0;
            break;
        case 3:   // Paper Trail
            if (g_m.step == 2 && once && g_m.veh[1] >= 0) vehicle_damage(g_veh[g_m.veh[1]], 750.0f);
            if (g_m.step == 3) {
                if (p.vehicle >= 0) player_exit_vehicle(true);
                p.ch.pos = g_m.goal + V3(0, 0.2f, 0);
                p.ch.state = CS_WALK;
            }
            if (g_m.step == 4) g_wanted.stars = 0;
            break;
        case 4:   // Boat Party
            if (g_m.step == 2 && p.vehicle != g_m.veh[0] && g_m.veh[0] >= 0) player_enter_vehicle(g_m.veh[0]);
            if (g_m.step == 3 && once) place_vehicle(g_m.veh[0], V3(SP.yacht.x, -0.3f, SP.yacht.z), 0);
            if (g_m.step == 4 && once) { for (int k = 1; k <= 2; k++) if (g_m.veh[k] >= 0 && g_veh[g_m.veh[k]].active) vehicle_explode(g_veh[g_m.veh[k]]); }
            if (g_m.step == 5 && once) place_vehicle(g_m.veh[0], V3(SP.dock.x, -0.3f, SP.dock.z), 0);
            break;
        case 5:   // Demolition Day
            if (g_m.step == 2 && once) { for (int k = 0; k < 3; k++) if (g_m.veh[k] >= 0 && g_veh[g_m.veh[k]].active) { g_veh[g_m.veh[k]].playerHitT = G.time + 0.01f; vehicle_explode(g_veh[g_m.veh[k]]); } }
            if (g_m.step == 3) g_wanted.stars = 0;
            break;
        case 6:   // Night Shift
            if (g_m.step == 2 && once) { p.ch.pos = SP.warehouse + V3(0, 0.2f, 30); }
            if (g_m.step == 2 && stepT > 2.0f) kill_group(4);
            if (g_m.step == 3 && g_m.counter == 1 && stepT > 5.0f) kill_group(5);
            break;
        case 7: {   // Skydive
            v3 roof = SP.observatory + V3(-25, 0, -10);
            roof.y = terrain_height(roof.x, roof.z) + 16.0f;
            if (g_m.step == 2 && p.vehicle != g_m.veh[0] && g_m.veh[0] >= 0) player_enter_vehicle(g_m.veh[0]);
            if (g_m.step == 3 && once) {
                if (p.vehicle >= 0) player_exit_vehicle(true);
                p.ch.pos = roof + V3(0, 45, 0);
                p.ch.vel = V3(0, -8, 0);
                p.ch.state = CS_PARACHUTE;
                p.ch.stateTime = 0;
            }
            // steer the canopy like a player would: face the roof, brake (S) once close
            if (g_m.step == 3 && p.ch.state == CS_PARACHUTE) {
                v3 to = flat(roof - p.ch.pos);
                if (len2(to) > 0.25f) p.ch.yaw = atan2f(-to.x, -to.z);
                g_in.down[KEY_S] = len(to) < 30.0f ? 1 : 0;
            }
            if (g_m.step == 4 && g_m.counter == 1 && stepT > 3.0f) p.ch.pos = ground_at(SP.observatory.x + 360, SP.observatory.z);
        } break;
        case 8:   // Last Resort
            if (g_m.step == 2 && once) p.ch.pos = SP.towerBase + V3(0, 0.2f, 25);
            if (g_m.step == 2 && stepT > 2.0f) kill_group(7);
            if (g_m.step == 3 && p.vehicle != g_m.veh[2] && g_m.veh[2] >= 0) player_enter_vehicle(g_m.veh[2]);
            if (g_m.step == 4 && once && g_m.veh[1] >= 0) { g_veh[g_m.veh[1]].playerHitT = G.time + 0.01f; vehicle_explode(g_veh[g_m.veh[1]]); }
            break;
    }
}
static double g_lastSimMs;
static int g_simFrames;
static void test_scenario(float dt) {
    if (!g_opt.test) return;
    g_testT += dt;
    Player& p = G.player;
    const char* t = g_opt.test;
    if (!strcmp(t, "drive")) {
        if (p.vehicle < 0) {
            int vi = spawn_in_front(VT_SPORTS, 6.0f);
            if (vi >= 0) player_enter_vehicle(vi);
        } else {
            Vehicle& v = g_veh[p.vehicle];
            v.inThrottle = g_testT < 6 ? 1.0f : 0.0f;
            v.inBrake = g_testT >= 6 ? 1.0f : 0.0f;
            v.inSteer = (g_testT > 2.5f && g_testT < 3.5f) ? 0.6f : 0.0f;
        }
    } else if (!strcmp(t, "heli")) {
        if (p.vehicle < 0) {
            int vi = spawn_in_front(VT_HELI, 12.0f);
            if (vi >= 0) player_enter_vehicle(vi);
        } else {
            Vehicle& v = g_veh[p.vehicle];
            v.inLift = g_testT < 5 ? 1.0f : 0.0f;
            v.inPitch = g_testT > 5 ? 0.6f : 0.0f;
        }
    } else if (!strcmp(t, "plane")) {
        if (p.vehicle < 0) phone_action(4);
        else {
            Vehicle& v = g_veh[p.vehicle];
            v.inLift = 0.5f;
            v.inRoll = (g_testT > 2 && g_testT < 3) ? 0.6f : 0.0f;
            v.inPitch = (g_testT > 4 && g_testT < 5) ? -0.5f : 0.0f;
        }
    } else if (!strcmp(t, "boat")) {
        if (p.vehicle < 0) phone_action(6);
        else {
            Vehicle& v = g_veh[p.vehicle];
            v.inThrottle = 1.0f;
            v.inSteer = g_testT > 3 ? 0.4f : 0.0f;
        }
    } else if (!strcmp(t, "walk")) {
        // simulated keyboard: walk east to the sea, swim, come back, jump, sprint, enter a spawned car with F
        static int stage = 0;
        if (g_testT < 0.05f) { G.cam.yaw = -PI * 0.5f; stage = 0; }
        g_in.down[KEY_W] = 0;
        g_in.down[KEY_LSHIFT] = 0;
        if (g_testT < 9) { g_in.down[KEY_W] = 1; g_in.down[KEY_LSHIFT] = g_testT > 2; }
        else if (g_testT < 10) { G.cam.yaw = PI * 0.5f; }
        else if (g_testT < 16) { g_in.down[KEY_W] = 1; if (fmodf(g_testT, 2.0f) < 0.02f) g_in.pressed[KEY_SPACE] = 1; }
        else if (stage == 0) { int vi = spawn_in_front(VT_SEDAN, 4.0f); (void)vi; stage = 1; }
        else if (stage == 1 && g_testT > 17) { g_in.pressed[KEY_F] = 1; stage = 2; }
        else if (stage == 2 && g_testT > 18) { g_in.down[KEY_W] = 1; if (g_testT > 21) { g_in.pressed[KEY_F] = 1; stage = 3; } }
    } else if (!strcmp(t, "combat")) {
        // shootout on the beach: four gang members vs the player and the partner
        static bool spawned = false;
        if (!spawned) {
            spawned = true;
            p.ch.pos = ground_at(1435, 300);
            p.ch.yaw = 0;
            G.cam.yaw = 0;
            give_weapon(WP_RIFLE, 150);
            give_weapon(WP_SHOTGUN, 24);
            give_weapon(WP_GRENADE, 4);
            select_weapon(WP_RIFLE);
            p.ch.armor = 100;
            for (int i = 0; i < 4; i++) {
                v3 sp = p.ch.pos + V3(-6.0f + i * 4.0f, 0, -28.0f - (i % 2) * 5.0f);
                spawn_armed_ped(sp, PI, FAC_GANG, i == 0 ? WP_SHOTGUN : (i == 1 ? WP_SMG : WP_PISTOL), PED_GUARD, 1);
            }
            int b = spawn_armed_ped(p.ch.pos + V3(2.5f, 0, 1.5f), 0, FAC_BUDDY, WP_RIFLE, PED_FOLLOW, 0);
            if (b >= 0) { g_peds[b].ch.look = hero_default_look(1 - G.hero); g_peds[b].keep = true; g_peds[b].accuracy = 0.75f; g_peds[b].ch.health = 300; }
        }
        // aim at the closest living enemy and shoot in bursts
        float best = 1e9f;
        v3 tgt = V3(0, 0, 0);
        for (int i = 0; i < MAX_PEDS; i++) {
            Ped& e = g_peds[i];
            if (!e.active || e.dead || e.group != 1) continue;
            float d = dist(e.ch.pos, p.ch.pos);
            if (d < best) { best = d; tgt = e.ch.pos + V3(0, 1.2f, 0); }
        }
        g_in.mdown[0] = g_in.mdown[1] = 0;
        if (best < 1e8f && g_testT > 1.0f) {
            v3 to = tgt - G.cam.pos;
            G.cam.yaw = atan2f(-to.x, -to.z);
            G.cam.pitch = atan2f(to.y, len_xz(to));
            g_in.mdown[1] = 1;
            g_in.mdown[0] = fmodf(g_testT, 1.2f) < 0.6f;
        }
        if (test_flag("WHEEL") && g_testT > 2.5f) { g_in.down[KEY_TAB] = 1; g_in.mdx = 30; g_in.mdy = 10; }
        if (g_testT > 7.0f && g_testT < 7.05f) { select_weapon(WP_GRENADE); }
        if (g_testT > 7.3f && g_testT < 7.35f) { g_in.mpressed[0] = 1; }
        if (g_testT > 8.0f && g_testT < 8.05f) select_weapon(WP_RIFLE);
    } else if (!strcmp(t, "beachlife") || !strcmp(t, "crossing")) {
        static bool placed = false;
        if (!placed) {
            placed = true;
            if (!strcmp(t, "beachlife")) { p.ch.pos = ground_at(1385, 150); }
            else {
                // the busiest downtown intersection with a traffic light
                int best = -1;
                float bd = 1e9f;
                for (int i = 0; i < W.nodes.count; i++) {
                    if (!W.nodes[i].light) continue;
                    float d = dist_xz(W.nodes[i].p, DOWNTOWN_CENTER);
                    if (d < bd) { bd = d; best = i; }
                }
                if (best >= 0) p.ch.pos = W.nodes[best].p + V3(W.nodes[best].hx + 6, 0.2f, W.nodes[best].hz + 6);
            }
        }
        p.ch.vel = V3(0, 0, 0);
    } else if (!strcmp(t, "streetlife")) {
        // stand next to a busy cafe terrace (or a bus stop with NP_BUS)
        static bool placed = false;
        if (!placed) {
            placed = true;
            int want = test_flag("BUS") ? PROP_SHELTER : PROP_CAFE;
            int best = -1;
            float bd = 1e18f;
            for (int i = 0; i < W.props.count; i++) {
                if (W.props[i].type != want) continue;
                int nb = 0;
                for (int k = 0; k < W.props.count; k++)
                    if (W.props[k].type == PROP_CAFE && dist2(W.props[k].p, W.props[i].p) < 36.0f) nb++;
                float d = dist2(W.props[i].p, DOWNTOWN_CENTER) - nb * 40000.0f;
                if (d < bd) { bd = d; best = i; }
            }
            if (best >= 0) {
                g_testProp = best;
                const Prop& pr = W.props[best];
                p.ch.pos = pr.p + qrot(qyaw(pr.yaw), want == PROP_CAFE ? V3(2.6f, 0.1f, 4.0f) : V3(4.0f, 0.1f, -3.0f));
                log_msg("streetlife: prop %d type %d at (%.1f %.1f %.1f)", best, pr.type, pr.p.x, pr.p.y, pr.p.z);
            }
        }
        // bus stop test: two people wait at this stop, then a bus comes along
        static bool waitersPlaced = false;
        if (test_flag("BUS") && !waitersPlaced && g_testT > 2.0f && g_testProp >= 0) {
            waitersPlaced = true;
            int n = 0;
            for (int si = 0; si < g_spots.count && n < 3; si++) {
                Spot& sp = g_spots[si];
                if ((sp.kind != SPOT_BUS_SIT && sp.kind != SPOT_BUS_STAND) || sp.ped >= 0) continue;
                if (dist_xz(sp.p, W.props[g_testProp].p) > 4.0f) continue;
                int act;
                int pi = crowd_new_ped(sp.p, sp.yaw, DIST_DOWNTOWN, &act);
                if (pi < 0) break;
                spot_occupy(g_peds[pi], pi, si, true);
                n++;
            }
            log_msg("streetlife: %d people waiting at the stop", n);
        }
        // bus stop test: send a bus along once people are waiting
        static bool busSent = false;
        if (test_flag("BUS") && !busSent && g_testT > 4.0f && g_testProp >= 0) {
            busSent = true;
            for (int i = 0; i < W.busStops.count; i++) {
                const BusStop& bs = W.busStops[i];
                if (bs.shelter != g_testProp) continue;
                const RoadEdge& e = W.edges[bs.edge];
                int dir = bs.side > 0 ? 1 : -1;
                float sStop = dir > 0 ? bs.s : e.length - bs.s;
                float s0 = maxf(sStop - 40.0f, 12.0f);
                v3 tg;
                v3 pt = edge_point(e, s0, dir, &tg);
                int lane = maxi(e.lanes - 1, 0);
                v3 sp = pt + V3(-tg.z, 0, tg.x) * lane_offset(e, lane);
                sp.y = terrain_height(sp.x, sp.z);
                int vi = vehicle_spawn(VT_BUS, sp + V3(0, 0.15f, 0), atan2f(-tg.x, -tg.z));
                if (vi >= 0) {
                    g_veh[vi].ai = AI_TRAFFIC;
                    g_veh[vi].driver = 1;
                    g_veh[vi].rb.vel = tg * 6.0f;
                    ai_place_on_edge(g_veh[vi], bs.edge, dir, s0, lane);
                    g_testVeh = vi;
                    log_msg("streetlife: bus %d sent to stop %d (s %.1f -> %.1f)", vi, i, s0, sStop);
                }
                break;
            }
        }
        if (g_testVeh >= 0 && g_veh[g_testVeh].active && fmodf(g_testT, 1.0f) < 1.0f / 60.0f) {
            int boarding = 0, waiting = 0;
            for (int i = 0; i < MAX_PEDS; i++) {
                if (!g_peds[i].active) continue;
                boarding += g_peds[i].act == ACT_BOARD;
                waiting += g_peds[i].act == ACT_WAIT || (g_peds[i].spot >= 0 && g_spots[g_peds[i].spot].kind == SPOT_BUS_SIT);
            }
            const Vehicle& bv = g_veh[g_testVeh];
            log_msg("  bus edge=%d s=%.1f speed=%.1f wait=%.1f last=%d  waiting=%d boarding=%d", bv.aiEdge, bv.aiS, len(bv.rb.vel), bv.aiWait, bv.busLast, waiting, boarding);
        }
        p.ch.vel = V3(0, 0, 0);
    } else if (!strcmp(t, "area")) {
        // generic area bot: stand somewhere and let the camera circle
        static bool placed = false;
        if (!placed && g_opt.haveArea) { placed = true; p.ch.pos = ground_at(g_opt.area.x, g_opt.area.z); p.ch.pos.y += 0.05f; }
        // dog check: a dog walker strolls past, and one sits at a cafe if there is one
        static bool dogPlaced = false;
        if (test_flag("DOG") && !dogPlaced && g_testT > 1.0f) {
            dogPlaced = true;
            for (int k = 0; k < 2; k++) {
                v3 sp = onto_sidewalk(p.ch.pos + V3(k ? -7.0f : 6.0f, 0, k ? 5.0f : 3.0f));
                sp.y = world_ground(sp + V3(0, 2, 0), 3.0f);
                int act;
                int pi = crowd_new_ped(sp, 0, DIST_SUBURB, &act);
                if (pi < 0) break;
                Ped& q = g_peds[pi];
                q.dog = true;
                q.dogCol = k ? 0x1A1A1A : 0xD9A441;
                q.dogCol2 = k ? 0xF2EEE6 : 0xD9A441;
                q.dogSize = k ? 0.75f : 1.15f;
                q.dogEars = (u8)k;
                q.dogPos = sp + V3(0.6f, 0, -1.0f);
                q.act = ACT_SIDEWALK;
                if (k == 1) { q.act = ACT_WAIT; q.ch.pose = POSE_PHONE; q.ch.held = HELD_PHONE; q.actT = 60; }
                else if (!start_sidewalk_nav(q)) { q.act = ACT_WANDER; ped_pick_wander_target(q); }
            }
        }
        p.ch.vel = V3(0, 0, 0);
    } else if (!strcmp(t, "bike") || !strcmp(t, "convertible") || !strcmp(t, "jet") || !strcmp(t, "muscle")) {
        if (p.vehicle < 0) {
            if (!strcmp(t, "jet")) phone_action(5);
            else {
                int vi = spawn_in_front(!strcmp(t, "bike") ? VT_BIKE : (!strcmp(t, "muscle") ? VT_MUSCLE : VT_CONVERT), 6.0f);
                if (vi >= 0) player_enter_vehicle(vi);
            }
        } else {
            Vehicle& v = g_veh[p.vehicle];
            if (vdef(&v).cls == VC_PLANE) { v.inLift = 0.6f; v.inPitch = (g_testT > 3 && g_testT < 4) ? -0.4f : 0.0f; }
            else {
                v.inThrottle = g_testT < 7 ? 1.0f : 0.0f;
                v.inBrake = g_testT >= 7 ? 1.0f : 0.0f;
                v.inSteer = (g_testT > 2.5f && g_testT < 4.0f) ? 0.7f : 0.0f;
            }
        }
    } else if (!strcmp(t, "stats") || !strcmp(t, "story")) {
        if (g_testT < 0.05f) { pause_open(!strcmp(t, "stats") ? TAB_STATS : TAB_STORY); G.st->gangKills = 7; G.st->taxiFares = 3; G.st->civKills = 2; }
    } else if (t[0] == 'm' && t[1] >= '3' && t[1] <= '9' && t[2] == 0) {
        test_mission_auto(t[1] - '1', dt);
    } else if (!strcmp(t, "mission1")) {
        // "Wheels": start, skip the scene, take the car, lose the cops, deliver it
        static int st = 0;
        if (st == 0) { G.save.storyStep = 0; G.hero = 0; p.ch.look = hero_look(0); p.ch.pos = mission_start_pos(0); st = 1; }
        else if (st == 1 && cutscene_active() && g_testT > 1.0f) { g_in.pressed[KEY_ENTER] = 1; st = 2; }
        else if (st == 2 && g_m.state == MS_RUN && g_m.step == 2 && g_m.veh[0] >= 0) { player_enter_vehicle(g_m.veh[0]); st = 3; }
        else if (st == 3 && g_m.step == 3 && g_testT > 6.0f) { g_wanted.stars = 0; st = 4; }
        else if (st == 4 && g_m.step == 4) {
            // teleport the car to the garage and stop there
            Vehicle& v = g_veh[g_m.veh[0]];
            v.rb.pos = SP.garage + V3(0, 1.0f, 0);
            v.rb.vel = V3(0, 0, 0);
            v.rb.angVel = V3(0, 0, 0);
            st = 5;
        }
    } else if (!strcmp(t, "shop")) {
        static int st = 0;
        if (st == 0) { p.ch.pos = g_shopPos[1]; st = 1; }
        if (G.mode == GM_SHOP && st == 1) {
            // try a different outfit
            Look& l = p.ch.look;
            l.top = TOP_HOODIE; l.jacket = 0xFF4F9A; l.hat = HAT_CAP; l.hatCol = 0x1C1C1C; l.glasses = 1; l.bottom = BOT_SHORTS; l.pants = 0x2E86DE;
            g_shop.sel = SC_HAT;
            st = 2;
        }
    } else if (!strcmp(t, "garage")) {
        static bool made = false;
        if (!made) {
            made = true;
            v3 base = ground_at(1300, 60);
            static const int types[7] = {VT_POLICE, VT_MUSCLE, VT_CONVERT, VT_SUPER, VT_BIKE, VT_SPORTS, VT_TAXI};
            static const u32 cols[7] = {0, 0xD9661F, 0x8FD4F5, 0xF0B400, 0xE65AA0, 0x1E4EC8, 0};
            for (int i = 0; i < 7; i++) {
                v3 pos = base + V3(0, 0, -17.0f + i * 4.8f);
                pos.y = world_ground(pos + V3(0, 5, 0), 5.0f) + 0.1f;
                int vi = vehicle_spawn(types[i], pos, PI * 0.5f, cols[i]);
                if (vi >= 0) { g_veh[vi].persistent = true; g_veh[vi].ai = AI_PARKED; }
                if (vi >= 0 && types[i] == VT_CONVERT) g_veh[vi].driver = 3;   // a seated driver
                if (vi >= 0 && types[i] == VT_BIKE) g_veh[vi].driver = 4;      // a rider
            }
            p.ch.pos = base + V3(-9, 0, -2);
        }
    } else if (!strcmp(t, "gps")) {
        static bool set = false;
        if (!set) {
            set = true;
            p.ch.pos = ground_at(DOWNTOWN_CENTER.x + 70, DOWNTOWN_CENTER.z + 70);
            G.hasWaypoint = true;
            G.waypoint = V3(-700, 0, 650);
            p.ch.health = 64;
            p.ch.armor = 45;
        }
    } else if (!strcmp(t, "mission2")) {
        // play "House Rules" as Teo: walk into the marker, skip the scene, win the fight
        static int st = 0;
        if (st == 0) {
            G.save.storyStep = 1;
            G.hero = 1;
            p.ch.look = hero_look(1);
            p.ch.pos = mission_start_pos(1);
            st = 1;
        }
        if (st == 1 && cutscene_active() && g_testT > 1.5f) { g_in.pressed[KEY_ENTER] = 1; st = 2; }
        g_in.mdown[0] = g_in.mdown[1] = 0;
        float best = 1e9f;
        v3 tgt = V3(0, 0, 0);
        for (int i = 0; i < MAX_PEDS; i++) {
            Ped& e = g_peds[i];
            if (!e.active || e.dead || e.group != 1) continue;
            float d = dist(e.ch.pos, p.ch.pos);
            if (d < best) { best = d; tgt = e.ch.pos + V3(0, 1.2f, 0); }
        }
        if (best < 1e8f && !cutscene_active() && g_m.state == MS_RUN) {
            v3 to = tgt - G.cam.pos;
            G.cam.yaw = atan2f(-to.x, -to.z);
            G.cam.pitch = atan2f(to.y, len_xz(to));
            g_in.mdown[1] = 1;
            if (fmodf(g_testT, 0.5f) < 0.03f) g_in.mpressed[0] = 1;
            p.invuln = 1.0f;
        }
    } else if (!strcmp(t, "lineup")) {
        // character lineup for checking the human renderer
        static int lineup[8];
        static bool made = false;
        if (!made) {
            made = true;
            p.ch.pos = V3(1380, 0, 260);
            p.ch.pos.y = world_ground(p.ch.pos + V3(0, 50, 0), 50);
            p.ch.yaw = 0;
            p.ch.weapon = WP_RIFLE;
            Rng r = rng_make(7);
            for (int i = 0; i < 8; i++) {
                int pi = ped_alloc();
                lineup[i] = pi;
                if (pi < 0) continue;
                Ped& pd = g_peds[pi];
                v3 pos = p.ch.pos + V3(-6.0f + i * 1.5f, 0, -4.0f);
                pos.y = world_ground(pos + V3(0, 5, 0), 5);
                Look lk = i == 0 ? hero_default_look(0) : i == 1 ? hero_default_look(1) : random_look(&r);
                character_init(pd.ch, pos, 0, lk);
                pd.keep = true;
                pd.mode = PED_IDLE;
                pd.timer = 1000;
                static const int wps[8] = {WP_PISTOL, WP_SMG, WP_FIST, WP_SHOTGUN, WP_BAT, WP_RPG, WP_SNIPER, WP_GRENADE};
                pd.ch.weapon = wps[i];
                pd.ch.aim = (i % 2) ? 1.0f : 0.0f;
                if (i == 7) pd.ch.armor = 50;
            }
        }
        for (int i = 0; i < 8; i++) if (lineup[i] >= 0) { Ped& pd = g_peds[lineup[i]]; pd.ch.aim = (i % 2) ? 1.0f : 0.0f; pd.ch.vel = V3(0, 0, 0); pd.mode = PED_IDLE; pd.timer = 1000; }
    } else if (!strcmp(t, "title")) {
        G.mode = GM_TITLE;
    } else if (!strcmp(t, "pause")) {
        if (g_testT < 0.05f) { pause_open(TAB_SETTINGS); g_menu.cat = test_flag("CAT") ? atoi(test_flag("CAT")) : CAT_GRAPHICS; g_menu.focus = 1; g_menu.item = 1; }
    } else if (!strcmp(t, "map")) {
        if (g_testT < 0.05f) { G.mode = GM_MAP; G.mapZoom = 1; G.mapCenter = V2(0, 0); G.hasWaypoint = true; G.waypoint = V3(500, 0, 300); }
    } else if (!strcmp(t, "phone")) {
        if (g_testT < 0.05f) { G.mode = GM_PHONE; G.menuSel = 3; }
    } else if (!strcmp(t, "help")) {
        if (g_testT < 0.05f) G.mode = GM_HELP;
    } else if (!strcmp(t, "wanted")) {
        if (g_testT < 0.05f) { g_wanted.stars = 3; }
        if (p.vehicle < 0) {
            int vi = spawn_in_front(VT_SPORTS, 6.0f);
            if (vi >= 0) player_enter_vehicle(vi);
        } else {
            Vehicle& v = g_veh[p.vehicle];
            v.inThrottle = 0.6f;
            v.inSteer = sinf(g_testT * 0.3f) * 0.3f;
            if (g_wanted.stars < 3) g_wanted.stars = 3;
        }
    } else if (!strcmp(t, "stunt")) {
        static int ramp = 0;
        if (p.vehicle < 0) {
            // pick a ramp on a long straight and line up 90 m in front of it
            ramp = 0;
            for (int i = 0; i < W.ramps.count; i++) if (W.ramps[i].len < 25) { ramp = i; break; }
            Ramp& r = W.ramps[ramp];
            v3 f = V3(-sinf(r.yaw), 0, -cosf(r.yaw));
            v3 sp = r.p - f * 90.0f;
            sp.y = world_ground(sp + V3(0, 5, 0), 5.0f);
            int vi = vehicle_spawn(VT_SPORTS, sp + V3(0, 0.2f, 0), r.yaw);
            if (vi >= 0) player_enter_vehicle(vi);
            G.cam.yaw = r.yaw;
            log_msg("  stunt test: ramp %d at (%.0f %.0f) len %.1f height %.1f", ramp, r.p.x, r.p.z, r.len, r.height);
        } else {
            Vehicle& v = g_veh[p.vehicle];
            Ramp& r = W.ramps[ramp];
            v3 f = V3(-sinf(r.yaw), 0, -cosf(r.yaw));
            // steer toward the ramp centre line
            v3 local = rb_dir_to_local(&v.rb, (r.p + f * 10.0f) - v.rb.pos);
            v.inSteer = clampf(atan2f(local.x, -local.z) * 2.0f, -1, 1);
            v.inThrottle = 1.0f;
            v.inBrake = 0;
        }
    } else if (!strcmp(t, "para")) {
        // skydive over the beach, open the parachute, land in the sea and swim back
        static int stage = 0;
        if (g_testT < 0.05f) {
            stage = 0;
            p.ch.pos = V3(1380, 300, 300);
            p.ch.vel = V3(0, 0, 0);
            p.ch.state = CS_AIR;
            p.ch.onGround = false;
            G.cam.yaw = -PI * 0.5f;
        }
        g_in.down[KEY_W] = 1;
        if (stage == 0 && g_testT > 3.0f) { g_in.pressed[KEY_SPACE] = 1; stage = 1; }
    } else if (!strcmp(t, "swim")) {
        if (g_testT < 0.05f) {
            p.ch.pos = V3(1560, 0, 300);
            p.ch.state = CS_WALK;
            G.cam.yaw = PI * 0.5f;   // face the beach (west)
        }
        g_in.down[KEY_W] = 1;
    } else if (!strcmp(t, "taxi")) {
        static int stage = 0;
        if (p.vehicle < 0 && stage == 0) {
            int vi = spawn_in_front(VT_TAXI, 6.0f);
            if (vi >= 0) player_enter_vehicle(vi);
            stage = 1;
        } else if (p.vehicle >= 0) {
            Vehicle& v = g_veh[p.vehicle];
            v.inThrottle = 0; v.inBrake = 1;
            // teleport next to the current target every 2 seconds
            if (fmodf(g_testT, 2.0f) < 1.0f / 60.0f && g_taxi.active) {
                v3 tgt = g_taxi.stage == 0 ? g_taxi.pickup : g_taxi.dest;
                v.rb.pos = V3(tgt.x + 4, world_ground(tgt + V3(4, 5, 0), 5.0f) + 1.0f, tgt.z);
                v.rb.vel = V3(0, 0, 0);
                v.prevPos = v.rb.pos;
            }
        }
    } else if (!strcmp(t, "view")) {
        if (g_testT < 0.05f && g_opt.haveCam) {
            v3 q = g_opt.camPos + V3(-sinf(g_opt.camYaw), 0, -cosf(g_opt.camYaw)) * 60.0f;
            p.ch.pos = V3(q.x, world_ground(V3(q.x, 500, q.z), 0), q.z);
        }
    } else if (!strcmp(t, "takeoff")) {
        if (p.vehicle < 0) {
            v3 sp = V3(-1380, 5.0f, 955);
            int vi = vehicle_spawn(VT_PLANE, sp, -PI * 0.5f);
            if (vi >= 0) player_enter_vehicle(vi);
            G.cam.yaw = -PI * 0.5f;
        } else {
            Vehicle& v = g_veh[p.vehicle];
            v.inLift = g_testT < 4 ? 1.0f : 0.0f;
            v.inPitch = (len(v.rb.vel) > 33.0f && g_testT < 14) ? -0.6f : 0.0f;
            if (g_testT > 14 && g_testT < 16) v.inRoll = 0.5f; else v.inRoll = 0;
        }
    } else if (!strcmp(t, "traffic")) {
        if (g_testT < 0.05f) { p.ch.pos = V3(530, 0, -110); p.ch.pos.y = world_ground(p.ch.pos + V3(0, 50, 0), 0); }
    }
}

static void test_camera_override() {
    if (!g_opt.test) return;
    if (!strcmp(g_opt.test, "area") && test_flag("DOG")) {
        // look at the nearest dog walker
        int best = -1;
        float bd = 1e9f;
        for (int i = 0; i < MAX_PEDS; i++) {
            const Ped& q = g_peds[i];
            if (!q.active || !q.dog) continue;
            float d = dist2(q.dogPos, G.player.ch.pos);
            if (d < bd) { bd = d; best = i; }
        }
        if (best >= 0) {
            const Ped& q = g_peds[best];
            v3 side = qrot(qyaw(q.ch.yaw), V3(-3.2f, 1.5f, -1.2f));
            G.cam.pos = q.dogPos + side;
            G.cam.target = lerp(q.dogPos, q.ch.pos, 0.35f) + V3(0, 0.5f, 0);
            G.cam.fov = 55;
            return;
        }
    }
    if (!strcmp(g_opt.test, "view") && g_opt.haveCam) {
        G.cam.pos = g_opt.camPos;
        v3 f = V3(-sinf(g_opt.camYaw) * cosf(g_opt.camPitch), sinf(g_opt.camPitch), -cosf(g_opt.camYaw) * cosf(g_opt.camPitch));
        G.cam.target = g_opt.camPos + f * 50.0f;
        G.cam.fov = 65;
        return;
    }
    if (!strcmp(g_opt.test, "area")) {
        // orbit the spot, but never inside a building: pull the camera in front of whatever blocks it
        v3 c = G.player.ch.pos + V3(0, 1.5f, 0);
        float a = g_testT * 0.35f;
        v3 want = c + V3(sinf(a) * 34.0f, 18.0f, cosf(a) * 34.0f);
        v3 d = want - c;
        float L = len(d);
        RayHit h;
        if (world_raycast(c, d / L, L, &h, COLF_PROP | COLF_TREE)) want = c + d / L * maxf(h.t - 1.0f, 3.0f);
        G.cam.pos = want;
        G.cam.target = c;
        G.cam.fov = 60;
        return;
    }
    if (!strcmp(g_opt.test, "garage")) {
        v3 c = ground_at(1300, 60);
        G.cam.pos = c + V3(-11, 3.2f, -14);
        G.cam.target = c + V3(0, 0.6f, -1);
        G.cam.fov = 58;
        return;
    }
    if (!strcmp(g_opt.test, "beachlife")) {
        v3 c = G.player.ch.pos;
        G.cam.pos = c + V3(-25, 14, 40);
        G.cam.target = c + V3(25, 0, -10);
        if (test_flag("CLOSE")) {
            // look at the nearest towel with somebody on it
            float bd = 1e9f; v3 best = c;
            for (int i = 0; i < g_spots.count; i++) {
                if (g_spots[i].ped < 0 || (g_spots[i].kind != SPOT_TOWEL_LIE && g_spots[i].kind != SPOT_TOWEL_SIT)) continue;
                float d = dist2(g_spots[i].p, c);
                if (d < bd) { bd = d; best = g_spots[i].p; }
            }
            G.cam.pos = best + V3(3.5f, 2.2f, 3.5f);
            G.cam.target = best + V3(0, 0.3f, 0);
            G.cam.fov = 55;
            return;
        }
        G.cam.fov = 60;
        return;
    }
    if (!strcmp(g_opt.test, "streetlife") && g_testProp >= 0) {
        const Prop& pr = W.props[g_testProp];
        quat q = qyaw(pr.yaw);
        bool bus = pr.type == PROP_SHELTER;
        v3 off = bus ? V3(-12.0f, 3.2f, -15.0f) : V3(4.2f, 2.1f, 3.2f);
        if (test_flag("FAR")) off = off * 2.6f;
        G.cam.pos = pr.p + qrot(q, off);
        G.cam.target = pr.p + V3(0, bus ? 1.3f : 0.75f, 0) + qrot(q, bus ? V3(2.0f, 0, -2.5f) : V3(0, 0, -1.2f));
        G.cam.fov = 55;
        return;
    }
    if (!strcmp(g_opt.test, "crossing")) {
        v3 c = G.player.ch.pos;
        G.cam.pos = c + V3(14, 16, 22);
        G.cam.target = c + V3(-8, 0, -8);
        G.cam.fov = 60;
        return;
    }
    if (!strcmp(g_opt.test, "lineup")) {
        v3 c = G.player.ch.pos + V3(-0.75f, 1.2f, -4.0f);
        G.cam.pos = c + V3(0, 0.2f, -4.2f);
        if (test_flag("CLOSE")) { c = G.player.ch.pos + V3(-1.5f, 1.55f, -4.0f); G.cam.pos = c + V3(-1.0f, 0.1f, -1.6f); G.cam.target = c; G.cam.fov = 50; return; }
        if (test_flag("TOPDOWN")) { G.cam.pos = c + V3(0.01f, 7.0f, 0.0f); }
        G.cam.target = c;
        G.cam.fov = 55;
        return;
    }
    if (!strcmp(g_opt.test, "traffic")) {
        G.cam.pos = V3(512, 70, -80);
        G.cam.target = V3(512, 0, -128);
        G.cam.fov = 60;
    }
}

static void log_car_detail(int i) {
    Vehicle& v = g_veh[i];
    if (!v.active || v.aiEdge < 0) return;
    const RoadEdge& e = W.edges[v.aiEdge];
    TurnGeo g;
    ai_turn_geo(v, &g);
    log_msg("    c%d e%d(%s ax%d len%.0f) dir%d lane%d s=%.1f sEnd=%.1f next=%d pos=(%.1f %.1f) p0=(%.1f %.1f) p1=(%.1f %.1f) v=%.1f st=%.2f thr=%.2f brk=%.2f yaw=%.0f",
            i, v.aiEdge, e.grid ? "grid" : "rural", e.axis, e.length, v.aiDir, v.aiLane, v.aiS, g.sEnd, v.aiNext, v.rb.pos.x, v.rb.pos.z, g.p0.x, g.p0.z, g.p1.x, g.p1.z,
            len(v.rb.vel), v.inSteer, v.inThrottle, v.inBrake, yaw_of(qforward(v.rb.rot)) * RAD2DEG);
}
static void log_traffic() {
    int modes[8] = {0}, burning = 0, slipping = 0;
    for (int i = 0; i < MAX_VEHICLES; i++) {
        Vehicle& v = g_veh[i];
        if (!v.active) continue;
        modes[clampi(v.ai, 0, 7)]++;
        if (v.burnTime > 0) burning++;
        for (int k = 0; k < 4; k++) if (v.wheelContact[k] && v.wheelSlip[k] >= 0.5f) { slipping++; break; }
    }
    log_msg("  modes: none=%d traffic=%d police=%d parked=%d panic=%d heli=%d  burning=%d slipping=%d", modes[0], modes[1], modes[2], modes[3], modes[4], modes[5], burning, slipping);
    for (int i = 0; i < MAX_VEHICLES; i++) {
        Vehicle& v = g_veh[i];
        if (!v.active || v.ai != AI_TRAFFIC) continue;
        if (dist_xz(v.rb.pos, V3(512, 0, -128)) > 300) continue;
        float slip = 0;
        for (int k = 0; k < 4; k++) slip = maxf(slip, v.wheelSlip[k]);
        log_msg("  car %d edge %d s=%.1f pos=(%.0f %.0f) v=%.1f thr=%.2f brk=%.2f steer=%.2f slip=%.2f up=%.2f", i, v.aiEdge, v.aiS, v.rb.pos.x, v.rb.pos.z, len(v.rb.vel), v.inThrottle, v.inBrake, v.inSteer, slip, qup(v.rb.rot).y);
    }
}

static void log_test_state() {
    Player& p = G.player;
    if (p.vehicle >= 0) {
        Vehicle& v = g_veh[p.vehicle];
        v3 f = qforward(v.rb.rot), u = qup(v.rb.rot);
        log_msg("t=%.1f veh=%s pos=(%.1f %.1f %.1f) speed=%.1f km/h up.y=%.2f fwd=(%.2f %.2f %.2f) wheels=%d health=%.0f",
                g_testT, vdef(&v).name, v.rb.pos.x, v.rb.pos.y, v.rb.pos.z, len(v.rb.vel) * 3.6f, u.y, f.x, f.y, f.z, v.groundedWheels, v.health);
    } else {
        log_msg("t=%.1f foot pos=(%.1f %.1f %.1f) state=%d", g_testT, p.ch.pos.x, p.ch.pos.y, p.ch.pos.z, p.ch.state);
    }
    int nv = 0, np = 0;
    for (int i = 0; i < MAX_VEHICLES; i++) nv += g_veh[i].active;
    for (int i = 0; i < MAX_PEDS; i++) np += g_peds[i].active;
    log_msg("   vehicles=%d peds=%d particles=%d", nv, np, g_partCount);
}

// ---------------------------------------------------------------------
//  Main
// ---------------------------------------------------------------------
int game_main(int argc, char** argv) {
    g_argc = argc;
    g_argv = argv;
    parse_options(argc, argv, &g_opt);
    char logPath[1200];
    snprintf(logPath, sizeof(logPath), "%slog.txt", plat_data_dir());
    g_logFile = fopen(logPath, "w");
    log_msg("NEON PALMS starting (version %s, build %d)", NP_VERSION_NAME, NP_BUILD);
    memset(&G, 0, sizeof(G));
    G.testMode = g_opt.test != 0 || g_opt.shot != 0;
    game_load();
    settings_table_build();
    updater_cleanup();
    if (G.settings.autoUpdate && !G.testMode && !getenv("NEONPALMS_NO_UPDATE")) updater_start(false);
    if (g_opt.hours >= 0) G.hours = g_opt.hours;
    bool fullscreen = g_opt.fullscreen || G.settings.fullscreen;
    plat_init("NEON PALMS", g_opt.width, g_opt.height, fullscreen);
    if (!gl_load_functions()) plat_fatal("Your graphics driver does not support OpenGL 3.3.\nPlease update your graphics drivers.");
    log_msg("GL: %s | %s", glGetString(GL_VERSION), glGetString(GL_RENDERER));
    plat_set_vsync(G.settings.vsync);

    // loading screen
    glClearColor(0.08f, 0.02f, 0.12f, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    plat_swap();

    vehicle_defs_init();
    world_generate(1337);
    meshes_init();
    build_vehicle_meshes();
    weapon_defs_init();
    build_extra_meshes();
    renderer_init();
    sky_init();
    world_gfx_init();
    ui_init();
    collectibles_init();
    pickups_init();
    crowd_init();
    story_init();
    shops_init();
    races_init();
    if (!g_opt.noAudio) audio_init();
    G.daySpeed = 1.0f / 60.0f;   // one game hour per real minute
    G.timeScale = 1.0f;
    G.settings.resScale = clampf(G.settings.resScale, 0.5f, 1.0f);
    G.dynScale = 1.0f;
    G.scaleTimer = -2.0f;   // ignore start-up hitches
    weather_set(0);
    G.weather.cloud = 0.35f;
    if (g_opt.weather > 0) {
        weather_set(g_opt.weather);
        G.weather.cloud = G.weather.cloudTarget;
        G.weather.rain = G.weather.rainTarget;
        G.weather.wetness = G.weather.rain > 0.1f ? 1.0f : 0.0f;
    }
    if (g_opt.cloud >= 0) { G.weather.cloud = G.weather.cloudTarget = g_opt.cloud; }
    g_wanted.heli = -1;
    for (int i = 0; i < 512; i++) g_spawnVeh[i] = 0;
    G.st = &G.save.stats;
    G.hero = clampi(G.save.hero, 0, NUM_HEROES - 1);
    player_spawn(W.playerStart, W.playerStartYaw);
    {
        // weapons from the save (first start: a pistol)
        Player& p = G.player;
        player_weapons_reset();
        if (G.save.weaponsOwned == 0) give_weapon(WP_PISTOL, 45);
        else {
            p.owned = G.save.weaponsOwned;
            for (int w = 0; w < WP_COUNT; w++) {
                int total = G.save.ammo[w];
                p.clip[w] = mini(total, WDEF[w].clip);
                p.ammo[w] = total - p.clip[w];
            }
            p.weapon = WP_FIST;
            for (int w = WP_COUNT - 1; w > 0; w--) if (has_weapon(w) && w >= WP_PISTOL && w <= WP_RIFLE) { p.weapon = w; break; }
        }
        p.ch.weapon = p.weapon;
    }
    G.lastDistrict = -1;
    G.mode = (g_opt.shot || g_opt.test) ? GM_PLAY : GM_TITLE;
    G.cam.fov = G.settings.fov;
    sky_update(G.hours, 50, 0, SKY_H, 0.6f);
    sky_upload();
    update_exposure(0, 1.0f);
    log_msg("init done %.2fs", plat_time());

    double last = plat_time();
    double fpsT = last;
    int fpsFrames = 0;
    int frame = 0;
    float logT = 0;
    while (!g_in.quit) {
        plat_poll();
        double now = plat_time();
        float dt = (float)(now - last);
        last = now;
        if (g_opt.shot || g_opt.test) dt = 1.0f / 60.0f;
        if (dt > 0.1f) dt = 0.1f;
        fpsFrames++;
        if (now - fpsT > 0.5) { G.fps = (float)(fpsFrames / (now - fpsT)); fpsFrames = 0; fpsT = now; }
        if (!menus_input()) break;
        // auto-pause when the window loses focus
        if (!g_in.focused && !g_opt.test && !g_opt.shot) {
            if (G.mode == GM_PLAY) { G.mode = GM_PAUSE; G.menuSel = 0; plat_capture_mouse(false); }
            plat_sleep_ms(30);
        }
        if (g_opt.test && G.mode != GM_PLAY && G.mode != GM_WASTED) test_scenario(dt);
        if (G.mode == GM_TITLE) {
            title_camera(dt);
            G.time += dt;
            G.hours = 17.4f;
            g_waveTime = G.time;
            particles_update(dt);
            population_update(dt, V3(1150, 0, 150));
        } else if (G.mode == GM_PLAY || G.mode == GM_WASTED) {
            // dynamic resolution: keep the frame rate up on slower GPUs
            if (!g_opt.test && !g_opt.shot && G.settings.autoRes) {
                G.frameAvg = lerpf(G.frameAvg > 0 ? G.frameAvg : dt, dt, 0.05f);
                G.scaleTimer += dt;
                G.scaleBlock -= dt;
                if (G.scaleTimer > 1.5f) {
                    if (G.frameAvg > 0.026f && G.dynScale > 0.55f && G.scaleBlock <= 0) {
                        if (G.scaleRef > 0 && G.frameAvg > G.scaleRef * 0.93f) {
                            // the last step didn't help: we're CPU-bound, so undo it and wait
                            G.dynScale = minf(1.0f, G.dynScale + 0.08f);
                            G.scaleBlock = 20.0f;
                            G.scaleRef = 0;
                        } else {
                            G.scaleRef = G.frameAvg;
                            G.dynScale -= 0.08f;
                        }
                        G.scaleTimer = 0;
                    } else if (G.frameAvg < 0.0185f && G.dynScale < 1.0f && G.scaleTimer > 6.0f) {
                        G.dynScale = minf(1.0f, G.dynScale + 0.05f);
                        G.scaleTimer = 0;
                        G.scaleRef = 0;
                    } else if (G.frameAvg <= 0.026f) {
                        G.scaleRef = 0;
                    }
                }
            }
            test_scenario(dt);
            if (cutscene_active()) {
                // the player can only skip during a cutscene
                bool skip = keyp(KEY_ENTER) || keyp(KEY_SPACE) || padp(PAD_A);
                memset(g_in.down, 0, sizeof(g_in.down));
                memset(g_in.pressed, 0, sizeof(g_in.pressed));
                memset(g_in.mdown, 0, sizeof(g_in.mdown));
                memset(g_in.mpressed, 0, sizeof(g_in.mpressed));
                g_in.mdx = g_in.mdy = 0;
                memset(g_in.pdown, 0, sizeof(g_in.pdown));
                memset(g_in.ppressed, 0, sizeof(g_in.ppressed));
                g_in.lx = g_in.ly = g_in.rx = g_in.ry = g_in.lt = g_in.rt = 0;
                if (skip) g_in.pressed[KEY_ENTER] = 1;
            }
            double t0 = plat_time();
            game_update(dt);
            camera_update(dt);
            if (cutscene_active()) cutscene_camera();
            test_camera_override();
            g_simTime += plat_time() - t0;
            g_lastSimMs = (plat_time() - t0) * 1000.0;
        } else if (G.mode == GM_SHOP) {
            shop_camera();
        } else {
            // paused: keep the camera still, but let the radio play
        }
        audio_update(dt);
        game_render(dt);
        render_ui();
        frame++;
        if (g_opt.test) {
            logT += dt;
            g_simFrames++;
            if (logT >= 1.0f) {
                logT = 0;
                log_test_state();
                log_msg("   sim cpu %.2f ms/frame", g_simTime * 1000.0 / maxi(g_simFrames, 1));
                g_simTime = 0;
                g_simFrames = 0;
                if (!strcmp(g_opt.test, "traffic")) log_traffic();
                if (!strcmp(g_opt.test, "stunt")) log_msg("  stunt active=%d air=%.2f money=%d timescale=%.2f", g_stunt.active, g_stunt.air, G.money, G.timeScale);
                if (!strcmp(g_opt.test, "beachlife") || !strcmp(g_opt.test, "crossing")) {
                    int acts[10] = {0}, waiting = 0, crossing = 0, n = 0;
                    for (int i = 0; i < MAX_PEDS; i++) {
                        Ped& q = g_peds[i];
                        if (!q.active) continue;
                        n++;
                        acts[clampi(q.act, 0, 9)]++;
                        if (q.act == ACT_SIDEWALK && q.navState == 1) waiting++;
                        if (q.act == ACT_SIDEWALK && q.navState == 2) crossing++;
                    }
                    log_msg("  crowd peds=%d wander=%d sidewalk=%d sit=%d lie=%d chat=%d swim=%d volley=%d dance=%d jog=%d work=%d waiting=%d crossing=%d",
                            n, acts[0], acts[1], acts[2], acts[3], acts[4], acts[5], acts[6], acts[7], acts[8], acts[9], waiting, crossing);
                }
                if (!strcmp(g_opt.test, "gps")) log_msg("  gps active=%d n=%d len=%.0f first=(%.0f %.0f) last=(%.0f %.0f)", (int)g_gps.active, g_gps.n, g_gps.length,
                    g_gps.n ? g_gps.pts[0].x : 0.0f, g_gps.n ? g_gps.pts[0].z : 0.0f, g_gps.n ? g_gps.pts[g_gps.n - 1].x : 0.0f, g_gps.n ? g_gps.pts[g_gps.n - 1].z : 0.0f);
                if (!strcmp(g_opt.test, "mission2") || !strcmp(g_opt.test, "mission1") || (g_opt.test[0] == 'm' && g_opt.test[1] >= '3' && g_opt.test[1] <= '9' && !g_opt.test[2]))
                    log_msg("  mission state=%d step=%d obj='%s' alive=%d money=%d storyStep=%d line=%d cut=%d", g_m.state, g_m.step, g_m.objective, group_alive(1), G.money, G.save.storyStep, g_lineCount, (int)cutscene_active());
                if (!strcmp(g_opt.test, "combat")) {
                    int alive = group_alive(1), buddy = -1;
                    for (int i = 0; i < MAX_PEDS; i++) if (g_peds[i].active && g_peds[i].faction == FAC_BUDDY) buddy = i;
                    log_msg("  combat enemies=%d hp=%.0f armor=%.0f w=%d clip=%d ammo=%d kills=%d shots=%d buddyHp=%.0f wanted=%d reload=%.2f cd=%.2f aim=%d state=%d mode=%d", alive, G.player.ch.health, G.player.ch.armor,
                            G.player.weapon, G.player.clip[G.player.weapon], G.player.ammo[G.player.weapon], G.st->gangKills, G.st->shotsFired, buddy >= 0 ? g_peds[buddy].ch.health : -1.0f, g_wanted.stars,
                            G.player.reloadT, G.player.shootCd, (int)G.player.aiming, G.player.ch.state, G.mode);
                }
                if (!strcmp(g_opt.test, "taxi")) log_msg("  taxi active=%d stage=%d fares=%d earned=%d money=%d timer=%.0f", g_taxi.active, g_taxi.stage, g_taxi.fares, g_taxi.earned, G.money, g_taxi.timer);
                if (!strcmp(g_opt.test, "wanted")) {
                    for (int i = 0; i < MAX_VEHICLES; i++) {
                        Vehicle& v = g_veh[i];
                        if (!v.active || (v.ai != AI_POLICE && v.ai != AI_POLICE_HELI)) continue;
                        v3 pp = G.player.vehicle >= 0 ? g_veh[G.player.vehicle].rb.pos : G.player.ch.pos;
                        log_msg("  cop %d %s dist=%.0f v=%.1f siren=%d edge=%d wrecked=%d", i, v.ai == AI_POLICE_HELI ? "HELI" : "car", dist(v.rb.pos, pp), len(v.rb.vel), v.siren, v.aiEdge, v.wrecked);
                    }
                    log_msg("  stars=%d lost=%.1f arrest=%.1f health=%.0f", g_wanted.stars, g_wanted.lostTimer, g_wanted.arrestTimer, G.player.ch.health);
                }
            }
            static float detT = 0;
            detT += dt;
            if (!strcmp(g_opt.test, "traffic") && detT > 0.25f) { detT = 0; log_car_detail(0); }
        }
        if (g_opt.test && !g_opt.shot && g_opt.frames > 0 && frame >= g_opt.frames) break;
        if (g_opt.shot && frame >= maxi(g_opt.frames, 3)) {
            glFinish();
            save_screenshot(g_opt.shot);
            log_msg("saved %s (draw calls %d)", g_opt.shot, g_drawCalls);
            break;
        }
        plat_swap();
        GLenum err = glGetError();
        if (err && frame < 10) log_msg("GL error 0x%x (frame %d)", err, frame);
        if (err) g_audit.glErrors++;
        if (g_opt.report) audit_frame((float)((plat_time() - now) * 1000.0), (float)g_lastSimMs, dt);
        // optional frame rate cap (when VSync is off)
        if (!G.settings.vsync && G.settings.fpsLimit > 0 && !G.testMode) {
            static const float caps[5] = {0, 30, 60, 120, 144};
            double target = 1.0 / caps[clampi(G.settings.fpsLimit, 1, 4)];
            double spent = plat_time() - now;
            if (spent < target - 0.002) plat_sleep_ms((int)((target - spent) * 1000.0) - 1);
        }
    }
    audit_write();
    game_save();
    plat_shutdown();
    return 0;
}
