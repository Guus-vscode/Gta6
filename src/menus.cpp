// =====================================================================
//  NEON PALMS - menus.cpp
//  Title screen and the pause menu: a tab bar at the top (MAP, STORY,
//  STATS, SETTINGS, GAME), and in SETTINGS a category list on the left
//  with the options of that category on the right.
// =====================================================================

enum PauseTab { TAB_MAP, TAB_STORY, TAB_STATS, TAB_SETTINGS, TAB_GAME, TAB_COUNT };
static const char* TAB_NAMES[TAB_COUNT] = {"MAP", "STORY", "STATS", "SETTINGS", "GAME"};

enum SetCat { CAT_DISPLAY, CAT_GRAPHICS, CAT_AUDIO, CAT_CONTROLS, CAT_CAMERA, CAT_GAMEPLAY, CAT_HUD, CAT_UPDATES, CAT_KEYS, CAT_COUNT };
static const char* CAT_NAMES[CAT_COUNT] = {"Display", "Graphics", "Audio", "Controls", "Camera", "Gameplay", "HUD", "Updates", "Key bindings"};

enum SetType { ST_TOGGLE, ST_FLOAT, ST_CHOICE, ST_BUTTON, ST_INFO };
enum SetAction { SA_NONE, SA_FULLSCREEN, SA_VSYNC, SA_PRESET, SA_CHECK_UPDATE, SA_INSTALL_UPDATE, SA_RESET, SA_RENDERSCALE };

struct SettingItem {
    int cat;
    const char* label;
    const char* desc;
    int type;
    void* ptr;
    float mn, mx, step;
    const char* const* choices;
    int nChoices;
    int action;
    bool percent;
};

static const char* const CHO_FPS[] = {"Unlimited", "30", "60", "120", "144"};
static const char* const CHO_LMH[] = {"Low", "Normal", "High"};
static const char* const CHO_DIST[] = {"Near", "Medium", "Far"};
static const char* const CHO_PRESET[] = {"Low", "Medium", "High", "Ultra"};
static const char* const CHO_DIFF[] = {"Easy", "Normal", "Hard"};
static const char* const CHO_DAY[] = {"24 minutes", "48 minutes", "96 minutes"};
static const char* const CHO_SIZE[] = {"Small", "Normal", "Large"};
static const char* const CHO_ZOOM[] = {"Close", "Normal", "Far"};
static const char* const CHO_CROSS[] = {"Off", "Dot", "Cross"};
static const char* const CHO_CAM[] = {"Close", "Normal", "Far"};
static const char* const CHO_RES[] = {"Auto", "100%", "90%", "80%", "70%", "60%", "50%"};

#define MAX_SETTING_ITEMS 80
static SettingItem g_set[MAX_SETTING_ITEMS];
static int g_nSet;
static int g_fullscreenVal, g_resChoice, g_presetVal;

static void set_add(int cat, const char* label, const char* desc, int type, void* ptr, float mn = 0, float mx = 1, float step = 0.1f,
                    const char* const* ch = 0, int nch = 0, int action = SA_NONE, bool percent = false) {
    if (g_nSet >= MAX_SETTING_ITEMS) return;
    SettingItem& it = g_set[g_nSet++];
    it.cat = cat; it.label = label; it.desc = desc; it.type = type; it.ptr = ptr;
    it.mn = mn; it.mx = mx; it.step = step; it.choices = ch; it.nChoices = nch; it.action = action; it.percent = percent;
}

static void settings_table_build() {
    g_nSet = 0;
    Settings& s = G.settings;
    // display
    set_add(CAT_DISPLAY, "Window mode", "Play in a window or borderless fullscreen (also F11).", ST_CHOICE, &g_fullscreenVal, 0, 1, 1, 0, 0, SA_FULLSCREEN);
    set_add(CAT_DISPLAY, "VSync", "Synchronises frames with the monitor. Turn off for the highest frame rate.", ST_TOGGLE, &s.vsync, 0, 1, 1, 0, 0, SA_VSYNC);
    set_add(CAT_DISPLAY, "Frame rate limit", "Caps the frame rate when VSync is off. Saves power and heat.", ST_CHOICE, &s.fpsLimit, 0, 4, 1, CHO_FPS, 5);
    set_add(CAT_DISPLAY, "Render scale", "Internal resolution. Auto lowers it when the frame rate drops.", ST_CHOICE, &g_resChoice, 0, 6, 1, CHO_RES, 7, SA_RENDERSCALE);
    set_add(CAT_DISPLAY, "Brightness", "Overall image brightness.", ST_FLOAT, &s.brightness, 0.6f, 1.4f, 0.05f, 0, 0, SA_NONE, true);
    set_add(CAT_DISPLAY, "Field of view", "How wide the camera sees, in degrees.", ST_FLOAT, &s.fov, 55, 100, 5);
    set_add(CAT_DISPLAY, "Show frame rate", "Shows the frames per second in the corner (also F3).", ST_TOGGLE, &s.showFps);
    // graphics
    set_add(CAT_GRAPHICS, "Quality preset", "Sets all graphics options at once.", ST_CHOICE, &g_presetVal, 0, 3, 1, CHO_PRESET, 4, SA_PRESET);
    set_add(CAT_GRAPHICS, "Shadows", "Sun shadows from buildings, trees, cars and people.", ST_TOGGLE, &s.shadows);
    set_add(CAT_GRAPHICS, "View distance", "How far away detail and traffic are drawn.", ST_CHOICE, &s.viewDist, 0, 2, 1, CHO_DIST, 3);
    set_add(CAT_GRAPHICS, "Traffic density", "How many cars drive around.", ST_CHOICE, &s.traffic, 0, 2, 1, CHO_LMH, 3);
    set_add(CAT_GRAPHICS, "Pedestrian density", "How many people walk the streets and beaches.", ST_CHOICE, &s.peds, 0, 2, 1, CHO_LMH, 3);
    set_add(CAT_GRAPHICS, "Bloom", "Glow around bright lights and neon.", ST_FLOAT, &s.bloom, 0, 2, 0.1f, 0, 0, SA_NONE, true);
    set_add(CAT_GRAPHICS, "Anti-aliasing (FXAA)", "Smooths jagged edges.", ST_TOGGLE, &s.fxaa);
    set_add(CAT_GRAPHICS, "Film grain", "A subtle cinematic grain.", ST_TOGGLE, &s.filmGrain);
    set_add(CAT_GRAPHICS, "Speed effects", "Blur and lines when you go really fast.", ST_TOGGLE, &s.speedFx);
    // audio
    set_add(CAT_AUDIO, "Master volume", "Volume of everything.", ST_FLOAT, &s.volume, 0, 1, 0.05f, 0, 0, SA_NONE, true);
    set_add(CAT_AUDIO, "Radio & music", "Volume of the radio stations and menu music.", ST_FLOAT, &s.music, 0, 1, 0.05f, 0, 0, SA_NONE, true);
    set_add(CAT_AUDIO, "Sound effects", "Engines, guns, crashes and explosions.", ST_FLOAT, &s.sfx, 0, 1, 0.05f, 0, 0, SA_NONE, true);
    set_add(CAT_AUDIO, "Ambience", "Wind, waves, rain and city sounds.", ST_FLOAT, &s.ambience, 0, 1, 0.05f, 0, 0, SA_NONE, true);
    set_add(CAT_AUDIO, "Voices", "Character chatter in conversations.", ST_FLOAT, &s.voice, 0, 1, 0.05f, 0, 0, SA_NONE, true);
    set_add(CAT_AUDIO, "Radio in vehicles", "The radio switches on when you get in a car.", ST_TOGGLE, &s.radioAuto);
    set_add(CAT_AUDIO, "Mute in background", "Silence the game when its window is not active.", ST_TOGGLE, &s.muteUnfocused);
    // controls
    set_add(CAT_CONTROLS, "Mouse sensitivity", "Camera speed with the mouse.", ST_FLOAT, &s.mouseSens, 0.2f, 3.0f, 0.1f);
    set_add(CAT_CONTROLS, "Aim sensitivity", "Camera speed while aiming a weapon (relative).", ST_FLOAT, &s.aimSens, 0.2f, 1.5f, 0.05f, 0, 0, SA_NONE, true);
    set_add(CAT_CONTROLS, "Invert look", "Mouse / right stick up looks down.", ST_TOGGLE, &s.invertY);
    set_add(CAT_CONTROLS, "Invert flight controls", "Pull back to climb in helicopters and planes.", ST_TOGGLE, &s.invertFlight);
    set_add(CAT_CONTROLS, "Toggle sprint", "Press sprint once instead of holding it.", ST_TOGGLE, &s.toggleSprint);
    set_add(CAT_CONTROLS, "Aim assist (gamepad)", "Helps you aim at enemies with a controller.", ST_TOGGLE, &s.aimAssist);
    set_add(CAT_CONTROLS, "Stick dead zone", "Ignore small stick movements on a controller.", ST_FLOAT, &s.deadzone, 0.05f, 0.4f, 0.01f, 0, 0, SA_NONE, true);
    // camera
    set_add(CAT_CAMERA, "On-foot distance", "How far the camera follows you on foot.", ST_CHOICE, &s.camDist, 0, 2, 1, CHO_CAM, 3);
    set_add(CAT_CAMERA, "Auto-center in vehicles", "The camera swings back behind the vehicle.", ST_TOGGLE, &s.autoCenter);
    set_add(CAT_CAMERA, "Camera shake", "Shake from explosions, crashes and gunfire.", ST_FLOAT, &s.camShake, 0, 1, 0.1f, 0, 0, SA_NONE, true);
    // gameplay
    set_add(CAT_GAMEPLAY, "Difficulty", "How much damage you take and how well enemies aim.", ST_CHOICE, &s.difficulty, 0, 2, 1, CHO_DIFF, 3);
    set_add(CAT_GAMEPLAY, "Length of a day", "Real time for one full day on the island.", ST_CHOICE, &s.dayLength, 0, 2, 1, CHO_DAY, 3);
    set_add(CAT_GAMEPLAY, "Police", "Turn the police off for a relaxed sandbox.", ST_TOGGLE, &s.police);
    set_add(CAT_GAMEPLAY, "Blood effects", "Small red puffs when someone is hit.", ST_TOGGLE, &s.blood);
    set_add(CAT_GAMEPLAY, "Subtitles", "Show what characters say.", ST_TOGGLE, &s.subtitles);
    set_add(CAT_GAMEPLAY, "Imperial units", "Miles per hour and feet instead of km/h and meters.", ST_TOGGLE, &s.imperial);
    set_add(CAT_GAMEPLAY, "Autosave", "Save your progress every minute.", ST_TOGGLE, &s.autosave);
    // hud
    set_add(CAT_HUD, "Show HUD", "Hide everything for screenshots.", ST_TOGGLE, &s.hud);
    set_add(CAT_HUD, "Rotating minimap", "The map turns with the camera. Off = north is always up.", ST_TOGGLE, &s.minimapRotate);
    set_add(CAT_HUD, "Minimap size", "Size of the radar in the corner.", ST_CHOICE, &s.minimapSize, 0, 2, 1, CHO_SIZE, 3);
    set_add(CAT_HUD, "Minimap zoom", "How much of the island the radar shows.", ST_CHOICE, &s.minimapZoom, 0, 2, 1, CHO_ZOOM, 3);
    set_add(CAT_HUD, "GPS route", "Draw the route to your waypoint on the map.", ST_TOGGLE, &s.gps);
    set_add(CAT_HUD, "Crosshair", "Aiming reticle style.", ST_CHOICE, &s.crosshair, 0, 2, 1, CHO_CROSS, 3);
    set_add(CAT_HUD, "HUD scale", "Size of all on-screen information.", ST_FLOAT, &s.hudScale, 0.7f, 1.3f, 0.05f, 0, 0, SA_NONE, true);
    set_add(CAT_HUD, "Damage indicators", "Red markers show where shots come from.", ST_TOGGLE, &s.damageIndicators);
    // updates
    set_add(CAT_UPDATES, "Automatic updates", "Check GitHub for a new version every time the game starts and install it.", ST_TOGGLE, &s.autoUpdate);
    set_add(CAT_UPDATES, "Check for updates now", "Look for a new version right away.", ST_BUTTON, 0, 0, 0, 0, 0, 0, SA_CHECK_UPDATE);
    set_add(CAT_UPDATES, "Install and restart", "Installs a downloaded update and restarts the game.", ST_BUTTON, 0, 0, 0, 0, 0, 0, SA_INSTALL_UPDATE);
    set_add(CAT_UPDATES, "Restore default settings", "Put every option back to how it was.", ST_BUTTON, 0, 0, 0, 0, 0, 0, SA_RESET);
}

