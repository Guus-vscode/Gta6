// =====================================================================
//  NEON PALMS - hud.cpp
//  HUD (minimap, wanted stars, money, speedometer, messages), full map,
//  title screen, pause menu, phone menu and help screen.
// =====================================================================

static const u32 COL_WHITE = 0xFFFFFFFF;
static inline u32 C(int r, int g, int b, int a = 255) { return rgba8(r, g, b, a); }

static v2 world_to_map_uv(v3 p) { return V2((p.x + WORLD_HALF) / WORLD_SIZE, (p.z + WORLD_HALF) / WORLD_SIZE); }

static void draw_blip(float x, float y, float r, u32 col, int shape) {
    if (shape == 0) ui_circle(x, y, r, col, 12);
    else if (shape == 1) { ui_rect(x - r, y - r, r * 2, r * 2, col); }
    else if (shape == 2) ui_star(x, y, r * 1.3f, col);
}

static void minimap_draw() {
    float s = g_ui.scale;
    float R = 125.0f * s;
    float cx = 40.0f * s + R, cy = g_ui.h - 40.0f * s - R;
    Player& p = G.player;
    v3 pp = p.vehicle >= 0 ? g_veh[p.vehicle].rb.pos : p.ch.pos;
    float speed = p.vehicle >= 0 ? len(g_veh[p.vehicle].rb.vel) : 0;
    bool air = p.vehicle >= 0 && (vdef(&g_veh[p.vehicle]).cls == VC_HELI || vdef(&g_veh[p.vehicle]).cls == VC_PLANE);
    float range = 160.0f + clampf(speed * 4.0f, 0.0f, 250.0f) + (air ? 350.0f : 0.0f);  // meters from center to edge
    float uvR = range / WORLD_SIZE;
    float rot = G.cam.yaw;
    // backdrop
    ui_circle(cx, cy, R + 5 * s, C(10, 12, 20, 200), 40);
    ui_map_circle(cx, cy, R, world_to_map_uv(pp), uvR, -rot, C(255, 255, 255, 235));
    ui_ring(cx, cy, R, R + 4 * s, C(255, 255, 255, 120), 48);
    auto toScreen = [&](v3 w, float* sx, float* sy) {
        v3 d = w - pp;
        float c = cosf(rot), sn = sinf(rot);
        float x = d.x * c - d.z * sn, z = d.x * sn + d.z * c;
        *sx = cx + x / range * R;
        *sy = cy + z / range * R;
        float dx = *sx - cx, dy = *sy - cy;
        float l = sqrtf(dx * dx + dy * dy);
        if (l > R - 6 * s) { *sx = cx + dx / l * (R - 6 * s); *sy = cy + dy / l * (R - 6 * s); return false; }
        return true;
    };
    float bx, by;
    // police
    for (int i = 0; i < MAX_VEHICLES; i++) {
        Vehicle& v = g_veh[i];
        if (!v.active || (v.ai != AI_POLICE && v.ai != AI_POLICE_HELI) || v.wrecked) continue;
        if (dist_xz(v.rb.pos, pp) > range * 1.4f) continue;
        toScreen(v.rb.pos, &bx, &by);
        bool red = fmodf(G.time * 4.0f, 1.0f) < 0.5f;
        draw_blip(bx, by, 5 * s, g_wanted.stars > 0 ? (red ? C(255, 50, 50) : C(60, 90, 255)) : C(90, 130, 255), 0);
    }
    // race checkpoint / markers
    if (g_rs.race >= 0) {
        Race& r = g_races[g_rs.race];
        toScreen(r.cp[g_rs.next], &bx, &by);
        draw_blip(bx, by, 7 * s, C(255, 210, 40), 0);
    } else {
        for (int i = 0; i < g_nRaces; i++) {
            v3 m = race_marker_pos(i);
            if (dist_xz(m, pp) > range * 1.6f) continue;
            toScreen(m, &bx, &by);
            draw_blip(bx, by, 6 * s, C(60, 220, 255), 1);
        }
    }
    if (G.hasWaypoint) {
        toScreen(G.waypoint, &bx, &by);
        draw_blip(bx, by, 7 * s, C(255, 80, 200), 2);
    }
    if (g_taxi.active) {
        toScreen(g_taxi.stage == 0 ? g_taxi.pickup : g_taxi.dest, &bx, &by);
        draw_blip(bx, by, 7 * s, C(255, 210, 40), g_taxi.stage == 0 ? 0 : 1);
    }
    // north marker
    {
        v3 n = pp + V3(0, 0, -range * 2);
        toScreen(n, &bx, &by);
        ui_circle(bx, by, 10 * s, C(20, 20, 30, 220), 16);
        ui_text(bx, by + 7 * s, 18 * s, "N", C(255, 255, 255), ALIGN_CENTER);
    }
    // player arrow
    float pyaw = p.vehicle >= 0 ? yaw_of(qforward(g_veh[p.vehicle].rb.rot)) : p.ch.yaw;
    float a = -(pyaw - rot) - PI * 0.5f;
    float ar = 10 * s;
    v2 tip = V2(cx + cosf(a) * ar * 1.3f, cy + sinf(a) * ar * 1.3f);
    v2 l = V2(cx + cosf(a + 2.4f) * ar, cy + sinf(a + 2.4f) * ar);
    v2 r = V2(cx + cosf(a - 2.4f) * ar, cy + sinf(a - 2.4f) * ar);
    ui_tri(tip, l, V2(cx, cy), C(255, 255, 255));
    ui_tri(tip, V2(cx, cy), r, C(255, 255, 255));
    // health bar under the map
    float hw = R * 2, hy = cy + R + 12 * s;
    float hp = clampf(p.ch.health / 100.0f, 0, 1);
    ui_rect(cx - R, hy, hw, 9 * s, C(0, 0, 0, 160));
    ui_rect(cx - R, hy, hw * hp, 9 * s, hp > 0.3f ? C(80, 220, 120, 230) : C(255, 60, 60, 230));
    if (p.vehicle >= 0) {
        float vh = clampf(g_veh[p.vehicle].health / 1000.0f, 0, 1);
        ui_rect(cx - R, hy + 12 * s, hw, 5 * s, C(0, 0, 0, 160));
        ui_rect(cx - R, hy + 12 * s, hw * vh, 5 * s, C(90, 160, 255, 220));
    }
}

