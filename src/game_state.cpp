// =====================================================================
//  NEON PALMS - game_state.cpp
//  Global game state, settings, save data, unified input, messages and
//  shared gameplay helpers.
// =====================================================================

enum GameMode { GM_TITLE, GM_PLAY, GM_PAUSE, GM_MAP, GM_PHONE, GM_HELP, GM_WASTED };

struct Settings {
    float mouseSens;
    bool invertY;
    float fov;
    float volume, music;
    bool shadows;
    float resScale;
    bool autoRes;
    bool vsync;
    bool fullscreen;
    int quality;   // 0 low 1 medium 2 high
};

#define NUM_COLLECTIBLES 40
#define NUM_RACES 6
struct SaveData {
    u32 magic, version;
    int money;
    u64 collected;          // bitmask of found collectibles
    u32 stuntsDone;         // bitmask of completed stunt jumps (up to 32)
    float bestTimes[NUM_RACES];
    Settings settings;
    float hours;
    int station;
};

struct Message {
    char text[128];
    float time, dur;
    u32 color;
};

struct Player {
    Character ch;
    int vehicle;          // -1 on foot
    float wantedCooldown;
    float stamina;
    float lastGroundY;
    bool aiming;
    float shootCd;
    float punchCd;
    float invuln;
    int weapon;           // 0 fists, 1 pistol
    int ammo;
    float deathTimer;
    int deathReason;      // 0 dead, 1 arrested
    bool bailed;
};

struct CameraState {
    v3 pos;
    v3 target;
    float yaw, pitch;
    float dist;
    float autoTimer;
    float fov;
    float shake;
    int mode;             // 0 normal, 1 far, 2 first person
    v3 smoothPivot;
    float lookBack;
};

struct Weather {
    float cloud, cloudTarget;
    float rain, rainTarget;
    float wind;
    float timer;
    float lightning, lightningTimer;
    float wetness;
    int kind;             // 0 clear, 1 cloudy, 2 rain, 3 storm
};

struct Game {
    int mode;
    float time;           // real seconds of gameplay (for animation)
    float hours;
    float daySpeed;       // game hours per real second
    float timeScale;
    float slowmoTimer;
    Player player;
    CameraState cam;
    Weather weather;
    Settings settings;
    SaveData save;
    int money;
    float moneyDisplay;
    Message bigMsg, subMsg, helpMsg;
    char districtName[64];
    float districtTimer;
    int lastDistrict;
    int station;
    float stationTimer;
    float accumulator;
    float alpha;
    int menuSel;
    float titleT;
    v3 waypoint;
    bool hasWaypoint;
    float mapZoom;
    v2 mapCenter;
    float damageFlash;
    float hitMarker;
    float dynScale;
    float frameAvg;
    float scaleTimer;
    float scaleRef;
    float scaleBlock;
    bool showFps;
    float fps;
    int frame;
    float autosaveTimer;
    bool testMode;
};
static Game G;

static const char* RADIO_NAMES[4] = {"NEON FM - synthwave", "PALM WAVES - lo-fi beats", "TURBO 140 - eurodance", "Radio off"};

// ---------------------------------------------------------------------
//  Settings / save
// ---------------------------------------------------------------------
static void settings_default(Settings* s) {
    s->mouseSens = 1.0f;
    s->invertY = false;
    s->fov = 70.0f;
    s->volume = 0.8f;
    s->music = 0.7f;
    s->shadows = true;
    s->resScale = 1.0f;
    s->autoRes = true;
    s->vsync = true;
    s->fullscreen = false;
    s->quality = 2;
}

static void save_path(char* out, int n) { snprintf(out, n, "%ssave.dat", plat_data_dir()); }

static void game_save() {
    G.save.magic = 0x4D4C504E;  // NPLM
    G.save.version = 2;
    G.save.money = G.money;
    G.settings.fullscreen = plat_is_fullscreen();
    G.save.settings = G.settings;
    G.save.hours = G.hours;
    G.save.station = G.station;
    char p[1100];
    save_path(p, sizeof(p));
    FILE* f = fopen(p, "wb");
    if (!f) return;
    fwrite(&G.save, sizeof(G.save), 1, f);
    fclose(f);
}