static void settings_sync_ui_values() {
    g_fullscreenVal = plat_is_fullscreen() ? 1 : 0;
    Settings& s = G.settings;
    g_presetVal = clampi(s.quality, 0, 3);
    if (s.autoRes) g_resChoice = 0;
    else g_resChoice = clampi((int)roundf((1.0f - s.resScale) * 10.0f) + 1, 1, 6);
}

static void apply_quality_preset(int q) {
    Settings& s = G.settings;
    s.quality = q;
    s.shadows = q >= 1;
    s.viewDist = q == 0 ? 0 : (q == 1 ? 1 : 2);
    s.bloom = q == 0 ? 0.6f : 1.0f;
    s.fxaa = q >= 1;
    s.filmGrain = q >= 2;
    s.speedFx = q >= 1;
    s.traffic = q == 0 ? 0 : (q == 3 ? 2 : 1);
    s.peds = q == 0 ? 0 : (q == 3 ? 2 : 1);
    s.autoRes = true;
}

static void setting_apply(const SettingItem& it) {
    Settings& s = G.settings;
    switch (it.action) {
        case SA_FULLSCREEN: plat_set_fullscreen(g_fullscreenVal != 0); s.fullscreen = g_fullscreenVal != 0; break;
        case SA_VSYNC: plat_set_vsync(s.vsync); break;
        case SA_PRESET: apply_quality_preset(g_presetVal); break;
        case SA_RENDERSCALE:
            if (g_resChoice == 0) s.autoRes = true;
            else { s.autoRes = false; s.resScale = 1.0f - (g_resChoice - 1) * 0.1f; }
            break;
        default: break;
    }
}

// change a value: dir = -1 / +1, or 0 = activate (enter / click)
static void setting_change(int idx, int dir) {
    SettingItem& it = g_set[idx];
    switch (it.type) {
        case ST_TOGGLE: { bool* b = (bool*)it.ptr; *b = !*b; break; }
        case ST_FLOAT: {
            float* f = (float*)it.ptr;
            int d = dir == 0 ? 1 : dir;
            float v = *f + it.step * d;
            if (dir == 0 && v > it.mx + 1e-4f) v = it.mn;
            *f = clampf(roundf(v / it.step) * it.step, it.mn, it.mx);
            break;
        }
        case ST_CHOICE: {
            int* v = (int*)it.ptr;
            int d = dir == 0 ? 1 : dir;
            int n = (int)(it.mx - it.mn) + 1;
            *v = (int)it.mn + (((*v - (int)it.mn) + d) % n + n) % n;
            break;
        }
        case ST_BUTTON:
            if (dir != 0) return;
            if (it.action == SA_CHECK_UPDATE) updater_start(true);
            else if (it.action == SA_INSTALL_UPDATE) {
                if (g_upd.state == UPD_READY) { game_save(); updater_install_and_restart(g_argc, g_argv); }
                else updater_start(true);
            } else if (it.action == SA_RESET) {
                settings_default(&G.settings);
                plat_set_vsync(G.settings.vsync);
                settings_sync_ui_values();
                msg_sub("Settings restored", 2.0f);
            }
            break;
        default: break;
    }
    setting_apply(it);
    audio_play_2d(SND_BLIP, 0.35f, 0, dir < 0 ? 0.9f : 1.1f);
}