// radial weapon selector (hold TAB / LB)
static void weapon_wheel_draw() {
    Player& p = G.player;
    if (!p.wheelOpen) return;
    float s = g_ui.scale;
    float cx = g_ui.w * 0.5f, cy = g_ui.h * 0.5f;
    float R0 = 120 * s, R1 = 300 * s;
    ui_circle(cx, cy, R1 + 16 * s, C(0, 0, 0, 120), 48);
    for (int i = 0; i < 8; i++) {
        int w = WHEEL_SLOTS[i];
        if (w == WP_BAT && !has_weapon(WP_BAT)) w = WP_FIST;
        bool owned = has_weapon(w);
        bool sel = p.wheelSel == i;
        float a0 = -PI * 0.5f + (i - 0.5f) * (TAU / 8) + 0.02f, a1 = a0 + TAU / 8 - 0.04f;
        ui_ring(cx, cy, R0, R1, sel ? C(255, 90, 180, 220) : C(20, 20, 35, owned ? 210 : 140), 10, a0, a1);
        float am = (a0 + a1) * 0.5f, rm = (R0 + R1) * 0.5f;
        float tx = cx + cosf(am) * rm, ty = cy + sinf(am) * rm;
        u32 tc = owned ? (sel ? C(255, 255, 255) : C(230, 230, 240)) : C(120, 120, 130);
        ui_text(tx, ty - 2 * s, 22 * s, WDEF[w].name, tc, ALIGN_CENTER);
        if (owned && WDEF[w].clip > 0) {
            char buf[32];
            snprintf(buf, sizeof(buf), "%d", weapon_total_ammo(w));
            ui_text(tx, ty + 26 * s, 20 * s, buf, sel ? C(255, 255, 255) : C(61, 225, 220), ALIGN_CENTER);
        }
    }
    int cw = WHEEL_SLOTS[p.wheelSel];
    if (cw == WP_BAT && !has_weapon(WP_BAT)) cw = WP_FIST;
    ui_circle(cx, cy, R0 - 8 * s, C(10, 10, 20, 230), 40);
    ui_text(cx, cy + 8 * s, 26 * s, has_weapon(cw) ? WDEF[cw].name : "-", C(255, 255, 255), ALIGN_CENTER);
}