static void game_load() {
    memset(&G.save, 0, sizeof(G.save));
    settings_default(&G.save.settings);
    G.save.money = 500;
    for (int i = 0; i < NUM_RACES; i++) G.save.bestTimes[i] = 0;
    G.save.hours = 15.5f;
    char p[1100];
    save_path(p, sizeof(p));
    FILE* f = fopen(p, "rb");
    if (f) {
        SaveData s;
        if (fread(&s, sizeof(s), 1, f) == 1 && s.magic == 0x4D4C504E && s.version == 2) G.save = s;
        fclose(f);
    }
    G.settings = G.save.settings;
    G.money = G.save.money;
    G.moneyDisplay = (float)G.money;
    G.hours = G.save.hours;
    G.station = G.save.station;
}

// ---------------------------------------------------------------------
//  Messages
// ---------------------------------------------------------------------
static void msg_big(const char* text, float dur, u32 color) {
    snprintf(G.bigMsg.text, sizeof(G.bigMsg.text), "%s", text);
    G.bigMsg.time = 0;
    G.bigMsg.dur = dur;
    G.bigMsg.color = color;
}
static void msg_sub(const char* text, float dur) {
    snprintf(G.subMsg.text, sizeof(G.subMsg.text), "%s", text);
    G.subMsg.time = 0;
    G.subMsg.dur = dur;
    G.subMsg.color = rgba8(255, 255, 255, 255);
}
static void msg_help(const char* text) {
    snprintf(G.helpMsg.text, sizeof(G.helpMsg.text), "%s", text);
    G.helpMsg.time = 0;
    G.helpMsg.dur = 0.15f;
}
static void add_money(int amount) {
    G.money = maxi(0, G.money + amount);
}

// ---------------------------------------------------------------------
//  Unified input
// ---------------------------------------------------------------------
static inline float deadzone(float v, float dz = 0.18f) {
    float a = fabsf(v);
    if (a < dz) return 0;
    return signf(v) * (a - dz) / (1 - dz);
}
static inline bool key(int k) { return g_in.down[k] != 0; }
static inline bool keyp(int k) { return g_in.pressed[k] != 0; }
static inline bool padp(int b) { return g_in.pad && g_in.ppressed[b]; }
static inline bool padd(int b) { return g_in.pad && g_in.pdown[b]; }

static float in_axis(int neg, int pos, float pad) {
    float v = (key(pos) ? 1.0f : 0.0f) - (key(neg) ? 1.0f : 0.0f);
    if (g_in.pad && fabsf(pad) > fabsf(v)) v = pad;
    return v;
}
static bool in_enter() { return keyp(KEY_F) || padp(PAD_Y); }
static bool in_jump() { return keyp(KEY_SPACE) || padp(PAD_A); }
static bool in_sprint() { return key(KEY_LSHIFT) || padd(PAD_A); }

// ---------------------------------------------------------------------
//  Shared world events
// ---------------------------------------------------------------------
static Rng g_gameRng = {0xC0FFEE};

static void prop_knock(int pi, v3 hitVel) {
    if (pi < 0 || pi >= W.props.count) return;
    Prop& p = W.props[pi];
    if (p.state != 0) return;
    p.state = 1;
    p.fallT = 0;
    v3 hv = flat(hitVel);
    if (len2(hv) < 0.01f) hv = V3(1, 0, 0);
    p.fallAxis = norm(cross(V3(0, 1, 0), hv));
    if (p.collider >= 0) W.cols[p.collider].flags |= COLF_DISABLED;
    static_set_hide(SS_PROP0 + p.type, p.instIndex);
    if (p.type == PROP_HYDRANT) p.fallT = -10.0f;  // fountain marker
    audio_play_at(SND_CRASH_SMALL, p.p, 0.6f, 12.0f, 1.2f);
}