static void setting_value_text(const SettingItem& it, char* buf, int n) {
    switch (it.type) {
        case ST_TOGGLE: snprintf(buf, n, "%s", *(bool*)it.ptr ? "On" : "Off"); break;
        case ST_FLOAT: {
            float v = *(float*)it.ptr;
            if (it.percent) snprintf(buf, n, "%d%%", (int)roundf(v * 100.0f));
            else if (it.step >= 1.0f) snprintf(buf, n, "%d", (int)roundf(v));
            else snprintf(buf, n, "%.1f", v);
            break;
        }
        case ST_CHOICE: {
            int v = *(int*)it.ptr;
            if (it.action == SA_FULLSCREEN) snprintf(buf, n, "%s", v ? "Fullscreen" : "Windowed");
            else if (it.action == SA_RENDERSCALE && v == 0) snprintf(buf, n, "Auto (%d%%)", (int)(G.dynScale * 100 + 0.5f));
            else if (it.choices && v - (int)it.mn >= 0 && v - (int)it.mn < it.nChoices) snprintf(buf, n, "%s", it.choices[v - (int)it.mn]);
            else snprintf(buf, n, "%d", v);
            break;
        }
        case ST_BUTTON:
            if (it.action == SA_INSTALL_UPDATE) snprintf(buf, n, "%s", g_upd.state == UPD_READY ? "Ready" : "-");
            else snprintf(buf, n, "Press ENTER");
            break;
        default: buf[0] = 0; break;
    }
}

// ---------------------------------------------------------------------
//  Karma (reputation) from the lifetime stats
// ---------------------------------------------------------------------
static int karma_score() {
    const Stats& st = *G.st;
    int good = st.goodDeeds * 4 + st.taxiFares * 2 + st.missionsDone * 2 + st.racesWon + st.stuntsDone;
    int bad = st.civKills * 6 + st.copKills * 12 + st.pedsRunOver * 5 + st.carsStolen + st.carsDestroyed * 2 + st.arrests * 3 + st.wantedMax * 2;
    return good - bad;
}
static const char* karma_title(int score) {
    bool fem = G.player.ch.look.female != 0;
    if (score >= 60) return "Saint";
    if (score >= 20) return fem ? "Good Girl" : "Good Boy";
    if (score >= -10) return "Tourist";
    if (score >= -40) return "Troublemaker";
    if (score >= -120) return "Criminal";
    if (score >= -300) return "Psychotic";
    return "Irredeemable";
}
static u32 karma_color(int score) {
    if (score >= 20) return rgba8(110, 230, 160);
    if (score >= -10) return rgba8(230, 230, 230);
    if (score >= -40) return rgba8(255, 210, 90);
    if (score >= -120) return rgba8(255, 140, 70);
    if (score >= -300) return rgba8(255, 70, 90);
    return rgba8(200, 40, 255);
}

// ---------------------------------------------------------------------
//  Shared drawing helpers
// ---------------------------------------------------------------------
struct MenuState {
    int tab;
    int cat;
    int item;
    int focus;          // 0 categories, 1 options
    float scroll;
    int gameSel;
    float t;
    bool fromTitle;     // settings opened from the title screen
    int titleSel;
    float mapZoom;
    v2 mapCenter;
};
static MenuState g_menu;

static inline u32 CA(int r, int g, int b, int a) { return rgba8(r, g, b, a); }
static const u32 ACC1 = 0xFFB45AFF;   // rgba8 packed: pink   (255, 90, 180)
static const u32 ACC2 = 0xFFDCE13D;   // rgba8 packed: teal   (61, 225, 220)

static bool mouse_in(float x, float y, float w, float h) {
    return g_in.mx >= x && g_in.mx < x + w && g_in.my >= y && g_in.my < y + h;
}
static bool g_mouseMoved;

// horizontal gradient rectangle
static void ui_rect_hgrad(float x, float y, float w, float h, u32 c0, u32 c1) {
    ui_set_tex(g_ui.whiteTex);
    UIVtx* v = g_ui.verts.push_n(6);
    u32 m = ui_mode(0);
    UIVtx a = {x, y, 0, 0, c0, m}, b = {x + w, y, 0, 0, c1, m}, c = {x + w, y + h, 0, 0, c1, m}, d = {x, y + h, 0, 0, c0, m};
    v[0] = a; v[1] = b; v[2] = c; v[3] = a; v[4] = c; v[5] = d;
}
static void ui_rect_vgrad(float x, float y, float w, float h, u32 c0, u32 c1) {
    ui_set_tex(g_ui.whiteTex);
    UIVtx* v = g_ui.verts.push_n(6);
    u32 m = ui_mode(0);
    UIVtx a = {x, y, 0, 0, c0, m}, b = {x + w, y, 0, 0, c0, m}, c = {x + w, y + h, 0, 0, c1, m}, d = {x, y + h, 0, 0, c1, m};
    v[0] = a; v[1] = b; v[2] = c; v[3] = a; v[4] = c; v[5] = d;
}
// chevron arrow (dir -1 left, +1 right)
static void ui_chevron(float cx, float cy, float r, int dir, u32 col) {
    ui_tri(V2(cx - r * 0.5f * dir, cy - r), V2(cx + r * 0.6f * dir, cy), V2(cx - r * 0.5f * dir, cy + r), col);
}

static void menu_logo(float x, float y, float size) {
    ui_text(x + 3, y + 3, size, "NEON PALMS", CA(0, 0, 0, 150), ALIGN_LEFT, 0, 0.14f);
    ui_text(x, y, size, "NEON PALMS", CA(255, 255, 255, 255), ALIGN_LEFT, 0.0f, 0.14f);
    float w = ui_text_width("NEON PALMS", size);
    ui_rect_hgrad(x, y + size * 0.18f, w, size * 0.07f, rgba8(255, 90, 180), rgba8(61, 225, 220));
}

// ---------------------------------------------------------------------
//  Content: settings tab
// ---------------------------------------------------------------------
static int cat_items(int cat, int* out, int maxOut) {
    int n = 0;
    for (int i = 0; i < g_nSet && n < maxOut; i++) if (g_set[i].cat == cat) out[n++] = i;
    return n;
}

static const char* KEY_ROWS[][2] = {
    {"Move", "W A S D"}, {"Sprint", "Shift"}, {"Jump / parachute", "Space"}, {"Enter / exit vehicle", "F"},
    {"Aim", "Right mouse"}, {"Shoot / punch", "Left mouse"}, {"Reload", "R"}, {"Weapon wheel", "Hold Tab"},
    {"Choose weapon", "1 - 9 / mouse wheel"}, {"Camera view", "V"}, {"Map", "M"}, {"Phone (spawn, weather)", "P"},
    {"Switch character", "F4"}, {"Pause menu", "Esc"}, {"Fullscreen", "F11"}, {"Car: gas / brake", "W / S"},
    {"Car: handbrake", "Space"}, {"Car: horn / siren", "H / G"}, {"Radio station", "R (in a vehicle)"},
    {"Helicopter up / down", "Shift / Ctrl"}, {"Plane throttle", "Shift / Ctrl"}, {"Aircraft rudder", "Q / E"},
};