static void hud_draw() {
    if (!G.settings.hud) return;
    float s = g_ui.scale;
    float W_ = g_ui.w, H_ = g_ui.h;
    Player& p = G.player;
    minimap_draw();
    // money + time + stars (top right)
    G.moneyDisplay = approach_exp(G.moneyDisplay, (float)G.money, 6.0f, 1.0f / 60.0f);
    if (fabsf(G.moneyDisplay - G.money) < 1) G.moneyDisplay = (float)G.money;
    char buf[128];
    snprintf(buf, sizeof(buf), "$%d", (int)(G.moneyDisplay + 0.5f));
    ui_text_shadow(W_ - 40 * s, 70 * s, 46 * s, buf, C(120, 255, 150), ALIGN_RIGHT, 0.15f);
    int hh = (int)G.hours, mm = (int)((G.hours - hh) * 60);
    snprintf(buf, sizeof(buf), "%02d:%02d", hh, mm);
    ui_text_shadow(W_ - 40 * s, 115 * s, 30 * s, buf, C(255, 255, 255, 230), ALIGN_RIGHT);
    for (int i = 0; i < 5; i++) {
        float x = W_ - 52 * s - (4 - i) * 38 * s, y = 150 * s;
        bool on = i < g_wanted.stars;
        bool flash = g_wanted.flash > 0 && fmodf(g_wanted.flash * 6, 1.0f) < 0.5f;
        ui_star(x + 1.5f * s, y + 1.5f * s, 15 * s, C(0, 0, 0, 120));
        ui_star(x, y, 15 * s, on ? (flash ? C(255, 255, 255) : C(255, 205, 40)) : C(255, 255, 255, 40));
    }
    // ammo
    if (p.vehicle < 0 && p.weapon != WP_FIST) {
        const WeaponDef& wd = WDEF[p.weapon];
        if (wd.clip > 0) snprintf(buf, sizeof(buf), "%s  %d / %d", wd.name, p.clip[p.weapon], p.ammo[p.weapon]);
        else snprintf(buf, sizeof(buf), "%s", wd.name);
        ui_text_shadow(W_ - 40 * s, 200 * s, 22 * s, buf, C(255, 255, 255, 200), ALIGN_RIGHT);
    }
    // vehicle gauges (bottom right)
    if (p.vehicle >= 0) {
        Vehicle& v = g_veh[p.vehicle];
        const VehicleDef& d = vdef(&v);
        float kmh = len(v.rb.vel) * 3.6f;
        snprintf(buf, sizeof(buf), "%d", (int)kmh);
        ui_text_shadow(W_ - 120 * s, H_ - 60 * s, 84 * s, buf, C(255, 255, 255), ALIGN_RIGHT, 0.15f);
        ui_text_shadow(W_ - 40 * s, H_ - 62 * s, 26 * s, "km/h", C(255, 255, 255, 200), ALIGN_RIGHT);
        ui_text_shadow(W_ - 40 * s, H_ - 150 * s, 22 * s, d.name, C(255, 120, 200), ALIGN_RIGHT);
        if (d.cls == VC_PLANE || d.cls == VC_HELI) {
            float alt = v.rb.pos.y - maxf(terrain_height(v.rb.pos.x, v.rb.pos.z), 0.0f);
            snprintf(buf, sizeof(buf), "ALT %d m", (int)alt);
            ui_text_shadow(W_ - 40 * s, H_ - 180 * s, 24 * s, buf, C(160, 230, 255), ALIGN_RIGHT);
            if (d.cls == VC_PLANE) {
                snprintf(buf, sizeof(buf), "THR %d%%", (int)(v.throttleLevel * 100));
                ui_text_shadow(W_ - 40 * s, H_ - 208 * s, 24 * s, buf, C(160, 230, 255), ALIGN_RIGHT);
                // stall warning
                v3 f = qforward(v.rb.rot);
                if (len(v.rb.vel) < 28 && v.groundedWheels == 0 && fmodf(G.time * 3, 1) < 0.6f)
                    ui_text_shadow(W_ * 0.5f, H_ * 0.3f, 40 * s, "STALL", C(255, 80, 60), ALIGN_CENTER);
                (void)f;
            } else {
                // artificial horizon hint
                float pitch = asinf(clampf(qforward(v.rb.rot).y, -1, 1)) * RAD2DEG;
                snprintf(buf, sizeof(buf), "PITCH %+d", (int)pitch);
                ui_text_shadow(W_ - 40 * s, H_ - 208 * s, 22 * s, buf, C(160, 230, 255, 200), ALIGN_RIGHT);
            }
        } else if (d.cls == VC_CAR) {
            float rpmf = clampf((v.rpm - 800) / 6000.0f, 0, 1);
            float bw = 200 * s;
            ui_rect(W_ - 40 * s - bw, H_ - 135 * s, bw, 8 * s, C(0, 0, 0, 140));
            ui_rect(W_ - 40 * s - bw, H_ - 135 * s, bw * rpmf, 8 * s, rpmf > 0.85f ? C(255, 70, 70) : C(255, 120, 220));
            snprintf(buf, sizeof(buf), "%d", v.gear);
            ui_text_shadow(W_ - 40 * s - bw - 12 * s, H_ - 124 * s, 24 * s, buf, C(255, 255, 255), ALIGN_RIGHT);
        }
        if (G.stationTimer > 0 && G.mode == GM_PLAY) {
            float a = clampf(G.stationTimer, 0, 1);
            ui_text_shadow(W_ * 0.5f, 70 * s, 34 * s, RADIO_NAMES[G.station], C(255, 110, 220, (int)(255 * a)), ALIGN_CENTER, 0.12f);
        }
    } else if (p.aiming && p.weapon == WP_SNIPER) {
        // scope
        float cx = W_ * 0.5f, cy = H_ * 0.5f, r = H_ * 0.42f;
        ui_ring(cx, cy, r, maxf(W_, H_), C(0, 0, 0, 255), 64);
        ui_rect(cx - r, cy - 1 * s, r * 2, 2 * s, C(0, 0, 0, 230));
        ui_rect(cx - 1 * s, cy - r, 2 * s, r * 2, C(0, 0, 0, 230));
        ui_circle(cx, cy, 3 * s, G.hitMarker > 0 ? C(255, 60, 60) : C(255, 40, 40, 230), 12);
    } else if (p.aiming && G.settings.crosshair > 0) {
        float cx = W_ * 0.5f, cy = H_ * 0.5f;
        u32 cc = G.hitMarker > 0 ? C(255, 60, 60) : C(255, 255, 255, 220);
        if (G.settings.crosshair == 1) ui_circle(cx, cy, 3 * s, cc, 12);
        else {
            float gap = 4 * s + (p.weapon == WP_SHOTGUN ? 10 * s : 0) + p.ch.recoil * 6 * s;
            ui_rect(cx - 8 * s - gap, cy - 1 * s, 8 * s, 2 * s, cc);
            ui_rect(cx + gap, cy - 1 * s, 8 * s, 2 * s, cc);
            ui_rect(cx - 1 * s, cy - 8 * s - gap, 2 * s, 8 * s, cc);
            ui_rect(cx - 1 * s, cy + gap, 2 * s, 8 * s, cc);
        }
    }
    if (p.vehicle >= 0 && (vdef(&g_veh[p.vehicle]).cls == VC_HELI || g_veh[p.vehicle].type == VT_JET)) {
        float cx = W_ * 0.5f, cy = H_ * 0.5f;
        ui_ring(cx, cy, 14 * s, 16 * s, C(255, 255, 255, 120), 24);
    }
    // race HUD
    if (g_rs.race >= 0) {
        Race& r = g_races[g_rs.race];
        snprintf(buf, sizeof(buf), "%s", r.name);
        ui_text_shadow(40 * s, 60 * s, 30 * s, buf, C(80, 230, 255));
        snprintf(buf, sizeof(buf), "Checkpoint %d / %d", mini(g_rs.next + 1, r.nCp), r.nCp);
        ui_text_shadow(40 * s, 95 * s, 24 * s, buf, C(255, 255, 255));
        snprintf(buf, sizeof(buf), "%d:%05.2f", (int)(g_rs.time / 60), fmodf(g_rs.time, 60.0f));
        ui_text_shadow(40 * s, 140 * s, 40 * s, buf, C(255, 230, 120));
        if (G.save.bestTimes[g_rs.race] > 0) {
            float b = G.save.bestTimes[g_rs.race];
            snprintf(buf, sizeof(buf), "Best %d:%05.2f   Gold %d:%02d", (int)(b / 60), fmodf(b, 60.0f), (int)(r.gold / 60), (int)fmodf(r.gold, 60.0f));
        } else snprintf(buf, sizeof(buf), "Gold %d:%02d", (int)(r.gold / 60), (int)fmodf(r.gold, 60.0f));
        ui_text_shadow(40 * s, 170 * s, 20 * s, buf, C(255, 255, 255, 190));
    }
    // taxi HUD
    if (g_taxi.active) {
        ui_text_shadow(40 * s, 60 * s, 30 * s, "TAXI", C(255, 210, 40));
        snprintf(buf, sizeof(buf), "Fares %d   Earned $%d", g_taxi.fares, g_taxi.earned);
        ui_text_shadow(40 * s, 95 * s, 22 * s, buf, C(255, 255, 255));
        if (g_taxi.stage == 1) {
            snprintf(buf, sizeof(buf), "Meter %d s   %.0f m", (int)maxf(g_taxi.timer, 0.0f), dist_xz(p.vehicle >= 0 ? g_veh[p.vehicle].rb.pos : p.ch.pos, g_taxi.dest));
            ui_text_shadow(40 * s, 135 * s, 34 * s, buf, g_taxi.timer < 10 ? C(255, 90, 90) : C(255, 230, 120));
        }
    }
    // district name
    if (G.districtTimer > 0) {
        float a = clampf(G.districtTimer, 0, 1);
        ui_text_shadow(W_ - 40 * s, H_ - (p.vehicle >= 0 ? 240 : 60) * s, 38 * s, G.districtName, C(255, 255, 255, (int)(240 * a)), ALIGN_RIGHT, 0.12f);
    }
    // messages
    if (G.bigMsg.time < G.bigMsg.dur) {
        float t = G.bigMsg.time, d = G.bigMsg.dur;
        float a = clampf(t * 6, 0, 1) * clampf((d - t) * 3, 0, 1);
        float sc = 1.0f + 0.25f * (1 - clampf(t * 5, 0, 1));
        u32 c = G.bigMsg.color;
        u32 ca = (c & 0x00FFFFFF) | ((u32)(a * 255) << 24);
        ui_text_shadow(W_ * 0.5f, H_ * 0.36f, 78 * s * sc, G.bigMsg.text, ca, ALIGN_CENTER, 0.12f);
    }
    if (G.subMsg.time < G.subMsg.dur) {
        float t = G.subMsg.time, d = G.subMsg.dur;
        float a = clampf(t * 6, 0, 1) * clampf((d - t) * 2, 0, 1);
        float tw = ui_text_width(G.subMsg.text, 28 * s);
        ui_rect(W_ * 0.5f - tw * 0.5f - 16 * s, H_ - 150 * s, tw + 32 * s, 46 * s, C(0, 0, 0, (int)(140 * a)));
        ui_text(W_ * 0.5f, H_ - 117 * s, 28 * s, G.subMsg.text, C(255, 255, 255, (int)(255 * a)), ALIGN_CENTER);
    }
    if (G.helpMsg.time < G.helpMsg.dur) {
        float tw = ui_text_width(G.helpMsg.text, 24 * s);
        ui_rect(40 * s, 230 * s, tw + 30 * s, 44 * s, C(10, 10, 20, 190));
        ui_rect(40 * s, 230 * s, 5 * s, 44 * s, C(255, 80, 200));
        ui_text(58 * s, 260 * s, 24 * s, G.helpMsg.text, C(255, 255, 255));
    }
    if (G.settings.showFps) {
        snprintf(buf, sizeof(buf), "%.0f fps  dc %d  veh %d", G.fps, g_drawCalls, 0);
        ui_text_shadow(20 * s, 30 * s, 20 * s, buf, C(255, 255, 0));
    }
    // damage vignette
    if (G.damageFlash > 0) {
        float a = clampf(G.damageFlash, 0, 1);
        ui_rect(0, 0, W_, 30 * s, C(255, 0, 0, (int)(90 * a)));
        ui_rect(0, H_ - 30 * s, W_, 30 * s, C(255, 0, 0, (int)(90 * a)));
    }
    if (G.hitMarker > 0) G.hitMarker -= 1.0f / 60.0f;
    // damage direction indicator
    if (G.settings.damageIndicators && G.hitDirT > 0 && p.vehicle < 0) {
        float a = clampf(G.hitDirT, 0, 1);
        float rel = wrap_angle(G.hitDirYaw - G.cam.yaw);
        float ang = -rel - PI * 0.5f;
        float cx = W_ * 0.5f, cy = H_ * 0.5f, r0 = 150 * s, r1 = 172 * s;
        ui_ring(cx, cy, r0, r1, C(255, 40, 40, (int)(200 * a)), 12, ang - 0.32f, ang + 0.32f);
    }
    weapon_wheel_draw();
}

