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
};

static Options g_opt;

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
    if (arrested) { add_money(-300); p.ammo = 0; }
    else add_money(-200);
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
        bool directTest = g_opt.test && strcmp(g_opt.test, "walk") != 0 && strcmp(g_opt.test, "para") != 0 && strcmp(g_opt.test, "swim") != 0;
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
        }
    } else {
        player_update_on_foot(dt);
    }
    v3 pp = p.vehicle >= 0 ? g_veh[p.vehicle].rb.pos : p.ch.pos;

    // ---- world ----
    v3 cf = norm(G.cam.target - G.cam.pos);
    g_camFwdFlat = cf;
    population_update(dt, pp);
    peds_update(dt, pp);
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
    if (G.autosaveTimer > 60.0f) { G.autosaveTimer = 0; game_save(); }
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
    rp.speedFx = clampf((speed - 45.0f) / 60.0f, 0.0f, 0.6f);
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
    update_exposure(dtReal, 1.0f - 0.35f * rp.cloudDark - 0.15f * G.weather.rain);
    dyn_clear();
    submit_world_dynamic(cam.pos, G.time);
    render_scene(rp);
}

static void render_ui() {
    ui_begin();
    switch (G.mode) {
        case GM_TITLE: title_draw(); break;
        case GM_PLAY: hud_draw(); break;
        case GM_PAUSE: hud_draw(); pause_draw(); break;
        case GM_MAP: map_screen_draw(); break;
        case GM_PHONE: hud_draw(); phone_draw(); break;
        case GM_HELP: help_draw(); break;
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
            if (keyp(KEY_ENTER) || keyp(KEY_SPACE) || padp(PAD_A) || padp(PAD_START) || g_in.mpressed[0]) {
                G.mode = GM_PLAY;
                plat_capture_mouse(true);
                msg_big("ISLA BRAVA", 3.0f, rgba8(255, 90, 200, 255));
                msg_sub("Press F1 for controls. Steal a car, hit the beach, fly a jet.", 7.0f);
                audio_play_2d(SND_JINGLE, 0.6f);
            }
            if (keyp(KEY_ESCAPE)) return false;
            break;
        case GM_PLAY:
            if (keyp(KEY_ESCAPE) || padp(PAD_START)) { G.mode = GM_PAUSE; G.menuSel = 0; plat_capture_mouse(false); }
            else if (keyp(KEY_M) || padp(PAD_BACK)) { G.mode = GM_MAP; G.mapZoom = 1; G.mapCenter = V2(0, 0); plat_capture_mouse(false); }
            else if (keyp(KEY_TAB) || padp(PAD_UP)) { G.mode = GM_PHONE; G.menuSel = 0; plat_capture_mouse(false); }
            else if (keyp(KEY_F1)) { G.mode = GM_HELP; plat_capture_mouse(false); }
            break;
        case GM_PAUSE: {
            int n = ARRAY_COUNT(PAUSE_ITEMS);
            {
                float sc = g_in.height / 1080.0f;
                int hover = (int)floorf((g_in.my - (230 * sc - 34 * sc)) / (48 * sc));
                bool inside = fabsf(g_in.mx - g_in.width * 0.5f) < 260 * sc && hover >= 0 && hover < n;
                static int lastMx = -1, lastMy = -1;
                if (inside && (g_in.mx != lastMx || g_in.my != lastMy)) G.menuSel = hover;
                lastMx = g_in.mx; lastMy = g_in.my;
                if (inside && g_in.mpressed[0]) g_in.pressed[KEY_ENTER] = 1;
            }
            if (menu_up()) { G.menuSel = (G.menuSel + n - 1) % n; audio_play_2d(SND_BLIP, 0.4f); }
            if (menu_down()) { G.menuSel = (G.menuSel + 1) % n; audio_play_2d(SND_BLIP, 0.4f); }
            int dir = menu_right() ? 1 : (menu_left() ? -1 : 0);
            Settings& s = G.settings;
            bool ok = menu_ok();
            if (dir || ok) {
                int d = dir ? dir : 1;
                switch (G.menuSel) {
                    case 4: s.mouseSens = clampf(s.mouseSens + 0.1f * d, 0.2f, 3.0f); break;
                    case 5: s.invertY = !s.invertY; break;
                    case 6: s.fov = clampf(s.fov + 5 * d, 55, 100); break;
                    case 7: s.volume = clampf(s.volume + 0.1f * d, 0, 1); break;
                    case 8: s.music = clampf(s.music + 0.1f * d, 0, 1); break;
                    case 9: s.shadows = !s.shadows; break;
                    case 10:
                        // cycle: Auto -> 100% -> 90% ... -> 50% -> Auto
                        if (s.autoRes) { s.autoRes = false; s.resScale = d > 0 ? 1.0f : 0.5f; }
                        else {
                            float ns = s.resScale - 0.1f * d;
                            if (ns > 1.001f || ns < 0.499f) s.autoRes = true;
                            else s.resScale = clampf(ns, 0.5f, 1.0f);
                        }
                        break;
                    case 11: s.vsync = !s.vsync; apply_settings(); break;
                    case 12: plat_set_fullscreen(!plat_is_fullscreen()); break;
                    default: break;
                }
            }
            if (ok) {
                switch (G.menuSel) {
                    case 0: G.mode = GM_PLAY; plat_capture_mouse(true); break;
                    case 1: G.mode = GM_MAP; G.mapZoom = 1; G.mapCenter = V2(0, 0); break;
                    case 2: G.mode = GM_PHONE; G.menuSel = 0; break;
                    case 3: G.mode = GM_HELP; break;
                    case 13: game_save(); return false;
                    default: break;
                }
            }
            if (menu_back()) { G.mode = GM_PLAY; plat_capture_mouse(true); }
        } break;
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
            if (keyp(KEY_TAB) || menu_back()) { G.mode = GM_PLAY; plat_capture_mouse(true); }
            break;
        case GM_HELP:
            if (keyp(KEY_F1) || menu_back() || menu_ok()) { G.mode = GM_PLAY; plat_capture_mouse(true); }
            break;
        default: break;
    }
    if (keyp(KEY_F11)) plat_set_fullscreen(!plat_is_fullscreen());
    if (keyp(KEY_F3)) G.showFps = !G.showFps;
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
static float g_testT;
static double g_simTime;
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
    } else if (!strcmp(t, "title")) {
        G.mode = GM_TITLE;
    } else if (!strcmp(t, "pause")) {
        if (g_testT < 0.05f) { G.mode = GM_PAUSE; G.menuSel = 4; }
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
    if (!strcmp(g_opt.test, "view") && g_opt.haveCam) {
        G.cam.pos = g_opt.camPos;
        v3 f = V3(-sinf(g_opt.camYaw) * cosf(g_opt.camPitch), sinf(g_opt.camPitch), -cosf(g_opt.camYaw) * cosf(g_opt.camPitch));
        G.cam.target = g_opt.camPos + f * 50.0f;
        G.cam.fov = 65;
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
    parse_options(argc, argv, &g_opt);
    char logPath[1200];
    snprintf(logPath, sizeof(logPath), "%slog.txt", plat_data_dir());
    g_logFile = fopen(logPath, "w");
    log_msg("NEON PALMS starting");
    memset(&G, 0, sizeof(G));
    game_load();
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
    renderer_init();
    sky_init();
    world_gfx_init();
    ui_init();
    collectibles_init();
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
    player_spawn(W.playerStart, W.playerStartYaw);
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
            double t0 = plat_time();
            game_update(dt);
            camera_update(dt);
            test_camera_override();
            g_simTime += plat_time() - t0;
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
        if (g_opt.shot && frame >= maxi(g_opt.frames, 3)) {
            glFinish();
            save_screenshot(g_opt.shot);
            log_msg("saved %s (draw calls %d)", g_opt.shot, g_drawCalls);
            break;
        }
        plat_swap();
        GLenum err = glGetError();
        if (err && frame < 10) log_msg("GL error 0x%x (frame %d)", err, frame);
    }
    game_save();
    plat_shutdown();
    return 0;
}