static void draw_settings_tab(float x0, float y0, float w, float h) {
    float s = g_ui.scale;
    float catW = 360 * s;
    float rowH = 56 * s;
    // category list (left)
    ui_rect(x0, y0, catW, h, CA(10, 10, 22, 170));
    for (int c = 0; c < CAT_COUNT; c++) {
        float y = y0 + 16 * s + c * rowH;
        bool sel = g_menu.cat == c;
        bool hover = mouse_in(x0, y, catW, rowH);
        if (sel) {
            ui_rect_hgrad(x0, y, catW, rowH - 4 * s, g_menu.focus == 0 ? rgba8(255, 90, 180, 230) : rgba8(255, 90, 180, 120), rgba8(255, 90, 180, 30));
        } else if (hover) ui_rect(x0, y, catW, rowH - 4 * s, CA(255, 255, 255, 25));
        ui_text(x0 + 28 * s, y + rowH * 0.62f, 27 * s, CAT_NAMES[c], sel ? CA(255, 255, 255, 255) : CA(200, 200, 215, 230));
        if (sel) ui_chevron(x0 + catW - 26 * s, y + rowH * 0.45f, 8 * s, 1, CA(255, 255, 255, 220));
    }
    // option list (right)
    float ox = x0 + catW + 40 * s, ow = w - catW - 40 * s;
    ui_rect(ox, y0, ow, h, CA(10, 10, 22, 150));
    ui_text(ox + 30 * s, y0 + 52 * s, 34 * s, CAT_NAMES[g_menu.cat], CA(255, 255, 255, 255), ALIGN_LEFT, 0, 0.08f);
    ui_rect_hgrad(ox + 30 * s, y0 + 66 * s, 220 * s, 3 * s, rgba8(61, 225, 220), rgba8(61, 225, 220, 0));
    float listY = y0 + 100 * s, listH = h - 100 * s - 120 * s;
    char buf[128];
    if (g_menu.cat == CAT_KEYS) {
        int n = ARRAY_COUNT(KEY_ROWS);
        float kh = 40 * s;
        for (int i = 0; i < n; i++) {
            float y = listY + i * kh;
            if (y + kh > y0 + h - 20 * s) break;
            if (i % 2 == 0) ui_rect(ox + 20 * s, y, ow - 40 * s, kh, CA(255, 255, 255, 10));
            ui_text(ox + 40 * s, y + kh * 0.68f, 23 * s, KEY_ROWS[i][0], CA(220, 220, 230, 255));
            ui_text(ox + ow - 40 * s, y + kh * 0.68f, 23 * s, KEY_ROWS[i][1], CA(61, 225, 220, 255), ALIGN_RIGHT);
        }
        return;
    }
    int idx[MAX_SETTING_ITEMS];
    int n = cat_items(g_menu.cat, idx, MAX_SETTING_ITEMS);
    int visible = maxi(1, (int)(listH / rowH));
    float maxScroll = maxf(0.0f, (float)(n - visible));
    if (g_menu.focus == 1) {
        if (g_menu.item < g_menu.scroll) g_menu.scroll = (float)g_menu.item;
        if (g_menu.item >= g_menu.scroll + visible) g_menu.scroll = (float)(g_menu.item - visible + 1);
    }
    g_menu.scroll = clampf(g_menu.scroll, 0.0f, maxScroll);
    int first = (int)g_menu.scroll;
    for (int k = first; k < n && k < first + visible; k++) {
        const SettingItem& it = g_set[idx[k]];
        float y = listY + (k - first) * rowH;
        bool sel = g_menu.focus == 1 && g_menu.item == k;
        if (sel) ui_rect_hgrad(ox + 20 * s, y, ow - 40 * s, rowH - 6 * s, rgba8(255, 255, 255, 46), rgba8(255, 255, 255, 12));
        else if (k % 2 == 0) ui_rect(ox + 20 * s, y, ow - 40 * s, rowH - 6 * s, CA(255, 255, 255, 8));
        if (sel) ui_rect(ox + 20 * s, y, 5 * s, rowH - 6 * s, rgba8(255, 90, 180));
        ui_text(ox + 44 * s, y + rowH * 0.6f, 25 * s, it.label, sel ? CA(255, 255, 255, 255) : CA(215, 215, 228, 240));
        setting_value_text(it, buf, sizeof(buf));
        float vx = ox + ow - 70 * s;
        u32 vc = sel ? CA(255, 255, 255, 255) : CA(61, 225, 220, 255);
        if (it.type == ST_FLOAT) {
            // slider bar
            float t = saturate((*(float*)it.ptr - it.mn) / maxf(it.mx - it.mn, 1e-4f));
            float bw = 220 * s, bx = vx - bw - 90 * s, by = y + rowH * 0.42f;
            ui_rect(bx, by, bw, 6 * s, CA(255, 255, 255, 40));
            ui_rect_hgrad(bx, by, bw * t, 6 * s, rgba8(255, 90, 180), rgba8(61, 225, 220));
            ui_circle(bx + bw * t, by + 3 * s, 8 * s, CA(255, 255, 255, 255), 14);
            ui_text(vx, y + rowH * 0.6f, 24 * s, buf, vc, ALIGN_RIGHT);
        } else if (it.type == ST_BUTTON) {
            ui_text(vx, y + rowH * 0.6f, 22 * s, buf, sel ? CA(255, 255, 255, 255) : CA(160, 160, 175, 255), ALIGN_RIGHT);
        } else {
            ui_text(vx - 20 * s, y + rowH * 0.6f, 24 * s, buf, vc, ALIGN_RIGHT);
            if (sel) {
                float tw = ui_text_width(buf, 24 * s);
                ui_chevron(vx - 20 * s - tw - 22 * s, y + rowH * 0.45f, 7 * s, -1, CA(255, 255, 255, 230));
                ui_chevron(vx + 6 * s, y + rowH * 0.45f, 7 * s, 1, CA(255, 255, 255, 230));
            }
        }
    }
    if (n > visible) {
        // scrollbar
        float sbH = listH * visible / n, sbY = listY + (listH - sbH) * (g_menu.scroll / maxf(maxScroll, 1.0f));
        ui_rect(ox + ow - 14 * s, listY, 4 * s, listH, CA(255, 255, 255, 30));
        ui_rect(ox + ow - 14 * s, sbY, 4 * s, sbH, CA(255, 255, 255, 160));
    }
    // description box
    float dy = y0 + h - 100 * s;
    ui_rect(ox + 20 * s, dy, ow - 40 * s, 80 * s, CA(0, 0, 0, 120));
    if (g_menu.focus == 1 && g_menu.item < n) {
        const SettingItem& it = g_set[idx[g_menu.item]];
        ui_text(ox + 44 * s, dy + 48 * s, 22 * s, it.desc, CA(225, 225, 235, 255));
    } else {
        ui_text(ox + 44 * s, dy + 48 * s, 22 * s, "Choose a category on the left and press ENTER.", CA(180, 180, 195, 255));
    }
    if (g_menu.cat == CAT_UPDATES) {
        char ub[200];
        updater_status_text(ub, sizeof(ub));
        ui_text(ox + 44 * s, listY + 5 * rowH + 40 * s, 24 * s, ub, CA(255, 220, 120, 255));
        if (g_upd.state == UPD_DOWNLOADING && g_upd.total > 0) {
            float t = (float)((double)g_upd.done / (double)g_upd.total);
            ui_rect(ox + 44 * s, listY + 5 * rowH + 60 * s, 500 * s, 8 * s, CA(255, 255, 255, 40));
            ui_rect_hgrad(ox + 44 * s, listY + 5 * rowH + 60 * s, 500 * s * saturate(t), 8 * s, rgba8(255, 90, 180), rgba8(61, 225, 220));
        }
        snprintf(ub, sizeof(ub), "Installed: version %s, build %d", NP_VERSION_NAME, NP_BUILD);
        ui_text(ox + 44 * s, listY + 5 * rowH + 100 * s, 21 * s, ub, CA(190, 190, 205, 255));
    }
}