// ---------------------------------------------------------------------
//  Full screen map
// ---------------------------------------------------------------------
static void map_screen_draw() {
    float s = g_ui.scale;
    float W_ = g_ui.w, H_ = g_ui.h;
    ui_rect(0, 0, W_, H_, C(8, 12, 22, 235));
    float size = minf(W_, H_) * 0.86f * G.mapZoom;
    float ox = W_ * 0.5f - size * (G.mapCenter.x + 0.5f), oy = H_ * 0.5f - size * (G.mapCenter.y + 0.5f);
    ui_image(WG.mapTex, ox, oy, size, size, V2(0, 0), V2(1, 1), C(255, 255, 255));
    auto toMap = [&](v3 w, float* x, float* y) {
        v2 uv = world_to_map_uv(w);
        *x = ox + uv.x * size;
        *y = oy + uv.y * size;
    };
    float x, y;
    // district labels
    struct Lbl { v3 p; const char* t; } labels[] = {
        {DOWNTOWN_CENTER, "DOWNTOWN"}, {V3(1180, 0, 300), "CORAL BEACH"}, {V3(-100, 0, -200), "MIDTOWN"},
        {V3(400, 0, 800), "PALM GARDENS"}, {V3(800, 0, -900), "PORT BRAVA"}, {V3(-800, 0, 920), "AIRPORT"},
        {MOUNTAIN_CENTER, "MONTE SOL"}, {SWAMP_CENTER, "MANGROVE BAYOU"}, {V3(-650, 0, 0), "WEST GARDENS"}};
    for (int i = 0; i < ARRAY_COUNT(labels); i++) {
        toMap(labels[i].p, &x, &y);
        ui_text_shadow(x, y, 22 * s * G.mapZoom, labels[i].t, C(255, 255, 255, 220), ALIGN_CENTER);
    }
    for (int i = 0; i < g_nRaces; i++) {
        toMap(race_marker_pos(i), &x, &y);
        draw_blip(x, y, 7 * s, C(60, 220, 255), 1);
        ui_text_shadow(x + 10 * s, y + 6 * s, 16 * s, g_races[i].name, C(140, 240, 255));
    }
    for (int i = 0; i < W.ramps.count; i++) {
        toMap(W.ramps[i].p, &x, &y);
        ui_tri(V2(x - 6 * s, y + 5 * s), V2(x + 6 * s, y + 5 * s), V2(x + 6 * s, y - 5 * s), (G.save.stuntsDone & (1u << (i & 31))) ? C(120, 120, 120) : C(255, 200, 40));
    }
    for (int i = 0; i < NUM_COLLECTIBLES; i++) {
        if (!(G.save.collected & (1ull << i))) continue;
        toMap(g_collect[i], &x, &y);
        draw_blip(x, y, 4 * s, C(255, 80, 200), 0);
    }
    if (G.hasWaypoint) {
        toMap(G.waypoint, &x, &y);
        draw_blip(x, y, 10 * s, C(255, 80, 200), 2);
    }
    Player& p = G.player;
    v3 pp = p.vehicle >= 0 ? g_veh[p.vehicle].rb.pos : p.ch.pos;
    toMap(pp, &x, &y);
    float pyaw = p.vehicle >= 0 ? yaw_of(qforward(g_veh[p.vehicle].rb.rot)) : p.ch.yaw;
    float a = -pyaw - PI * 0.5f, ar = 11 * s;
    ui_tri(V2(x + cosf(a) * ar * 1.4f, y + sinf(a) * ar * 1.4f), V2(x + cosf(a + 2.4f) * ar, y + sinf(a + 2.4f) * ar), V2(x, y), C(255, 255, 255));
    ui_tri(V2(x + cosf(a) * ar * 1.4f, y + sinf(a) * ar * 1.4f), V2(x, y), V2(x + cosf(a - 2.4f) * ar, y + sinf(a - 2.4f) * ar), C(255, 255, 255));
    // legend
    ui_rect(30 * s, 30 * s, 430 * s, 210 * s, C(0, 0, 0, 170));
    ui_text(50 * s, 75 * s, 38 * s, "ISLA BRAVA", C(255, 90, 200), ALIGN_LEFT, 0, 0.1f);
    char buf[96];
    snprintf(buf, sizeof(buf), "Neon palms found: %d / %d", collectibles_found(), NUM_COLLECTIBLES);
    ui_text(50 * s, 115 * s, 22 * s, buf, C(255, 255, 255));
    int stunts = 0;
    for (int i = 0; i < W.ramps.count; i++) if (G.save.stuntsDone & (1u << (i & 31))) stunts++;
    snprintf(buf, sizeof(buf), "Stunt jumps: %d / %d", stunts, W.ramps.count);
    ui_text(50 * s, 145 * s, 22 * s, buf, C(255, 255, 255));
    ui_text(50 * s, 185 * s, 18 * s, "Click: set waypoint   Wheel: zoom   Drag: pan", C(200, 200, 200));
    ui_text(50 * s, 212 * s, 18 * s, "M / ESC: close", C(200, 200, 200));
}