static void props_update_and_render(float dt, v3 cam) {
    for (int i = 0; i < W.props.count; i++) {
        Prop& p = W.props[i];
        if (p.state == 0) continue;
        if (dist2(p.p, cam) > 400.0f * 400.0f) continue;
        if (p.type == PROP_HYDRANT) {
            // water fountain for a while
            p.fallT += dt;
            if (p.fallT < 0 && rng_chance(&g_prng, 0.8f))
                spawn_spray(p.p + V3(0, 0.6f, 0), V3(rng_range(&g_prng, -1, 1), rng_range(&g_prng, 8, 12), rng_range(&g_prng, -1, 1)), 0.5f, 1.2f);
            continue;
        }
        if (p.state == 1) {
            p.fallT += dt * 2.2f;
            if (p.fallT >= 1.0f) { p.fallT = 1.0f; p.state = 2; }
        }
        float ang = (PI * 0.5f) * (p.fallT * p.fallT);
        quat q = qaxis(p.fallAxis, ang) * qyaw(p.yaw);
        static const int meshes[PROP_TYPE_COUNT] = {MESH_LAMP, MESH_TRAFFIC, MESH_HYDRANT, MESH_BENCH, MESH_BIN, MESH_UMBRELLA, MESH_LOUNGER, MESH_PALM_SMALL, MESH_BUSH, MESH_CONE};
        v3 c = (p.type == PROP_LAMP || p.type == PROP_TRAFFIC || p.type == PROP_PALM_SMALL || p.type == PROP_BUSH || p.type == PROP_CONE) ? V3(1, 1, 1) : hex3(p.color);
        float extra = 0;
        if (p.type == PROP_TRAFFIC) extra = 0;
        dyn_add(meshes[p.type], inst_make(p.p, q, V3(1, 1, 1), V4(c, 1), V4(0, p.type == PROP_TRAFFIC ? p.tint : 0, 0, extra)));
    }
}


static void vehicle_explode(Vehicle& v) {
    v.wrecked = true;
    v.burnTime = 0.01f;
    v.health = 0;
    v.siren = false;
    v3 p = v.rb.pos;
    spawn_explosion(p, vdef(&v).cls == VC_CAR ? 1.0f : 1.6f);
    audio_play_at(SND_EXPLOSION, p, 1.0f, 40.0f, 0.9f + rng_f(&g_prng) * 0.2f);
    G.cam.shake = maxf(G.cam.shake, clampf(30.0f / (dist(p, G.cam.pos) + 5.0f), 0.0f, 1.5f));
    // blast impulse
    v.rb.vel += V3(rng_range(&g_prng, -2, 2), 7.0f, rng_range(&g_prng, -2, 2));
    v.rb.angVel += rng_unit(&g_prng) * 2.0f;
    for (int i = 0; i < MAX_VEHICLES; i++) {
        Vehicle& o = g_veh[i];
        if (!o.active || &o == &v) continue;
        v3 d = o.rb.pos - p;
        float dd = len(d);
        if (dd > 14.0f) continue;
        o.sleeping = false;
        o.rb.vel += norm(d + V3(0, 2, 0)) * (14.0f - dd) * 1.2f;
        vehicle_damage(o, (14.0f - dd) * 60.0f);
    }
    for (int i = 0; i < MAX_PEDS; i++) {
        Ped& pd = g_peds[i];
        if (!pd.active || pd.ch.state == CS_IN_VEHICLE) continue;
        v3 d = pd.ch.pos - p;
        float dd = len(d);
        if (dd < 12.0f) character_ragdoll(pd.ch, norm(d + V3(0, 1.5f, 0)) * (14.0f - dd) * 1.3f);
        else if (dd < 60.0f) ped_flee_from(pd, p, 10.0f);
    }
    // the player
    Player& pl = G.player;
    if (pl.vehicle < 0) {
        v3 d = pl.ch.pos - p;
        float dd = len(d);
        if (dd < 10.0f) {
            pl.ch.health -= (10.0f - dd) * 9.0f;
            character_ragdoll(pl.ch, norm(d + V3(0, 1.5f, 0)) * (12.0f - dd) * 1.2f);
        }
    } else if (&g_veh[pl.vehicle] == &v) {
        pl.ch.health = 0;
    }
    if (v.driver > 0) v.driver = -1;
}

static int find_vehicle_index(const Vehicle* v) { return (int)(v - g_veh); }