static void settings_tab_input() {
    float s = g_ui.scale;
    int idx[MAX_SETTING_ITEMS];
    int n = cat_items(g_menu.cat, idx, MAX_SETTING_ITEMS);
    bool up = keyp(KEY_UP) || keyp(KEY_W) || padp(PAD_UP);
    bool down = keyp(KEY_DOWN) || keyp(KEY_S) || padp(PAD_DOWN);
    bool left = keyp(KEY_LEFT) || keyp(KEY_A) || padp(PAD_LEFT);
    bool right = keyp(KEY_RIGHT) || keyp(KEY_D) || padp(PAD_RIGHT);
    bool ok = keyp(KEY_ENTER) || keyp(KEY_SPACE) || padp(PAD_A);
    if (g_menu.focus == 0) {
        if (up) { g_menu.cat = (g_menu.cat + CAT_COUNT - 1) % CAT_COUNT; audio_play_2d(SND_BLIP, 0.3f); }
        if (down) { g_menu.cat = (g_menu.cat + 1) % CAT_COUNT; audio_play_2d(SND_BLIP, 0.3f); }
        if ((ok || right) && g_menu.cat != CAT_KEYS && n > 0) { g_menu.focus = 1; g_menu.item = 0; g_menu.scroll = 0; audio_play_2d(SND_BLIP, 0.4f); }
    } else {
        if (up) { g_menu.item = (g_menu.item + n - 1) % maxi(n, 1); audio_play_2d(SND_BLIP, 0.3f); }
        if (down) { g_menu.item = (g_menu.item + 1) % maxi(n, 1); audio_play_2d(SND_BLIP, 0.3f); }
        if (g_menu.item < n) {
            if (left) setting_change(idx[g_menu.item], -1);
            if (right) setting_change(idx[g_menu.item], 1);
            if (ok) setting_change(idx[g_menu.item], 0);
        }
        if (keyp(KEY_BACKSPACE)) g_menu.focus = 0;
    }
    // mouse
    float W_ = g_ui.w, H_ = g_ui.h;
    float cw = minf(W_ - 160 * s, 1700 * s);
    float x0 = (W_ - cw) * 0.5f, y0 = 200 * s;
    float catW = 360 * s, rowH = 56 * s;
    for (int c = 0; c < CAT_COUNT; c++) {
        float y = y0 + 16 * s + c * rowH;
        if (mouse_in(x0, y, catW, rowH) && g_in.mpressed[0]) {
            g_menu.cat = c; g_menu.focus = (c == CAT_KEYS) ? 0 : 1; g_menu.item = 0; g_menu.scroll = 0;
            audio_play_2d(SND_BLIP, 0.4f);
        }
    }
    float ox = x0 + catW + 40 * s, ow = cw - catW - 40 * s;
    float h = H_ - y0 - 140 * s;
    float listY = y0 + 100 * s, listH = h - 220 * s;
    int visible = maxi(1, (int)(listH / rowH));
    if (mouse_in(ox, listY, ow, listH) && g_menu.cat != CAT_KEYS) {
        int k = (int)g_menu.scroll + (int)((g_in.my - listY) / rowH);
        if (k >= 0 && k < n && k < (int)g_menu.scroll + visible) {
            if (g_mouseMoved) { g_menu.focus = 1; g_menu.item = k; }
            if (g_in.mpressed[0]) {
                g_menu.focus = 1; g_menu.item = k;
                const SettingItem& it = g_set[idx[k]];
                float vx = ox + ow - 70 * s;
                if (it.type == ST_FLOAT) {
                    float bw = 220 * s, bx = vx - bw - 90 * s;
                    if (g_in.mx >= bx - 10 * s && g_in.mx <= bx + bw + 10 * s) {
                        float t = saturate((g_in.mx - bx) / bw);
                        float v = it.mn + (it.mx - it.mn) * t;
                        *(float*)it.ptr = clampf(roundf(v / it.step) * it.step, it.mn, it.mx);
                        setting_apply(it);
                    } else setting_change(idx[k], g_in.mx < ox + ow * 0.5f ? -1 : 1);
                } else if (it.type == ST_BUTTON) setting_change(idx[k], 0);
                else setting_change(idx[k], g_in.mx < vx - 120 * s ? -1 : 1);
            }
        }
        if (g_in.wheel != 0) g_menu.scroll -= g_in.wheel;
    }
}

// ---------------------------------------------------------------------
//  Content: stats tab
// ---------------------------------------------------------------------
static void draw_stats_tab(float x0, float y0, float w, float h) {
    float s = g_ui.scale;
    const Stats& st = *G.st;
    ui_rect(x0, y0, w, h, CA(10, 10, 22, 160));
    int ks = karma_score();
    const char* title = karma_title(ks);
    // karma card
    float cw = 560 * s;
    ui_rect_vgrad(x0 + 30 * s, y0 + 30 * s, cw, 300 * s, CA(40, 18, 60, 220), CA(15, 10, 30, 220));
    ui_text(x0 + 60 * s, y0 + 80 * s, 24 * s, "REPUTATION", CA(200, 190, 230, 255));
    ui_text(x0 + 60 * s, y0 + 160 * s, 68 * s, title, karma_color(ks), ALIGN_LEFT, 0, 0.1f);
    // meter from Irredeemable (left) to Saint (right)
    float mx = x0 + 60 * s, my = y0 + 220 * s, mw = cw - 60 * s;
    ui_rect_hgrad(mx, my, mw * 0.5f, 12 * s, rgba8(200, 40, 255), rgba8(255, 200, 90));
    ui_rect_hgrad(mx + mw * 0.5f, my, mw * 0.5f, 12 * s, rgba8(255, 200, 90), rgba8(110, 230, 160));
    float t = saturate((ks + 300.0f) / 380.0f);
    ui_circle(mx + mw * t, my + 6 * s, 13 * s, CA(255, 255, 255, 255), 16);
    ui_text(mx, my + 50 * s, 18 * s, "Irredeemable", CA(200, 120, 255, 255));
    ui_text(mx + mw, my + 50 * s, 18 * s, "Saint", CA(110, 230, 160, 255), ALIGN_RIGHT);
    char buf[128];
    snprintf(buf, sizeof(buf), "Karma %+d", ks);
    ui_text(mx + mw * 0.5f, my + 50 * s, 18 * s, buf, CA(230, 230, 240, 255), ALIGN_CENTER);
    // numbers
    struct Row { const char* k; char v[48]; } rows[24];
    int n = 0;
    auto add = [&](const char* k, const char* fmt, double v) { if (n < 24) { rows[n].k = k; snprintf(rows[n].v, 48, fmt, v); n++; } };
    float tp = st.playTime;
    add("Time played", "%.0f min", tp / 60.0f);
    add("Money earned", "$%.0f", (double)st.moneyEarned);
    add("Missions completed", "%.0f", (double)st.missionsDone);
    add("Taxi fares", "%.0f", (double)st.taxiFares);
    add("Races won", "%.0f", (double)st.racesWon);
    add("Stunt jumps", "%.0f", (double)st.stuntsDone);
    add("Good deeds", "%.0f", (double)st.goodDeeds);
    add("Distance driven", G.settings.imperial ? "%.1f mi" : "%.1f km", st.distDriven / (G.settings.imperial ? 1609.0f : 1000.0f));
    add("Distance flown", G.settings.imperial ? "%.1f mi" : "%.1f km", st.distFlown / (G.settings.imperial ? 1609.0f : 1000.0f));
    add("Distance on foot", G.settings.imperial ? "%.1f mi" : "%.1f km", st.distWalked / (G.settings.imperial ? 1609.0f : 1000.0f));
    add("Cars stolen", "%.0f", (double)st.carsStolen);
    add("Vehicles destroyed", "%.0f", (double)st.carsDestroyed);
    add("Shots fired", "%.0f", (double)st.shotsFired);
    add("Headshots", "%.0f", (double)st.headshots);
    add("Gang members taken down", "%.0f", (double)st.gangKills);
    add("Civilians hurt fatally", "%.0f", (double)st.civKills);
    add("Police officers down", "%.0f", (double)st.copKills);
    add("People run over", "%.0f", (double)st.pedsRunOver);
    add("Highest wanted level", "%.0f", (double)st.wantedMax);
    add("Times busted", "%.0f", (double)st.arrests);
    add("Times knocked out", "%.0f", (double)st.deaths);
    float colX = x0 + 640 * s, colW = (w - 680 * s) * 0.5f;
    for (int i = 0; i < n; i++) {
        int col = i / 11, row = i % 11;
        float x = colX + col * (colW + 20 * s), y = y0 + 40 * s + row * 52 * s;
        if (row % 2 == 0) ui_rect(x, y, colW, 48 * s, CA(255, 255, 255, 10));
        ui_text(x + 18 * s, y + 32 * s, 22 * s, rows[i].k, CA(210, 210, 225, 255));
        ui_text(x + colW - 18 * s, y + 32 * s, 22 * s, rows[i].v, CA(255, 255, 255, 255), ALIGN_RIGHT);
    }
}

// ---------------------------------------------------------------------
//  Content: map tab (zoom with the wheel, drag to pan, click = waypoint)
// ---------------------------------------------------------------------
static void map_story_icons(float ox, float oy, float size, float x0, float y0, float w, float h);   // shops.cpp