static void map_screen_input() {
    float size = minf(g_ui.w, g_ui.h) * 0.86f * G.mapZoom;
    if (g_in.wheel != 0) G.mapZoom = clampf(G.mapZoom * (g_in.wheel > 0 ? 1.25f : 0.8f), 1.0f, 6.0f);
    static int dragX, dragY;
    static bool dragging;
    static bool moved;
    if (g_in.mpressed[0]) { dragging = true; moved = false; dragX = g_in.mx; dragY = g_in.my; }
    if (dragging && g_in.mdown[0]) {
        int dx = g_in.mx - dragX, dy = g_in.my - dragY;
        if (abs(dx) + abs(dy) > 3) moved = true;
        G.mapCenter.x -= dx / size;
        G.mapCenter.y -= dy / size;
        dragX = g_in.mx;
        dragY = g_in.my;
    }
    if (g_in.mreleased[0]) {
        dragging = false;
        if (!moved) {
            float ox = g_ui.w * 0.5f - size * (G.mapCenter.x + 0.5f), oy = g_ui.h * 0.5f - size * (G.mapCenter.y + 0.5f);
            float u = (g_in.mx - ox) / size, v = (g_in.my - oy) / size;
            if (u >= 0 && u <= 1 && v >= 0 && v <= 1) {
                G.waypoint = V3(u * WORLD_SIZE - WORLD_HALF, 0, v * WORLD_SIZE - WORLD_HALF);
                G.hasWaypoint = true;
                audio_play_2d(SND_BLIP, 0.6f);
            }
        }
    }
    if (g_in.mpressed[1]) G.hasWaypoint = false;
    G.mapCenter.x = clampf(G.mapCenter.x, -0.5f, 0.5f);
    G.mapCenter.y = clampf(G.mapCenter.y, -0.5f, 0.5f);
}