static void draw_map_tab(float x0, float y0, float w, float h) {
    float s = g_ui.scale;
    ui_rect(x0, y0, w, h, CA(8, 14, 26, 230));
    float size = minf(w, h) * g_menu.mapZoom;
    float cx = x0 + w * 0.5f, cy = y0 + h * 0.5f;
    float ox = cx - size * (g_menu.mapCenter.x + 0.5f), oy = cy - size * (g_menu.mapCenter.y + 0.5f);
    // visible part of the map image, clipped to the panel
    float ix0 = maxf(ox, x0), iy0 = maxf(oy, y0), ix1 = minf(ox + size, x0 + w), iy1 = minf(oy + size, y0 + h);
    if (ix1 > ix0 && iy1 > iy0)
        ui_image(WG.mapTex, ix0, iy0, ix1 - ix0, iy1 - iy0, V2((ix0 - ox) / size, (iy0 - oy) / size), V2((ix1 - ox) / size, (iy1 - oy) / size), CA(255, 255, 255, 255));
    auto toMap = [&](v3 wp, float* x, float* y) {
        v2 uv = world_to_map_uv(wp);
        *x = ox + uv.x * size;
        *y = oy + uv.y * size;
        return *x > x0 + 6 && *x < x0 + w - 6 && *y > y0 + 6 && *y < y0 + h - 6;
    };
    float x, y;
    struct Lbl { v3 p; const char* t; } labels[] = {
        {DOWNTOWN_CENTER, "DOWNTOWN"}, {V3(1180, 0, 300), "CORAL BEACH"}, {V3(-100, 0, -200), "MIDTOWN"},
        {V3(400, 0, 800), "PALM GARDENS"}, {V3(800, 0, -900), "PORT BRAVA"}, {V3(-800, 0, 920), "AIRPORT"},
        {MOUNTAIN_CENTER, "MONTE SOL"}, {SWAMP_CENTER, "MANGROVE BAYOU"}, {V3(-650, 0, 0), "WEST GARDENS"}};
    for (int i = 0; i < ARRAY_COUNT(labels); i++)
        if (toMap(labels[i].p, &x, &y)) ui_text_shadow(x, y, 20 * s * sqrtf(g_menu.mapZoom), labels[i].t, CA(255, 255, 255, 220), ALIGN_CENTER);
    for (int i = 0; i < MAX_PICKUPS; i++) {
        if (!g_pick[i].active || !g_pick[i].fixed) continue;
        if (!toMap(g_pick[i].p, &x, &y)) continue;
        u32 c = g_pick[i].kind == PK_WEAPON ? CA(255, 160, 60, 255) : (g_pick[i].kind == PK_HEALTH ? CA(90, 230, 120, 255) : CA(90, 150, 255, 255));
        ui_circle(x, y, 5 * s, CA(0, 0, 0, 200), 10);
        ui_circle(x, y, 4 * s, c, 10);
    }
    for (int i = 0; i < g_nRaces; i++)
        if (toMap(race_marker_pos(i), &x, &y)) { ui_rect(x - 6 * s, y - 6 * s, 12 * s, 12 * s, CA(60, 220, 255, 255)); }
    map_story_icons(ox, oy, size, x0, y0, w, h);
    if (G.hasWaypoint && toMap(G.waypoint, &x, &y)) ui_star(x, y, 12 * s, CA(255, 80, 200, 255));
    Player& p = G.player;
    v3 pp = p.vehicle >= 0 ? g_veh[p.vehicle].rb.pos : p.ch.pos;
    if (toMap(pp, &x, &y)) {
        float pyaw = p.vehicle >= 0 ? yaw_of(qforward(g_veh[p.vehicle].rb.rot)) : p.ch.yaw;
        float a = -pyaw - PI * 0.5f, ar = 12 * s;
        ui_circle(x, y, ar * 1.2f, CA(0, 0, 0, 120), 16);
        ui_tri(V2(x + cosf(a) * ar * 1.4f, y + sinf(a) * ar * 1.4f), V2(x + cosf(a + 2.4f) * ar, y + sinf(a + 2.4f) * ar), V2(x, y), CA(255, 255, 255, 255));
        ui_tri(V2(x + cosf(a) * ar * 1.4f, y + sinf(a) * ar * 1.4f), V2(x, y), V2(x + cosf(a - 2.4f) * ar, y + sinf(a - 2.4f) * ar), CA(255, 255, 255, 255));
    }
    // legend
    float lx = x0 + 24 * s, ly = y0 + 24 * s;
    ui_rect(lx, ly, 330 * s, 190 * s, CA(0, 0, 0, 160));
    ui_text(lx + 20 * s, ly + 42 * s, 30 * s, "ISLA BRAVA", rgba8(255, 90, 180), ALIGN_LEFT, 0, 0.1f);
    ui_circle(lx + 30 * s, ly + 78 * s, 5 * s, CA(255, 160, 60, 255), 10); ui_text(lx + 46 * s, ly + 85 * s, 18 * s, "Weapon", CA(230, 230, 240, 255));
    ui_circle(lx + 30 * s, ly + 106 * s, 5 * s, CA(90, 230, 120, 255), 10); ui_text(lx + 46 * s, ly + 113 * s, 18 * s, "Health", CA(230, 230, 240, 255));
    ui_circle(lx + 30 * s, ly + 134 * s, 5 * s, CA(90, 150, 255, 255), 10); ui_text(lx + 46 * s, ly + 141 * s, 18 * s, "Armor", CA(230, 230, 240, 255));
    ui_rect(lx + 24 * s, ly + 156 * s, 12 * s, 12 * s, CA(60, 220, 255, 255)); ui_text(lx + 46 * s, ly + 169 * s, 18 * s, "Race", CA(230, 230, 240, 255));
    ui_text(x0 + w - 24 * s, y0 + h - 22 * s, 18 * s, "Click: waypoint   Right click: clear   Wheel: zoom   Drag: move", CA(200, 200, 210, 220), ALIGN_RIGHT);
}

static void map_tab_input(float x0, float y0, float w, float h) {
    float size = minf(w, h) * g_menu.mapZoom;
    if (mouse_in(x0, y0, w, h) && g_in.wheel != 0) g_menu.mapZoom = clampf(g_menu.mapZoom * (g_in.wheel > 0 ? 1.25f : 0.8f), 1.0f, 8.0f);
    static int dragX, dragY;
    static bool dragging, moved;
    if (g_in.mpressed[0] && mouse_in(x0, y0, w, h)) { dragging = true; moved = false; dragX = g_in.mx; dragY = g_in.my; }
    if (dragging && g_in.mdown[0]) {
        int dx = g_in.mx - dragX, dy = g_in.my - dragY;
        if (abs(dx) + abs(dy) > 3) moved = true;
        g_menu.mapCenter.x -= dx / size;
        g_menu.mapCenter.y -= dy / size;
        dragX = g_in.mx; dragY = g_in.my;
    }
    if (g_in.mreleased[0] && dragging) {
        dragging = false;
        if (!moved) {
            float cx = x0 + w * 0.5f, cy = y0 + h * 0.5f;
            float ox = cx - size * (g_menu.mapCenter.x + 0.5f), oy = cy - size * (g_menu.mapCenter.y + 0.5f);
            float u = (g_in.mx - ox) / size, v = (g_in.my - oy) / size;
            if (u >= 0 && u <= 1 && v >= 0 && v <= 1) {
                G.waypoint = V3(u * WORLD_SIZE - WORLD_HALF, 0, v * WORLD_SIZE - WORLD_HALF);
                G.hasWaypoint = true;
                audio_play_2d(SND_BLIP, 0.6f);
            }
        }
    }
    if (g_in.mpressed[1] && mouse_in(x0, y0, w, h)) G.hasWaypoint = false;
    // keyboard / pad panning
    float pan = 0.6f / g_menu.mapZoom * (1.0f / 60.0f);
    if (key(KEY_LEFT) || (g_in.pad && g_in.lx < -0.3f)) g_menu.mapCenter.x -= pan;
    if (key(KEY_RIGHT) || (g_in.pad && g_in.lx > 0.3f)) g_menu.mapCenter.x += pan;
    if (key(KEY_UP) || (g_in.pad && g_in.ly > 0.3f)) g_menu.mapCenter.y -= pan;
    if (key(KEY_DOWN) || (g_in.pad && g_in.ly < -0.3f)) g_menu.mapCenter.y += pan;
    g_menu.mapCenter.x = clampf(g_menu.mapCenter.x, -0.5f, 0.5f);
    g_menu.mapCenter.y = clampf(g_menu.mapCenter.y, -0.5f, 0.5f);
}

// ---------------------------------------------------------------------
//  Content: game tab
// ---------------------------------------------------------------------
static const char* GAME_ITEMS[] = {"Resume", "Save game", "Quit to title screen", "Quit to desktop"};

static void draw_game_tab(float x0, float y0, float w, float h) {
    float s = g_ui.scale;
    ui_rect(x0, y0, w, h, CA(10, 10, 22, 160));
    float lw = 560 * s, rowH = 70 * s;
    for (int i = 0; i < ARRAY_COUNT(GAME_ITEMS); i++) {
        float y = y0 + 40 * s + i * (rowH + 10 * s);
        bool sel = g_menu.gameSel == i;
        if (sel) ui_rect_hgrad(x0 + 40 * s, y, lw, rowH, rgba8(255, 90, 180, 220), rgba8(255, 90, 180, 40));
        else ui_rect(x0 + 40 * s, y, lw, rowH, CA(255, 255, 255, 14));
        ui_text(x0 + 74 * s, y + rowH * 0.64f, 30 * s, GAME_ITEMS[i], CA(255, 255, 255, sel ? 255 : 210));
    }
    // right side: current save info
    float ix = x0 + lw + 120 * s;
    ui_text(ix, y0 + 80 * s, 26 * s, "PLAYING AS", CA(190, 190, 210, 255));
    ui_text(ix, y0 + 140 * s, 52 * s, HERO_FULL[G.hero], hex3(HERO_COLORS[G.hero]).x > 0 ? rgbaf(hex3(HERO_COLORS[G.hero])) : CA(255, 255, 255, 255), ALIGN_LEFT, 0, 0.08f);
    char buf[96];
    snprintf(buf, sizeof(buf), "Money  $%d", G.money);
    ui_text(ix, y0 + 200 * s, 26 * s, buf, CA(120, 255, 160, 255));
    int hh = (int)G.hours, mm = (int)((G.hours - hh) * 60);
    snprintf(buf, sizeof(buf), "Time on the island  %02d:%02d", hh, mm);
    ui_text(ix, y0 + 240 * s, 24 * s, buf, CA(230, 230, 240, 255));
    char ub[200];
    updater_status_text(ub, sizeof(ub));
    ui_text(ix, y0 + h - 40 * s, 20 * s, ub, CA(200, 200, 215, 220));
}

// ---------------------------------------------------------------------
//  Content: story tab (filled by story.cpp through story_tab_draw)
// ---------------------------------------------------------------------
static void story_tab_draw(float x0, float y0, float w, float h);

// ---------------------------------------------------------------------
//  Pause menu frame
// ---------------------------------------------------------------------
static void pause_frame_rects(float* x0, float* y0, float* w, float* h) {
    float s = g_ui.scale;
    float W_ = g_ui.w, H_ = g_ui.h;
    *w = minf(W_ - 160 * s, 1700 * s);
    *x0 = (W_ - *w) * 0.5f;
    *y0 = 200 * s;
    *h = H_ - *y0 - 140 * s;
}

static void pause_menu_draw() {
    float s = g_ui.scale;
    float W_ = g_ui.w, H_ = g_ui.h;
    g_menu.t += 1.0f / 60.0f;
    ui_rect_vgrad(0, 0, W_, H_, CA(8, 4, 20, 225), CA(4, 2, 10, 240));
    ui_rect_hgrad(0, 0, W_, 6 * s, rgba8(255, 90, 180), rgba8(61, 225, 220));
    float x0, y0, w, h;
    pause_frame_rects(&x0, &y0, &w, &h);
    // header
    menu_logo(x0, 92 * s, 54 * s);
    char buf[128];
    snprintf(buf, sizeof(buf), "%s", HERO_FULL[G.hero]);
    ui_text(x0 + w, 66 * s, 26 * s, buf, CA(255, 255, 255, 240), ALIGN_RIGHT);
    int hh = (int)G.hours, mm = (int)((G.hours - hh) * 60);
    snprintf(buf, sizeof(buf), "$%d    %02d:%02d", G.money, hh, mm);
    ui_text(x0 + w, 100 * s, 24 * s, buf, CA(120, 255, 160, 240), ALIGN_RIGHT);
    // tabs
    float tx = x0, ty = 150 * s;
    ui_text(tx - 50 * s, ty + 28 * s, 20 * s, "Q", CA(180, 180, 200, 200), ALIGN_CENTER);
    for (int i = 0; i < TAB_COUNT; i++) {
        float tw = ui_text_width(TAB_NAMES[i], 28 * s) + 60 * s;
        bool sel = g_menu.tab == i;
        bool hover = mouse_in(tx, ty, tw, 44 * s);
        if (sel) {
            ui_rect(tx, ty, tw, 44 * s, CA(255, 255, 255, 230));
            ui_text(tx + tw * 0.5f, ty + 32 * s, 28 * s, TAB_NAMES[i], CA(20, 10, 30, 255), ALIGN_CENTER);
        } else {
            ui_rect(tx, ty, tw, 44 * s, CA(255, 255, 255, hover ? 40 : 18));
            ui_text(tx + tw * 0.5f, ty + 32 * s, 28 * s, TAB_NAMES[i], CA(220, 220, 235, 230), ALIGN_CENTER);
        }
        tx += tw + 8 * s;
    }
    ui_text(tx + 30 * s, ty + 28 * s, 20 * s, "E", CA(180, 180, 200, 200), ALIGN_CENTER);
    // content
    switch (g_menu.tab) {
        case TAB_MAP: draw_map_tab(x0, y0 + 10 * s, w, h); break;
        case TAB_STORY: story_tab_draw(x0, y0 + 10 * s, w, h); break;
        case TAB_STATS: draw_stats_tab(x0, y0 + 10 * s, w, h); break;
        case TAB_SETTINGS: draw_settings_tab(x0, y0 + 10 * s, w, h); break;
        case TAB_GAME: draw_game_tab(x0, y0 + 10 * s, w, h); break;
    }
    // footer hints
    const char* hint = g_menu.tab == TAB_SETTINGS
                           ? (g_menu.focus == 0 ? "Up / Down: category     ENTER: open     Q / E: tabs     ESC: resume"
                                                : "Up / Down: option     Left / Right: change     BACKSPACE: categories     ESC: back")
                           : "Q / E: switch tab     ENTER: select     ESC: resume";
    ui_text(W_ * 0.5f, H_ - 50 * s, 21 * s, hint, CA(200, 200, 215, 220), ALIGN_CENTER);
}

static void pause_open(int tab) {
    G.mode = GM_PAUSE;
    g_menu.tab = tab;
    g_menu.focus = 0;
    g_menu.gameSel = 0;
    g_menu.mapZoom = 1.0f;
    v3 pp = G.player.vehicle >= 0 ? g_veh[G.player.vehicle].rb.pos : G.player.ch.pos;
    v2 uv = world_to_map_uv(pp);
    g_menu.mapCenter = V2(clampf(uv.x - 0.5f, -0.5f, 0.5f), clampf(uv.y - 0.5f, -0.5f, 0.5f));
    settings_sync_ui_values();
    plat_capture_mouse(false);
    audio_play_2d(SND_SWOOSH_UI, 0.4f);
}

static void pause_close() {
    if (g_menu.fromTitle) { G.mode = GM_TITLE; g_menu.fromTitle = false; return; }
    G.mode = GM_PLAY;
    plat_capture_mouse(true);
}