// ---------------------------------------------------------------------
//  Menus
// ---------------------------------------------------------------------
static void draw_logo(float cx, float cy, float size, float t) {
    float s = g_ui.scale;
    // synthwave sun
    float r = size * 1.25f;
    for (int i = 0; i < 14; i++) {
        float y0 = cy - r + i * (r * 2 / 14.0f);
        float k = i / 13.0f;
        u32 col = rgba8((int)lerpf(255, 255, k), (int)lerpf(214, 40, k), (int)lerpf(70, 150, k), 230);
        float yc = y0 + r / 14.0f - cy;
        float hw = sqrtf(maxf(r * r - yc * yc, 0.0f));
        float gap = i > 6 ? (i - 6) * 2.2f * s : 0;
        ui_rect(cx - hw, y0 + gap * 0.5f, hw * 2, r * 2 / 14.0f - gap, col);
    }
    ui_text(cx + 4 * s, cy + size * 0.42f + 4 * s, size, "NEON PALMS", C(30, 0, 50, 200), ALIGN_CENTER, 0, 0.12f);
    ui_text(cx, cy + size * 0.42f, size, "NEON PALMS", C(255, 255, 255), ALIGN_CENTER, 0.15f, 0.12f);
    float pulse = 0.6f + 0.4f * sinf(t * 2.0f);
    ui_text(cx, cy + size * 0.9f, size * 0.32f, "a sun-soaked open world sandbox  -  Isla Brava", C(120, 240, 255, (int)(255 * pulse)), ALIGN_CENTER);
}