// returns false to quit the game
static bool pause_menu_input() {
    float s = g_ui.scale;
    static int lmx = -1, lmy = -1;
    g_mouseMoved = g_in.mx != lmx || g_in.my != lmy;
    lmx = g_in.mx; lmy = g_in.my;
    bool settingsSub = g_menu.tab == TAB_SETTINGS && g_menu.focus == 1;
    // tab switching
    int dt = 0;
    if (keyp(KEY_Q) || padp(PAD_LB)) dt = -1;
    if (keyp(KEY_E) || padp(PAD_RB)) dt = 1;
    if (dt && !g_menu.fromTitle) { g_menu.tab = (g_menu.tab + dt + TAB_COUNT) % TAB_COUNT; g_menu.focus = 0; audio_play_2d(SND_SWOOSH_UI, 0.3f); }
    {
        float x0, y0, w, h;
        pause_frame_rects(&x0, &y0, &w, &h);
        float tx = x0, ty = 150 * s;
        for (int i = 0; i < TAB_COUNT; i++) {
            float tw = ui_text_width(TAB_NAMES[i], 28 * s) + 60 * s;
            if (g_in.mpressed[0] && mouse_in(tx, ty, tw, 44 * s) && !g_menu.fromTitle) { g_menu.tab = i; g_menu.focus = 0; audio_play_2d(SND_SWOOSH_UI, 0.3f); }
            tx += tw + 8 * s;
        }
        switch (g_menu.tab) {
            case TAB_MAP: map_tab_input(x0, y0 + 10 * s, w, h); break;
            case TAB_SETTINGS: settings_tab_input(); break;
            case TAB_GAME: {
                int n = ARRAY_COUNT(GAME_ITEMS);
                if (keyp(KEY_UP) || keyp(KEY_W) || padp(PAD_UP)) g_menu.gameSel = (g_menu.gameSel + n - 1) % n;
                if (keyp(KEY_DOWN) || keyp(KEY_S) || padp(PAD_DOWN)) g_menu.gameSel = (g_menu.gameSel + 1) % n;
                float lw = 560 * s, rowH = 70 * s;
                bool click = false;
                for (int i = 0; i < n; i++) {
                    float y = y0 + 10 * s + 40 * s + i * (rowH + 10 * s);
                    if (mouse_in(x0 + 40 * s, y, lw, rowH)) {
                        if (g_mouseMoved) g_menu.gameSel = i;
                        if (g_in.mpressed[0]) { g_menu.gameSel = i; click = true; }
                    }
                }
                if (click || keyp(KEY_ENTER) || keyp(KEY_SPACE) || padp(PAD_A)) {
                    audio_play_2d(SND_BLIP, 0.5f);
                    switch (g_menu.gameSel) {
                        case 0: pause_close(); break;
                        case 1: game_save(); msg_sub("Game saved", 2.0f); pause_close(); break;
                        case 2: game_save(); G.mode = GM_TITLE; g_menu.titleSel = 0; break;
                        case 3: game_save(); if (g_upd.state == UPD_READY) plat_install_update(g_upd.newPath); return false;
                    }
                }
            } break;
            default: break;
        }
    }
    if (keyp(KEY_ESCAPE) || padp(PAD_B) || padp(PAD_START)) {
        if (settingsSub && !padp(PAD_START)) g_menu.focus = 0;
        else pause_close();
    }
    return true;
}

// ---------------------------------------------------------------------
//  Title screen
// ---------------------------------------------------------------------
static const char* TITLE_ITEMS[] = {"PLAY", "SETTINGS", "CONTROLS", "QUIT"};

static void title_screen_draw() {
    float s = g_ui.scale;
    float W_ = g_ui.w, H_ = g_ui.h;
    float t = G.titleT;
    // cinematic bars + left shade for readability
    ui_rect_hgrad(0, 0, W_ * 0.55f, H_, CA(10, 4, 24, 210), CA(10, 4, 24, 0));
    ui_rect(0, 0, W_, 50 * s, CA(0, 0, 0, 255));
    ui_rect(0, H_ - 50 * s, W_, 50 * s, CA(0, 0, 0, 255));
    float x = 130 * s;
    menu_logo(x, 300 * s, 118 * s);
    ui_text(x + 4 * s, 360 * s, 26 * s, "ISLA BRAVA  -  an original open-world story", CA(61, 225, 220, 230));
    for (int i = 0; i < ARRAY_COUNT(TITLE_ITEMS); i++) {
        float y = 470 * s + i * 78 * s;
        bool sel = g_menu.titleSel == i;
        bool blocked = i == 0 && (g_upd.state == UPD_DOWNLOADING || g_upd.state == UPD_READY);
        if (sel) ui_rect_hgrad(x - 30 * s, y - 50 * s, 520 * s, 66 * s, rgba8(255, 90, 180, 200), rgba8(255, 90, 180, 0));
        ui_text(x, y, 44 * s, TITLE_ITEMS[i], blocked ? CA(140, 140, 150, 200) : CA(255, 255, 255, sel ? 255 : 190), ALIGN_LEFT, 0, 0.1f);
    }
    // updater status (bottom left)
    char ub[200];
    updater_status_text(ub, sizeof(ub));
    float uy = H_ - 120 * s;
    if (g_upd.state != UPD_IDLE) {
        ui_text(x, uy, 22 * s, ub, g_upd.state == UPD_FAILED || g_upd.state == UPD_OFFLINE ? CA(255, 160, 140, 230) : CA(255, 230, 150, 240));
        if (g_upd.state == UPD_DOWNLOADING) {
            float p = g_upd.total > 0 ? (float)((double)g_upd.done / (double)g_upd.total) : fract_f(t * 0.5f);
            ui_rect(x, uy + 14 * s, 460 * s, 8 * s, CA(255, 255, 255, 40));
            ui_rect_hgrad(x, uy + 14 * s, 460 * s * saturate(p), 8 * s, rgba8(255, 90, 180), rgba8(61, 225, 220));
        }
    }
    char vb[64];
    snprintf(vb, sizeof(vb), "v%s  build %d", NP_VERSION_NAME, NP_BUILD);
    ui_text(W_ - 40 * s, H_ - 70 * s, 18 * s, vb, CA(200, 200, 210, 180), ALIGN_RIGHT);
    float a = 0.55f + 0.45f * sinf(t * 3.0f);
    ui_text(x, H_ - 70 * s, 20 * s, "ENTER select   -   F11 fullscreen", CA(220, 220, 230, (int)(150 * a + 60)));
}

static void title_start_game() {
    G.mode = GM_PLAY;
    plat_capture_mouse(true);
    msg_big("ISLA BRAVA", 3.0f, rgba8(255, 90, 200, 255));
    msg_sub("ESC: menu & settings.  Hold TAB: weapon wheel.  F: steal a car.", 7.0f);
    audio_play_2d(SND_JINGLE, 0.6f);
}

static bool title_screen_input() {
    float s = g_ui.scale;
    static int lmx = -1, lmy = -1;
    bool moved = g_in.mx != lmx || g_in.my != lmy;
    lmx = g_in.mx; lmy = g_in.my;
    int n = ARRAY_COUNT(TITLE_ITEMS);
    if (keyp(KEY_UP) || keyp(KEY_W) || padp(PAD_UP)) { g_menu.titleSel = (g_menu.titleSel + n - 1) % n; audio_play_2d(SND_BLIP, 0.3f); }
    if (keyp(KEY_DOWN) || keyp(KEY_S) || padp(PAD_DOWN)) { g_menu.titleSel = (g_menu.titleSel + 1) % n; audio_play_2d(SND_BLIP, 0.3f); }
    bool click = false;
    float x = 130 * s;
    for (int i = 0; i < n; i++) {
        float y = 470 * s + i * 78 * s;
        if (mouse_in(x - 30 * s, y - 50 * s, 520 * s, 66 * s)) {
            if (moved) g_menu.titleSel = i;
            if (g_in.mpressed[0]) { g_menu.titleSel = i; click = true; }
        }
    }
    // an update that finished downloading is installed right away (like a launcher)
    if (g_upd.state == UPD_READY) {
        game_save();
        updater_install_and_restart(g_argc, g_argv);
    }
    if (click || keyp(KEY_ENTER) || keyp(KEY_SPACE) || padp(PAD_A) || padp(PAD_START)) {
        audio_play_2d(SND_BLIP, 0.5f);
        switch (g_menu.titleSel) {
            case 0:
                if (g_upd.state == UPD_DOWNLOADING) { msg_sub("Downloading the update first...", 2.0f); break; }
                title_start_game();
                break;
            case 1: g_menu.fromTitle = true; pause_open(TAB_SETTINGS); g_menu.fromTitle = true; plat_capture_mouse(false); break;
            case 2: g_menu.fromTitle = true; pause_open(TAB_SETTINGS); g_menu.fromTitle = true; g_menu.cat = CAT_KEYS; plat_capture_mouse(false); break;
            case 3: return false;
        }
    }
    if (keyp(KEY_ESCAPE)) return false;
    return true;
}