static void title_draw() {
    float s = g_ui.scale;
    float W_ = g_ui.w, H_ = g_ui.h;
    ui_rect(0, 0, W_, H_, C(20, 0, 40, 70));
    draw_logo(W_ * 0.5f, H_ * 0.36f, 120 * s, G.titleT);
    float a = 0.5f + 0.5f * sinf(G.titleT * 3.0f);
    ui_text_shadow(W_ * 0.5f, H_ * 0.75f, 36 * s, "Press ENTER to play", C(255, 255, 255, (int)(140 + 115 * a)), ALIGN_CENTER);
    ui_text_shadow(W_ * 0.5f, H_ * 0.81f, 22 * s, "F1 controls  -  F11 fullscreen  -  ESC menu", C(220, 220, 220, 200), ALIGN_CENTER);
    ui_text_shadow(W_ * 0.5f, H_ - 30 * s, 16 * s, "An original game. Built in C++ with a custom engine.", C(200, 200, 200, 160), ALIGN_CENTER);
}

static const char* PAUSE_ITEMS[] = {"Resume", "Map", "Phone (sandbox)", "Controls", "Mouse sensitivity", "Invert Y", "Field of view", "Volume", "Music volume", "Shadows", "Render scale", "VSync", "Fullscreen", "Save & quit"};

static void pause_draw() {
    float s = g_ui.scale;
    float W_ = g_ui.w, H_ = g_ui.h;
    ui_rect(0, 0, W_, H_, C(10, 5, 25, 170));
    ui_text_shadow(W_ * 0.5f, 140 * s, 70 * s, "PAUSED", C(255, 255, 255), ALIGN_CENTER, 0.12f);
    int n = ARRAY_COUNT(PAUSE_ITEMS);
    for (int i = 0; i < n; i++) {
        float y = 230 * s + i * 48 * s;
        bool sel = G.menuSel == i;
        char buf[96];
        Settings& st = G.settings;
        switch (i) {
            case 4: snprintf(buf, sizeof(buf), "%s:  %.1f", PAUSE_ITEMS[i], st.mouseSens); break;
            case 5: snprintf(buf, sizeof(buf), "%s:  %s", PAUSE_ITEMS[i], st.invertY ? "on" : "off"); break;
            case 6: snprintf(buf, sizeof(buf), "%s:  %.0f", PAUSE_ITEMS[i], st.fov); break;
            case 7: snprintf(buf, sizeof(buf), "%s:  %d%%", PAUSE_ITEMS[i], (int)(st.volume * 100 + 0.5f)); break;
            case 8: snprintf(buf, sizeof(buf), "%s:  %d%%", PAUSE_ITEMS[i], (int)(st.music * 100 + 0.5f)); break;
            case 9: snprintf(buf, sizeof(buf), "%s:  %s", PAUSE_ITEMS[i], st.shadows ? "on" : "off"); break;
            case 10:
                if (st.autoRes) snprintf(buf, sizeof(buf), "%s:  Auto (%d%%)", PAUSE_ITEMS[i], (int)(G.dynScale * 100 + 0.5f));
                else snprintf(buf, sizeof(buf), "%s:  %d%%", PAUSE_ITEMS[i], (int)(st.resScale * 100 + 0.5f));
                break;
            case 11: snprintf(buf, sizeof(buf), "%s:  %s", PAUSE_ITEMS[i], st.vsync ? "on" : "off"); break;
            case 12: snprintf(buf, sizeof(buf), "%s:  %s", PAUSE_ITEMS[i], plat_is_fullscreen() ? "on" : "off"); break;
            default: snprintf(buf, sizeof(buf), "%s", PAUSE_ITEMS[i]); break;
        }
        if (sel) ui_rect(W_ * 0.5f - 260 * s, y - 34 * s, 520 * s, 44 * s, C(255, 60, 180, 170));
        ui_text(W_ * 0.5f, y, 28 * s, buf, sel ? C(255, 255, 255) : C(220, 220, 230, 220), ALIGN_CENTER);
    }
    ui_text_shadow(W_ * 0.5f, H_ - 40 * s, 18 * s, "Up/Down: select   Left/Right: change   Enter: confirm", C(200, 200, 200), ALIGN_CENTER);
}

static void phone_draw() {
    float s = g_ui.scale;
    float W_ = g_ui.w, H_ = g_ui.h;
    float pw = 520 * s, ph = (PHONE_COUNT * 44 + 140) * s;
    float px = W_ - pw - 60 * s, py = (H_ - ph) * 0.5f;
    ui_rect(px - 8 * s, py - 8 * s, pw + 16 * s, ph + 16 * s, C(20, 20, 30, 240));
    ui_rect(px, py, pw, ph, C(30, 10, 50, 245));
    ui_rect(px, py, pw, 70 * s, C(255, 60, 170, 255));
    ui_text(px + 24 * s, py + 48 * s, 30 * s, "BRAVAPHONE", C(255, 255, 255), ALIGN_LEFT, 0, 0.1f);
    for (int i = 0; i < PHONE_COUNT; i++) {
        float y = py + 110 * s + i * 44 * s;
        bool sel = G.menuSel == i;
        if (sel) ui_rect(px + 10 * s, y - 30 * s, pw - 20 * s, 40 * s, C(255, 255, 255, 40));
        ui_text(px + 28 * s, y, 23 * s, PHONE_ITEMS[i], sel ? C(255, 255, 255) : C(220, 210, 235));
    }
}

static void help_draw() {
    float s = g_ui.scale;
    float W_ = g_ui.w, H_ = g_ui.h;
    ui_rect(0, 0, W_, H_, C(5, 5, 15, 220));
    ui_text_shadow(W_ * 0.5f, 100 * s, 56 * s, "CONTROLS", C(255, 90, 200), ALIGN_CENTER, 0.1f);
    const char* left[] = {
        "ON FOOT", "WASD - move", "SHIFT - sprint", "SPACE - jump / parachute", "F - enter / exit vehicle",
        "Right mouse - aim pistol", "Left mouse - shoot / punch", "E - start race at a marker", "V - camera distance / first person", "",
        "CAR & BOAT", "W / S - gas / brake + reverse", "A / D - steer", "SPACE - handbrake (drift!)", "H - horn   G - police siren", "R - radio station / flip car", "C - look back"};
    const char* right[] = {
        "HELICOPTER", "W / S - tilt forward / back", "A / D - roll left / right", "Q / E - turn", "SHIFT / CTRL - up / down", "Left mouse - rockets", "",
        "AIRPLANE", "SHIFT / CTRL - throttle up / down", "W / S - nose down / up", "A / D - roll", "Q / E - rudder", "SPACE - wheel brakes", "",
        "GENERAL", "M - map   TAB - phone (spawn, time, weather)", "ESC - pause   F11 - fullscreen   F3 - fps"};
    for (int i = 0; i < ARRAY_COUNT(left); i++) {
        bool hdr = i == 0 || i == 10;
        ui_text(W_ * 0.12f, 190 * s + i * 40 * s, hdr ? 28 * s : 24 * s, left[i], hdr ? C(120, 230, 255) : C(255, 255, 255));
    }
    for (int i = 0; i < ARRAY_COUNT(right); i++) {
        bool hdr = i == 0 || i == 7 || i == 14;
        ui_text(W_ * 0.55f, 190 * s + i * 40 * s, hdr ? 28 * s : 24 * s, right[i], hdr ? C(120, 230, 255) : C(255, 255, 255));
    }
    ui_text_shadow(W_ * 0.5f, H_ - 40 * s, 20 * s, "Gamepad supported (Xbox layout).  Press F1 or ESC to close.", C(200, 200, 200), ALIGN_CENTER);
}

static void wasted_draw() {
    float s = g_ui.scale;
    float W_ = g_ui.w, H_ = g_ui.h;
    float t = G.player.deathTimer;
    float a = clampf(t * 1.5f, 0, 1);
    ui_rect(0, 0, W_, H_, C(0, 0, 0, (int)(110 * a)));
    const char* text = G.player.deathReason == 1 ? "ARRESTED" : "KNOCKED OUT";
    u32 col = G.player.deathReason == 1 ? C(110, 170, 255, (int)(255 * a)) : C(255, 70, 90, (int)(255 * a));
    ui_text_shadow(W_ * 0.5f, H_ * 0.45f, 96 * s, text, col, ALIGN_CENTER, 0.1f);
    ui_text_shadow(W_ * 0.5f, H_ * 0.53f, 26 * s, G.player.deathReason == 1 ? "The police took $300 and your pistol." : "Hospital bill: $200", C(255, 255, 255, (int)(220 * a)), ALIGN_CENTER);
}
