// =====================================================================
//  NEON PALMS - story.cpp
//  Story mode "Last Resort": cousins Dani Marlowe and Teo Calder have
//  seven days to raise the money that keeps their aunt Lou's beach bar
//  out of the hands of developer Victor Kane. Mission framework
//  (objectives, markers, dialogue, cutscene shots, fail / pass), the
//  missions themselves, character switching and the story tab.
//  All characters, places and events are original.
// =====================================================================

// ---------------------------------------------------------------------
//  Cast
// ---------------------------------------------------------------------
enum Speaker { SP_DANI, SP_TEO, SP_LOU, SP_ROOK, SP_KANE, SP_GOON, SP_RADIO };
static const char* SPEAKER_NAMES[] = {"DANI", "TEO", "LOU", "ROOK", "KANE", "BARRACUDA", "RADIO"};
static const u32 SPEAKER_COLORS[] = {0x3DE0D0, 0xFF9A3C, 0xFF6FB5, 0xB7E35A, 0xE04848, 0xB57CFF, 0xBBBBBB};
static const float SPEAKER_PITCH[] = {1.18f, 0.86f, 1.32f, 0.72f, 0.66f, 0.95f, 1.0f};

// ---------------------------------------------------------------------
//  Places (resolved from the generated world at start)
// ---------------------------------------------------------------------
struct StoryPlaces {
    v3 shack;          // Lou's Shack on Coral Beach
    float shackYaw;
    v3 garage;         // Rook's garage in Port Brava
    v3 marina;         // lot with the car to steal
    v3 tower;          // Kane Tower helipad (rooftop)
    v3 towerBase;      // street in front of Kane Tower
    v3 observatory;    // Monte Sol
    v3 airport;        // hangar apron
    v3 warehouse;      // Barracuda warehouse (industrial)
    v3 yacht;          // offshore drop
    v3 dock;           // boat jetty near the shack
    v3 highway;        // courier route start
    v3 site;           // Kane construction site (port)
};
static StoryPlaces SP;

static v3 snap_to_sidewalk(v3 p) {
    RoadHit rh;
    if (road_nearest(p.x, p.z, 80.0f, &rh)) {
        const RoadEdge& e = W.edges[rh.edge];
        v3 right = V3(-rh.dir.z, 0, rh.dir.x);
        float side = rh.lateral >= 0 ? 1.0f : -1.0f;
        p = p - right * rh.lateral + right * side * (e.halfW + maxf(e.sideW, 2.0f) * 0.5f + 0.5f);
    }
    p.y = world_ground(V3(p.x, 400, p.z), 0.0f);
    return p;
}
static v3 snap_to_road(v3 p, float* yawOut) {
    RoadHit rh;
    if (road_nearest(p.x, p.z, 120.0f, &rh)) {
        const RoadEdge& e = W.edges[rh.edge];
        v3 right = V3(-rh.dir.z, 0, rh.dir.x);
        p = p - right * rh.lateral + right * (e.halfW * 0.45f);
        if (yawOut) *yawOut = atan2f(-rh.dir.x, -rh.dir.z);
    }
    p.y = world_ground(V3(p.x, 400, p.z), 0.0f);
    return p;
}

// a point on a city street between dmin and dmax meters away (for chases)
static v3 city_road_near(v3 from, float dmin, float dmax, float* yawOut) {
    int best = -1;
    float bestScore = 1e9f;
    float mid = (dmin + dmax) * 0.5f;
    for (int i = 0; i < W.nodes.count; i++) {
        const RoadNode& n = W.nodes[i];
        if (!n.grid || n.nEdge < 2) continue;
        float d = dist_xz(n.p, from);
        if (d < dmin || d > dmax) continue;
        float score = fabsf(d - mid) + hash_float(hash_u32((u32)i)) * 30.0f;
        if (score < bestScore) { bestScore = score; best = i; }
    }
    if (best < 0) return snap_to_road(from + V3(dmin, 0, 0), yawOut);
    // halfway along one of its streets, not in the middle of the crossing
    const RoadNode& n = W.nodes[best];
    const RoadEdge& e = W.edges[n.edge[0]];
    int o = e.a == best ? e.b : e.a;
    v3 p = lerp(n.p, W.nodes[o].p, 0.4f);
    return snap_to_road(p, yawOut);
}

static void story_places_init() {
    // Lou's Shack: on the sand near the start promenade
    v3 best = V3(1340, 0, 60);
    for (int k = 0; k < 400; k++) {
        float x = 1300 + (k % 20) * 4.0f, z = 40 + (k / 20) * 4.0f;
        if (on_sand(x, z) && on_sand(x + 4, z) && on_sand(x - 4, z) && on_sand(x, z + 4) && on_sand(x, z - 4)) { best = V3(x, 0, z); break; }
    }
    SP.shack = V3(best.x, terrain_height(best.x, best.z), best.z);
    SP.shackYaw = -PI * 0.5f;   // counter faces the promenade (west)
    SP.dock = SP.shack + V3(120, 0, 30);
    SP.dock.y = 0;
    SP.garage = snap_to_sidewalk(V3(760, 0, -860));
    SP.marina = snap_to_road(V3(1180, 0, -420), 0);
    SP.site = snap_to_sidewalk(V3(980, 0, -1040));
    SP.warehouse = snap_to_sidewalk(V3(620, 0, -760));
    SP.highway = snap_to_road(V3(-560, 0, -120), 0);
    SP.airport = W.landmarks.count ? W.landmarks[0].p : V3(-800, 0, 800);
    for (int i = 0; i < W.landmarks.count; i++) {
        if (!strcmp(W.landmarks[i].name, "Brava International Airport")) SP.airport = W.landmarks[i].p;
        if (!strcmp(W.landmarks[i].name, "Monte Sol Observatory")) SP.observatory = W.landmarks[i].p;
    }
    SP.airport = snap_to_road(SP.airport + V3(60, 0, 40), 0);
    // Kane Tower: the helipad closest to downtown
    float bd = 1e9f;
    SP.tower = DOWNTOWN_CENTER;
    for (int i = 0; i < W.helipads.count; i++) {
        float d = dist_xz(W.helipads[i].p, DOWNTOWN_CENTER);
        if (d < bd) { bd = d; SP.tower = W.helipads[i].p; }
    }
    SP.towerBase = snap_to_sidewalk(SP.tower);
    SP.yacht = V3(SP.shack.x + 650, 0, SP.shack.z - 260);
}

// ---------------------------------------------------------------------
//  Dialogue + cutscene shots
// ---------------------------------------------------------------------
struct Line { int speaker; char text[160]; float dur; };
#define MAX_LINES 48
static Line g_lines[MAX_LINES];
static int g_lineHead, g_lineCount;
static float g_lineT;
static float g_blipT;

static void say(int speaker, const char* text, float dur = 0) {
    if (g_lineCount >= MAX_LINES) return;
    Line& l = g_lines[(g_lineHead + g_lineCount) % MAX_LINES];
    l.speaker = speaker;
    snprintf(l.text, sizeof(l.text), "%s", text);
    l.dur = dur > 0 ? dur : clampf(1.4f + strlen(text) * 0.055f, 2.2f, 7.0f);
    g_lineCount++;
}
static bool talking() { return g_lineCount > 0; }
static const Line* current_line() { return g_lineCount > 0 ? &g_lines[g_lineHead] : 0; }
static void dialogue_clear() { g_lineCount = 0; g_lineT = 0; }

static void dialogue_update(float dt) {
    if (g_lineCount == 0) return;
    Line& l = g_lines[g_lineHead];
    g_lineT += dt;
    // little voice blips while a line is being read
    g_blipT -= dt;
    if (g_blipT <= 0 && g_lineT < l.dur - 0.6f) {
        g_blipT = rng_range(&g_crowdRng, 0.09f, 0.16f);
        audio_play_2d(SND_TALK, 0.32f * G.settings.voice, 0, SPEAKER_PITCH[l.speaker] * rng_range(&g_crowdRng, 0.9f, 1.12f));
    }
    if (g_lineT >= l.dur) {
        g_lineHead = (g_lineHead + 1) % MAX_LINES;
        g_lineCount--;
        g_lineT = 0;
        g_blipT = 0.15f;
    }
}

struct Shot { v3 pos, target; float dur; };
#define MAX_SHOTS 16
static Shot g_shots[MAX_SHOTS];
static int g_shotCount, g_shotIdx;
static float g_shotT;
static bool g_cutscene;
static float g_letterbox;

static void cut_begin() { g_shotCount = 0; g_shotIdx = 0; g_shotT = 0; g_cutscene = true; }
static void cut_shot(v3 pos, v3 target, float dur) {
    if (g_shotCount >= MAX_SHOTS) return;
    g_shots[g_shotCount].pos = pos;
    g_shots[g_shotCount].target = target;
    g_shots[g_shotCount].dur = dur;
    g_shotCount++;
}
static void cut_end() { g_cutscene = false; g_shotCount = 0; }
static bool cutscene_active() { return g_cutscene; }

static void cutscene_update(float dt) {
    g_letterbox = approach_exp(g_letterbox, g_cutscene ? 1.0f : 0.0f, 6.0f, dt);
    if (!g_cutscene) return;
    if (keyp(KEY_ENTER) || keyp(KEY_SPACE) || padp(PAD_A)) {
        // skip the whole scene
        dialogue_clear();
        cut_end();
        return;
    }
    g_shotT += dt;
    while (g_shotIdx < g_shotCount && g_shotT > g_shots[g_shotIdx].dur) { g_shotT -= g_shots[g_shotIdx].dur; g_shotIdx++; }
    if (g_shotIdx >= g_shotCount && !talking()) cut_end();
}

static void cutscene_camera() {
    if (!g_cutscene || g_shotCount == 0) return;
    int i = mini(g_shotIdx, g_shotCount - 1);
    const Shot& s = g_shots[i];
    float u = saturate(g_shotT / maxf(s.dur, 0.01f));
    // slow push-in during each shot
    v3 p = lerp(s.pos, lerp(s.pos, s.target, 0.18f), smoothstepf(0, 1, u));
    G.cam.pos = p;
    G.cam.target = s.target;
    G.cam.fov = 50;
}

// ---------------------------------------------------------------------
//  Mission framework
// ---------------------------------------------------------------------
enum { MS_NONE, MS_INTRO, MS_RUN, MS_PASSED, MS_FAILED };

struct MissionRun {
    int id;
    int state;
    int step;
    float t, stepT;
    char objective[128];
    v3 goal;             // current objective position (minimap/GPS)
    bool hasGoal;
    float goalR;
    int veh[8];
    int peds[16];
    int nPeds;
    int buddy;
    float timer;         // countdown (seconds) when > 0
    bool timerOn;
    char failReason[96];
    float resultT;
    int counter;
    bool flag;
};
static MissionRun g_m;

struct MissionDef {
    const char* title;
    const char* blurb;
    int hero;            // 0 Dani, 1 Teo
    int reward;
    int giver;           // speaker who gives it
};

#define NUM_MISSIONS 9
static const MissionDef MISSIONS[NUM_MISSIONS] = {
    {"Wheels", "Steal a fast car for Rook and bring it to his garage in the port.", 0, 1500, SP_LOU},
    {"House Rules", "The Barracudas are shaking down Lou's Shack. Make them leave.", 1, 1200, SP_LOU},
    {"High Altitude", "Fly a helicopter to Monte Sol, pick up a package and bring it back.", 1, 3000, SP_ROOK},
    {"Paper Trail", "A Kane courier carries the land deal. Stop the car and take the case.", 0, 2500, SP_ROOK},
    {"Boat Party", "Race a speedboat out to a yacht and lose the Barracuda boats.", 1, 3000, SP_LOU},
    {"Demolition Day", "Blow up the machines at Kane's construction site in the port.", 0, 4000, SP_ROOK},
    {"Night Shift", "Raid the Barracuda warehouse together and take the ledger back.", 1, 5000, SP_ROOK},
    {"Skydive", "Fly over Monte Sol and parachute onto the observatory roof.", 0, 6000, SP_LOU},
    {"Last Resort", "Storm Kane Tower and bring Victor Kane down. For Lou.", 1, 25000, SP_LOU},
};

static int story_step() { return clampi(G.save.storyStep, 0, NUM_MISSIONS); }
static bool story_done() { return G.save.storyStep >= NUM_MISSIONS; }

static v3 mission_start_pos(int id) {
    switch (id) {
        case 0: case 1: case 4: case 7: case 8: return SP.shack + V3(-7, 0, 0);
        default: return SP.garage;
    }
}

static void objective(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_m.objective, sizeof(g_m.objective), fmt, ap);
    va_end(ap);
}
static void goal(v3 p, float r = 6.0f) { g_m.goal = p; g_m.hasGoal = true; g_m.goalR = r; }
static void no_goal() { g_m.hasGoal = false; }
static void next_step() { g_m.step++; g_m.stepT = 0; g_m.flag = false; g_m.counter = 0; }

static v3 player_pos() { return G.player.vehicle >= 0 ? g_veh[G.player.vehicle].rb.pos : G.player.ch.pos; }
static bool player_at(v3 p, float r) { return dist_xz(player_pos(), p) < r && fabsf(player_pos().y - p.y) < maxf(r, 8.0f); }
static bool player_on_foot_at(v3 p, float r) { return G.player.vehicle < 0 && dist_xz(G.player.ch.pos, p) < r; }

static void mission_fail(const char* why) {
    if (g_m.state != MS_RUN && g_m.state != MS_INTRO) return;
    g_m.state = MS_FAILED;
    g_m.resultT = 0;
    snprintf(g_m.failReason, sizeof(g_m.failReason), "%s", why);
    audio_play_2d(SND_FAIL, 0.7f);
    dialogue_clear();
    cut_end();
}

static void mission_cleanup() {
    for (int i = 0; i < 8; i++) {
        int v = g_m.veh[i];
        if (v >= 0 && v < MAX_VEHICLES && g_veh[v].active) g_veh[v].mission = false;
        if (v >= 0 && v < MAX_VEHICLES && g_veh[v].active && v != G.player.vehicle) {
            g_veh[v].persistent = false;
            if (g_veh[v].ai >= AI_RACER || g_veh[v].driver > 0) { g_veh[v].ai = AI_PANIC; }
        }
        g_m.veh[i] = -1;
    }
    for (int i = 0; i < g_m.nPeds; i++) {
        int pi = g_m.peds[i];
        if (pi >= 0 && pi < MAX_PEDS && g_peds[pi].active) {
            g_peds[pi].keep = false;
            g_peds[pi].group = 0;
            if (g_peds[pi].faction == FAC_BUDDY) g_peds[pi].active = false;
        }
    }
    g_m.nPeds = 0;
    g_m.buddy = -1;
    G.noPolice = false;
    for (int g = 0; g < 8; g++) { g_missionKills[g] = 0; g_groupAlert[g] = false; }
}

static void mission_pass() {
    g_m.state = MS_PASSED;
    g_m.resultT = 0;
    const MissionDef& d = MISSIONS[g_m.id];
    add_money(d.reward);
    G.st->missionsDone++;
    G.st->moneyEarned += d.reward;
    if (G.save.storyStep == g_m.id) G.save.storyStep = g_m.id + 1;
    audio_play_2d(SND_JINGLE, 0.8f);
    no_goal();
    game_save();
}

static int track_ped(int pi) {
    if (pi >= 0 && g_m.nPeds < 16) g_m.peds[g_m.nPeds++] = pi;
    return pi;
}
static int track_veh(int slot, int vi) {
    if (slot >= 0 && slot < 8) g_m.veh[slot] = vi;
    if (vi >= 0) { g_veh[vi].persistent = true; g_veh[vi].mission = true; }
    return vi;
}

// the other lead joins as a partner who follows and fights
static int spawn_buddy() {
    int other = 1 - G.hero;
    v3 p = G.player.ch.pos + V3(2.0f, 0, 1.5f);
    int b = spawn_armed_ped(p, G.player.ch.yaw, FAC_BUDDY, WP_SMG, PED_FOLLOW, 0);
    if (b >= 0) {
        Ped& pd = g_peds[b];
        pd.ch.look = hero_look(other);
        pd.keep = true;
        pd.accuracy = 0.75f;
        pd.ch.health = 400;
        snprintf(pd.name, sizeof(pd.name), "%s", HERO_NAMES[other]);
        g_m.buddy = b;
        track_ped(b);
    }
    return b;
}

static int spawn_gang(v3 p, float yaw, int weapon, int group, bool guard = true) {
    int pi = spawn_armed_ped(p, yaw, FAC_GANG, weapon, guard ? PED_GUARD : PED_COMBAT, group);
    if (pi >= 0) track_ped(pi);
    return pi;
}

static void start_mission(int id) {
    memset(&g_m, 0, sizeof(g_m));
    for (int i = 0; i < 8; i++) g_m.veh[i] = -1;
    g_m.buddy = -1;
    g_m.id = id;
    g_m.state = MS_INTRO;
    g_m.step = 0;
    char buf[96];
    snprintf(buf, sizeof(buf), "%s", MISSIONS[id].title);
    msg_big(buf, 3.5f, rgba8(255, 210, 90, 255));
    audio_play_2d(SND_SWOOSH_UI, 0.6f);
    g_wanted.stars = 0;
    for (int g = 0; g < 8; g++) { g_missionKills[g] = 0; g_groupAlert[g] = false; }
}

static bool mission_active() { return g_m.state == MS_INTRO || g_m.state == MS_RUN; }

// ---------------------------------------------------------------------
//  Story characters standing around (Lou at the shack, Rook at the garage)
// ---------------------------------------------------------------------
static int g_louPed = -1, g_rookPed = -1, g_otherHeroPed = -1;

static Look lou_look() {
    Look l = look_base();
    l.female = 1; l.skin = 0x8D5524; l.hair = 0xDDDDDD; l.hairStyle = HAIR_BUN;
    l.top = TOP_FLORAL; l.shirt = 0xFFFFFF; l.jacket = 0x2E86DE;
    l.bottom = BOT_SKIRT; l.pants = 0xF5B041; l.shoeStyle = SHOE_SANDAL;
    l.glasses = 1; l.height = 0.95f; l.bulk = 1.15f;
    return l;
}
static Look rook_look() {
    Look l = look_base();
    l.skin = 0xF1C27D; l.hair = 0x1A1110; l.hairStyle = HAIR_BUZZ; l.beard = 1;
    l.top = TOP_JACKET; l.shirt = 0x1C1C1C; l.jacket = 0x5D4037;
    l.bottom = BOT_PANTS; l.pants = 0x2C3E50; l.shoeStyle = SHOE_BOOT; l.shoes = 0x2A1E14;
    l.hat = HAT_BEANIE; l.hatCol = 0x2E7D32; l.height = 1.06f; l.bulk = 1.25f;
    return l;
}

static int keep_story_ped(int* slot, v3 pos, float yaw, Look look, const char* name, bool want) {
    int& s = *slot;
    if (s >= 0 && (!g_peds[s].active || g_peds[s].mode != PED_STORY)) s = -1;
    if (!want) {
        if (s >= 0) { g_peds[s].active = false; s = -1; }
        return -1;
    }
    if (s < 0) {
        s = ped_alloc();
        if (s < 0) return -1;
        Ped& p = g_peds[s];
        character_init(p.ch, pos, yaw, look);
        p.mode = PED_STORY;
        p.keep = true;
        p.faction = FAC_CIVIL;
        p.act = ACT_WANDER;
        snprintf(p.name, sizeof(p.name), "%s", name);
    }
    Ped& p = g_peds[s];
    if (p.dead || p.ch.state == CS_RAGDOLL) return s;
    p.ch.pos = pos;
    p.ch.vel = V3(0, 0, 0);
    // face the player when close
    v3 to = flat(G.player.ch.pos - pos);
    float wantYaw = len2(to) < 15 * 15 ? atan2f(-to.x, -to.z) : yaw;
    p.ch.yaw += wrap_angle(wantYaw - p.ch.yaw) * 0.08f;
    const Line* l = current_line();
    bool speaking = l && ((l->speaker == SP_LOU && slot == &g_louPed) || (l->speaker == SP_ROOK && slot == &g_rookPed));
    p.ch.pose = speaking ? POSE_CHAT : (slot == &g_louPed ? POSE_HIPS : POSE_CROSSED);
    p.ch.poseT += 1.0f / 60.0f;
    return s;
}

static void story_peds_update() {
    v3 pp = player_pos();
    keep_story_ped(&g_louPed, SP.shack + V3(-1.6f, 0.35f, 0), -PI * 0.5f + PI, lou_look(), "Lou", dist_xz(pp, SP.shack) < 140.0f);
    keep_story_ped(&g_rookPed, SP.garage + V3(1.2f, 0, 1.0f), 0.6f, rook_look(), "Rook", dist_xz(pp, SP.garage) < 140.0f);
}

// ---------------------------------------------------------------------
//  The missions
// ---------------------------------------------------------------------
static void m_wheels(float dt) {
    MissionRun& m = g_m;
    switch (m.step) {
        case 0:
            cut_begin();
            cut_shot(SP.shack + V3(-10, 3.0f, 6), SP.shack + V3(-1, 1.5f, 0), 6.0f);
            cut_shot(SP.shack + V3(-4, 1.9f, -3), SP.shack + V3(-1.6f, 1.6f, 0), 7.0f);
            cut_shot(SP.shack + V3(-12, 2.5f, -4), SP.shack + V3(-6, 1.5f, 0), 7.0f);
            say(SP_LOU, "Seven days. That's what the letter says. Seven days, or Kane's bulldozers roll over my bar.");
            say(SP_DANI, "He can't just take it, Lou. Your grandfather built this place.");
            say(SP_LOU, "He can if I can't pay the island tax he keeps raising. Forty thousand, mija.");
            say(SP_DANI, "Then we find forty thousand. Teo's flying tours, I'll fix cars... whatever it takes.");
            say(SP_LOU, "Rook at the docks always needs a driver. Don't tell me the details.");
            next_step();
            break;
        case 1:
            if (cutscene_active()) break;
            m.state = MS_RUN;
            {
                float yaw = 0;
                v3 cp = snap_to_road(SP.marina, &yaw);
                int v = vehicle_spawn(VT_SPORTS, cp, yaw, 0xE65AA0);
                track_veh(0, v);
                if (v >= 0) { g_veh[v].ai = AI_PARKED; g_veh[v].inHandbrake = 1; }
            }
            objective("Steal the pink ~Vipera GT~ parked near the marina.");
            next_step();
            break;
        case 2: {
            int v = m.veh[0];
            if (v < 0 || !g_veh[v].active || g_veh[v].wrecked) { mission_fail("The car was destroyed."); break; }
            goal(g_veh[v].rb.pos, 4);
            if (G.player.vehicle == v) {
                wanted_add(1);
                say(SP_DANI, "Alarm's screaming. Classic. Let's lose the cops first.");
                objective("Lose the police.");
                next_step();
            }
        } break;
        case 3: {
            int v = m.veh[0];
            if (G.player.vehicle != v) { objective("Get back in the Vipera GT."); goal(g_veh[v].rb.pos, 4); if (!g_veh[v].active || g_veh[v].wrecked) mission_fail("The car was destroyed."); break; }
            if (g_wanted.stars > 0) { objective("Lose the police."); no_goal(); break; }
            say(SP_DANI, "Clean. Now to Rook's garage in the port.");
            objective("Deliver the car to Rook's garage.");
            next_step();
        } break;
        case 4: {
            int v = m.veh[0];
            if (!g_veh[v].active || g_veh[v].wrecked) { mission_fail("The car was destroyed."); break; }
            goal(SP.garage, 6);
            if (G.player.vehicle != v) { objective("Get back in the Vipera GT."); goal(g_veh[v].rb.pos, 4); break; }
            objective("Deliver the car to Rook's garage.");
            if (g_wanted.stars > 0) { objective("Lose the police before you go to the garage."); break; }
            if (player_at(SP.garage, 7) && len(g_veh[v].rb.vel) < 3) {
                player_exit_vehicle(true);
                say(SP_ROOK, "Pink. Bold choice. Paint job alone is worth fifteen hundred.");
                say(SP_ROOK, "You drive like that again and I've got real work for you, Marlowe.");
                say(SP_DANI, "Real work pays real money?");
                say(SP_ROOK, "Bring your cousin. The one who flies.");
                next_step();
            }
        } break;
        case 5:
            if (!talking()) mission_pass();
            break;
    }
    (void)dt;
}

static void m_house_rules(float dt) {
    MissionRun& m = g_m;
    switch (m.step) {
        case 0:
            cut_begin();
            cut_shot(SP.shack + V3(-9, 2.2f, -5), SP.shack + V3(-2, 1.4f, 0), 8.0f);
            cut_shot(SP.shack + V3(-18, 3.0f, 8), SP.shack + V3(-10, 1.2f, 0), 8.0f);
            say(SP_LOU, "Teo, sweetheart, those purple shirts came by again. 'Protection money', they call it.");
            say(SP_TEO, "The Barracudas? They're barely out of high school.");
            say(SP_LOU, "High school kids with pistols. They're coming back tonight.");
            say(SP_TEO, "Then they'll meet the new security staff. Got anything behind the counter?");
            say(SP_LOU, "Your uncle's old pistol. Don't break anything that's mine.");
            next_step();
            break;
        case 1:
            if (cutscene_active()) break;
            m.state = MS_RUN;
            give_weapon(WP_PISTOL, 45);
            select_weapon(WP_PISTOL);
            G.noPolice = true;
            for (int i = 0; i < 5; i++) {
                v3 p = SP.shack + V3(-24.0f - (i % 2) * 5.0f, 0, -10.0f + i * 5.0f);
                p.y = world_ground(p + V3(0, 3, 0), 3.0f);
                spawn_gang(p, PI * 0.5f, i == 0 ? WP_SHOTGUN : (i == 3 ? WP_BAT : WP_PISTOL), 1, false);
            }
            say(SP_GOON, "Yo, old lady! Time to pay up!");
            say(SP_TEO, "She's closed. Permanently, for you.");
            objective("Take care of the Barracudas.");
            next_step();
            break;
        case 2: {
            int alive = group_alive(1);
            objective("Take care of the Barracudas. (%d left)", alive);
            no_goal();
            for (int i = 0; i < g_m.nPeds; i++) { int pi = g_m.peds[i]; if (pi >= 0 && g_peds[pi].active && !g_peds[pi].dead && g_peds[pi].group == 1) { goal(g_peds[pi].ch.pos, 2); break; } }
            if (alive == 0 && m.stepT > 2.0f) {
                say(SP_LOU, "...Well. I suppose that's one way to close for the night.");
                say(SP_TEO, "They'll be back with friends. We need money, and fast.");
                next_step();
            }
        } break;
        case 3:
            if (!talking()) mission_pass();
            break;
    }
    (void)dt;
}

static void m_high_altitude(float dt) {
    MissionRun& m = g_m;
    switch (m.step) {
        case 0: {
            cut_begin();
            cut_shot(SP.garage + V3(8, 2.5f, 7), SP.garage + V3(1, 1.6f, 1), 9.0f);
            say(SP_ROOK, "Package is sitting on top of Monte Sol, next to the observatory. Can't drive it out, roads are watched.");
            say(SP_TEO, "So I fly. Where's the helicopter?");
            say(SP_ROOK, "There's one on the pad by the harbor office. It's... borrowed.");
            next_step();
        } break;
        case 1: {
            if (cutscene_active()) break;
            m.state = MS_RUN;
            v3 pad = SP.garage + V3(25, 0, 22);
            pad.y = world_ground(pad + V3(0, 30, 0), 30.0f);
            int v = vehicle_spawn(VT_HELI, pad, 0, 0x2A2A30);
            track_veh(0, v);
            if (v >= 0) g_veh[v].ai = AI_NONE;
            objective("Get in the helicopter.");
            next_step();
        } break;
        case 2: {
            int v = m.veh[0];
            if (v < 0 || !g_veh[v].active || g_veh[v].wrecked) { mission_fail("The helicopter was destroyed."); break; }
            goal(g_veh[v].rb.pos, 5);
            if (G.player.vehicle == v) { objective("Fly to the observatory on Monte Sol."); next_step(); }
        } break;
        case 3: {
            int v = m.veh[0];
            if (!g_veh[v].active || g_veh[v].wrecked) { mission_fail("The helicopter was destroyed."); break; }
            v3 lz = SP.observatory + V3(20, 0, 25);
            lz.y = terrain_height(lz.x, lz.z);
            goal(lz, 12);
            if (G.player.vehicle != v) { objective("Get back in the helicopter."); goal(g_veh[v].rb.pos, 5); break; }
            objective("Land next to the observatory on Monte Sol.");
            if (dist_xz(g_veh[v].rb.pos, lz) < 25 && g_veh[v].rb.pos.y - lz.y < 4 && len(g_veh[v].rb.vel) < 2.5f) {
                say(SP_TEO, "Package aboard. Pretty view up here. Heading back.");
                say(SP_RADIO, "...Police air unit, unidentified helicopter leaving Monte Sol, intercept...");
                wanted_add(3);
                objective("Lose the police and fly the package back to the port.");
                next_step();
            }
        } break;
        case 4: {
            int v = m.veh[0];
            if (!g_veh[v].active || g_veh[v].wrecked) { mission_fail("The helicopter was destroyed."); break; }
            v3 pad = SP.garage + V3(25, 0, 22);
            pad.y = world_ground(pad + V3(0, 30, 0), 30.0f);
            goal(pad, 12);
            if (G.player.vehicle != v) { objective("Get back in the helicopter."); goal(g_veh[v].rb.pos, 5); break; }
            objective(g_wanted.stars > 0 ? "Lose the police, then land at the harbor pad." : "Land at the harbor pad in the port.");
            if (g_wanted.stars == 0 && dist_xz(g_veh[v].rb.pos, pad) < 20 && g_veh[v].rb.pos.y - pad.y < 4 && len(g_veh[v].rb.vel) < 2.5f) {
                say(SP_ROOK, "Three grand, as promised. You fly like a seagull with a grudge, Calder.");
                next_step();
            }
        } break;
        case 5:
            if (!talking()) mission_pass();
            break;
    }
    (void)dt;
}

static void m_paper_trail(float dt) {
    MissionRun& m = g_m;
    switch (m.step) {
        case 0:
            cut_begin();
            cut_shot(SP.garage + V3(-6, 2.0f, 6), SP.garage + V3(1, 1.6f, 1), 9.0f);
            say(SP_ROOK, "Kane's people move contracts by car, old school. One courier is leaving midtown right now.");
            say(SP_DANI, "And if the land deal for Coral Beach is in that car...");
            say(SP_ROOK, "...then Kane has a very bad week. Stop the car, grab the briefcase.");
            next_step();
            break;
        case 1: {
            if (cutscene_active()) break;
            m.state = MS_RUN;
            float yaw = 0;
            v3 cp = city_road_near(player_pos(), 150.0f, 240.0f, &yaw);
            int c = vehicle_spawn(VT_SEDAN, cp, yaw, 0x111111);
            track_veh(1, c);
            if (c >= 0) { g_veh[c].ai = AI_PANIC; g_veh[c].driver = 1; g_veh[c].health = 900; }
            float py = 0;
            v3 carSpot = snap_to_road(G.player.ch.pos + V3(8, 0, 0), &py);
            int mine = vehicle_spawn(VT_SPORTS, carSpot, py, 0x3DE0D0);
            track_veh(0, mine);
            objective("Chase the black ~Meridian~ and wreck it.");
            say(SP_ROOK, "I left you a fast car outside. Go.");
            next_step();
        } break;
        case 2: {
            int c = m.veh[1];
            if (c < 0 || !g_veh[c].active) { mission_fail("The courier got away."); break; }
            Vehicle& v = g_veh[c];
            goal(v.rb.pos, 5);
            if (dist_xz(v.rb.pos, player_pos()) > 650) { mission_fail("The courier got away."); break; }
            objective("Wreck the courier's car. (%d%%)", (int)(v.health / 9.0f));
            if (v.health < 300 || v.wrecked || vehicle_upside_down(v)) {
                v.ai = AI_NONE; v.driver = -1; v.inThrottle = 0; v.inBrake = 1;
                // the courier bails, the case drops
                v3 door = rb_local_to_world(&v.rb, V3(-1.6f, 0, 0));
                int gp = spawn_armed_ped(door, 0, FAC_KANE, WP_PISTOL, PED_COMBAT, 2);
                track_ped(gp);
                m.goal = v.rb.pos + V3(2, 0.5f, 0);
                m.goal.y = world_ground(m.goal + V3(0, 3, 0), 3.0f) + 0.4f;
                pickup_add(PK_CASH, 0, 500, m.goal, false);
                say(SP_DANI, "He's out of the car. Get the case!");
                objective("Pick up the briefcase.");
                next_step();
            }
        } break;
        case 3: {
            goal(m.goal, 2);
            if (player_on_foot_at(m.goal, 2.2f)) {
                wanted_add(2);
                say(SP_DANI, "Got the case. Contracts, signatures... and Coral Beach. I knew it.");
                objective("Lose the police.");
                next_step();
            } else objective("Pick up the briefcase.");
        } break;
        case 4:
            no_goal();
            if (g_wanted.stars == 0) { say(SP_ROOK, "Bring that to Lou, not me. I don't want lawyers in my life."); next_step(); }
            break;
        case 5:
            if (!talking()) mission_pass();
            break;
    }
    (void)dt;
}

static void m_boat_party(float dt) {
    MissionRun& m = g_m;
    switch (m.step) {
        case 0:
            cut_begin();
            cut_shot(SP.shack + V3(-6, 2.4f, 5), SP.shack + V3(-1.6f, 1.5f, 0), 8.0f);
            say(SP_LOU, "There's a yacht anchored past the reef. A friend of mine owes me for twenty years of free cocktails.");
            say(SP_TEO, "And he pays in cash, on a boat, in the middle of the sea?");
            say(SP_LOU, "He's a romantic. The speedboat is at the jetty.");
            next_step();
            break;
        case 1: {
            if (cutscene_active()) break;
            m.state = MS_RUN;
            v3 jp = SP.dock;
            int b = vehicle_spawn(VT_BOAT, V3(jp.x, 0.0f, jp.z), -PI * 0.5f, 0xFF4F9A);
            track_veh(0, b);
            if (b >= 0) g_veh[b].rb.pos.y = 0.5f;
            objective("Take the speedboat.");
            next_step();
        } break;
        case 2: {
            int b = m.veh[0];
            if (b < 0 || !g_veh[b].active || g_veh[b].wrecked) { mission_fail("The boat was destroyed."); break; }
            goal(g_veh[b].rb.pos, 5);
            if (G.player.vehicle == b) { objective("Reach the yacht."); m.timer = 90; m.timerOn = true; next_step(); }
        } break;
        case 3: {
            int b = m.veh[0];
            if (!g_veh[b].active || g_veh[b].wrecked) { mission_fail("The boat was destroyed."); break; }
            goal(SP.yacht, 20);
            m.timer -= dt;
            if (m.timer <= 0) { mission_fail("The yacht left without you."); break; }
            if (G.player.vehicle == b && dist_xz(g_veh[b].rb.pos, SP.yacht) < 30) {
                m.timerOn = false;
                add_money(0);
                say(SP_TEO, "Envelope's fat. Uh-oh. Purple boats on the horizon.");
                for (int k = 0; k < 2; k++) {
                    v3 sp = SP.yacht + V3(-160.0f - k * 40, 0, 120.0f + k * 60);
                    int e = vehicle_spawn(VT_BOAT, V3(sp.x, 0.0f, sp.z), 0, 0x6A2C91);
                    track_veh(1 + k, e);
                    if (e >= 0) { g_veh[e].ai = AI_RACER + 1; g_veh[e].driver = 1; g_veh[e].rb.pos.y = 0.5f; g_veh[e].health = 700; }
                }
                objective("Lose the Barracuda boats or sink them.");
                next_step();
            }
        } break;
        case 4: {
            int b = m.veh[0];
            if (!g_veh[b].active || g_veh[b].wrecked) { mission_fail("The boat was destroyed."); break; }
            int alive = 0;
            float closest = 1e9f;
            for (int k = 1; k <= 2; k++) {
                int e = m.veh[k];
                if (e < 0 || !g_veh[e].active || g_veh[e].wrecked) continue;
                alive++;
                closest = minf(closest, dist_xz(g_veh[e].rb.pos, player_pos()));
                // the gunners on board take pot shots
                if (dist_xz(g_veh[e].rb.pos, player_pos()) < 60 && rng_chance(&g_aiRng, dt * 1.2f)) {
                    v3 from = g_veh[e].rb.pos + V3(0, 1.5f, 0);
                    v3 dir = norm(player_pos() + V3(0, 1, 0) - from + rng_unit(&g_aiRng) * 3.0f);
                    fire_shot(from, dir, 120, 9, -3);
                    shot_fx(WP_SMG, from, false);
                }
            }
            no_goal();
            if (alive == 0 || closest > 300) {
                say(SP_TEO, "Lost them. Heading home with Lou's money.");
                objective("Bring the boat back to the jetty.");
                next_step();
            }
        } break;
        case 5: {
            int b = m.veh[0];
            if (!g_veh[b].active || g_veh[b].wrecked) { mission_fail("The boat was destroyed."); break; }
            goal(SP.dock, 15);
            if (player_at(SP.dock, 25)) { say(SP_LOU, "Three thousand! That man always did have good taste."); next_step(); }
        } break;
        case 6:
            if (!talking()) mission_pass();
            break;
    }
}

static void m_demolition(float dt) {
    MissionRun& m = g_m;
    switch (m.step) {
        case 0:
            cut_begin();
            cut_shot(SP.garage + V3(6, 2.2f, -6), SP.garage + V3(1, 1.6f, 1), 9.0f);
            say(SP_ROOK, "Kane is building his resort office in the port. Machines worth millions, insured for nothing.");
            say(SP_DANI, "You want me to... scratch them?");
            say(SP_ROOK, "I want you to make them very, very flat. Rocket launcher's in the crate. Don't ask.");
            next_step();
            break;
        case 1:
            if (cutscene_active()) break;
            m.state = MS_RUN;
            give_weapon(WP_RPG, 6);
            select_weapon(WP_RPG);
            for (int k = 0; k < 3; k++) {
                v3 p = SP.site + V3(-12.0f + k * 12.0f, 0, 8.0f + (k % 2) * 6.0f);
                p.y = world_ground(p + V3(0, 5, 0), 5.0f);
                int v = vehicle_spawn(k == 1 ? VT_VAN : VT_PICKUP, p, k * 0.8f, 0xF5C400);
                track_veh(k, v);
                if (v >= 0) { g_veh[v].ai = AI_PARKED; g_veh[v].health = 600; }
            }
            for (int i = 0; i < 4; i++) {
                v3 p = SP.site + V3(-14.0f + i * 9.0f, 0, -6.0f);
                int pi = spawn_armed_ped(p, PI, FAC_KANE, i == 1 ? WP_RIFLE : WP_PISTOL, PED_GUARD, 3);
                track_ped(pi);
            }
            objective("Destroy Kane's yellow site vehicles.");
            next_step();
            break;
        case 2: {
            int left = 0;
            no_goal();
            for (int k = 0; k < 3; k++) {
                int v = m.veh[k];
                if (v >= 0 && g_veh[v].active && !g_veh[v].wrecked) { left++; if (!m.hasGoal) goal(g_veh[v].rb.pos, 4); }
            }
            objective("Destroy Kane's yellow site vehicles. (%d left)", left);
            if (left == 0) {
                wanted_add(2);
                say(SP_DANI, "That's going to be on the evening news. Time to vanish.");
                objective("Lose the police.");
                next_step();
            }
        } break;
        case 3:
            no_goal();
            if (g_wanted.stars == 0) { say(SP_ROOK, "Beautiful. Kane's insurance man just cried into his coffee."); next_step(); }
            break;
        case 4:
            if (!talking()) mission_pass();
            break;
    }
    (void)dt;
}

static void m_night_shift(float dt) {
    MissionRun& m = g_m;
    switch (m.step) {
        case 0:
            if (G.hours > 6.0f && G.hours < 21.0f) G.hours = 22.0f;
            cut_begin();
            cut_shot(SP.garage + V3(-7, 2.4f, -5), SP.garage + V3(1, 1.6f, 1), 9.0f);
            say(SP_ROOK, "The Barracudas took a ledger from Lou years ago. Who paid what, who owes what.");
            say(SP_ROOK, "Kane wants it. It's in their warehouse tonight, before he picks it up.");
            say(SP_TEO, "Then we pick it up first. Dani, you're with me.");
            say(SP_DANI, "Always.");
            next_step();
            break;
        case 1:
            if (cutscene_active()) break;
            m.state = MS_RUN;
            spawn_buddy();
            give_weapon(WP_SMG, 120);
            give_weapon(WP_SHOTGUN, 24);
            select_weapon(WP_SMG);
            G.noPolice = true;
            for (int i = 0; i < 7; i++) {
                float a = i * 0.9f;
                v3 p = SP.warehouse + V3(cosf(a) * 14.0f, 0, sinf(a) * 14.0f);
                spawn_gang(p, a, i % 3 == 0 ? WP_RIFLE : (i % 3 == 1 ? WP_SMG : WP_SHOTGUN), 4, true);
            }
            objective("Go to the Barracuda warehouse with Dani.");
            next_step();
            break;
        case 2: {
            goal(SP.warehouse, 15);
            int alive = group_alive(4);
            if (m.buddy >= 0 && (!g_peds[m.buddy].active || g_peds[m.buddy].dead)) { mission_fail("Dani went down."); break; }
            if (player_at(SP.warehouse, 45) || alive < 7) objective("Clear out the warehouse. (%d left)", alive);
            if (alive == 0) {
                say(SP_DANI, "That's all of them. The ledger is in the office... got it.");
                say(SP_TEO, "Let's get out before more show up.");
                m.goal = SP.warehouse;
                next_step();
            }
        } break;
        case 3:
            if (m.stepT > 3 && m.counter == 0) {
                // second wave arrives
                for (int i = 0; i < 4; i++) {
                    v3 p = SP.warehouse + V3(-40.0f + i * 6, 0, 30.0f);
                    spawn_gang(p, 0, WP_SMG, 5, false);
                }
                say(SP_GOON, "They're in the warehouse! Get them!");
                m.counter = 1;
            }
            objective("Fight off the reinforcements. (%d left)", group_alive(5));
            if (m.buddy >= 0 && (!g_peds[m.buddy].active || g_peds[m.buddy].dead)) { mission_fail("Dani went down."); break; }
            if (m.counter == 1 && group_alive(5) == 0) { say(SP_TEO, "Ledger's safe. Lou's going to cry."); next_step(); }
            break;
        case 4:
            if (!talking()) mission_pass();
            break;
    }
    (void)dt;
}

static void m_skydive(float dt) {
    MissionRun& m = g_m;
    switch (m.step) {
        case 0:
            cut_begin();
            cut_shot(SP.shack + V3(-8, 2.6f, -6), SP.shack + V3(-1.6f, 1.5f, 0), 9.0f);
            say(SP_LOU, "The ledger says Kane's accountant meets his bankers at the observatory. Every Sunday.");
            say(SP_DANI, "And the road up there is full of Kane security.");
            say(SP_LOU, "Then don't take the road, mija. Take the sky. Teo left a plane at the airport.");
            next_step();
            break;
        case 1: {
            if (cutscene_active()) break;
            m.state = MS_RUN;
            v3 ap = SP.airport;
            int pl = vehicle_spawn(VT_PLANE, ap, 0, 0xFF4F9A);
            track_veh(0, pl);
            objective("Get in the plane at the airport.");
            next_step();
        } break;
        case 2: {
            int pl = m.veh[0];
            if (pl < 0 || !g_veh[pl].active || g_veh[pl].wrecked) { mission_fail("The plane was destroyed."); break; }
            goal(g_veh[pl].rb.pos, 6);
            if (G.player.vehicle == pl) { objective("Fly above Monte Sol and jump out (F)."); next_step(); }
        } break;
        case 3: {
            v3 roof = SP.observatory + V3(-25, 0, -10);
            roof.y = terrain_height(roof.x, roof.z) + 16.0f;
            goal(roof, 15);
            if (G.player.vehicle < 0 && G.player.ch.state != CS_PARACHUTE && G.player.ch.state != CS_AIR) {
                // landed somewhere
                if (dist_xz(G.player.ch.pos, roof) < 16 && G.player.ch.pos.y > roof.y - 3) {
                    say(SP_DANI, "Touchdown on the dome! The accountant's briefcase... gotcha.");
                    give_weapon(WP_SNIPER, 10);
                    next_step();
                } else if (m.flag) {
                    mission_fail("You missed the observatory roof.");
                }
            }
            if (G.player.vehicle < 0 && (G.player.ch.state == CS_PARACHUTE || G.player.ch.state == CS_AIR)) { m.flag = true; objective("Land on the observatory roof."); }
        } break;
        case 4:
            if (m.stepT > 1.5f && m.counter == 0) {
                for (int i = 0; i < 4; i++) {
                    v3 p = SP.observatory + V3(10.0f + i * 5, 0, 30.0f);
                    int pi = spawn_armed_ped(p, PI, FAC_KANE, WP_PISTOL, PED_COMBAT, 6);
                    track_ped(pi);
                }
                say(SP_KANE, "(on a radio) Whoever is on my roof: you are trespassing on very expensive property.");
                m.counter = 1;
            }
            objective("Escape from Monte Sol (get 300 m away).");
            no_goal();
            if (dist_xz(G.player.ch.pos, SP.observatory) > 300 || (G.player.vehicle >= 0 && dist_xz(player_pos(), SP.observatory) > 300)) {
                say(SP_DANI, "Lou, we have Kane's whole money trail. Bank names, bribes, everything.");
                next_step();
            }
            break;
        case 5:
            if (!talking()) mission_pass();
            break;
    }
    (void)dt;
}

static int g_kaneHeli = -1;
static void m_last_resort(float dt) {
    MissionRun& m = g_m;
    switch (m.step) {
        case 0:
            cut_begin();
            cut_shot(SP.shack + V3(-10, 3.0f, 7), SP.shack + V3(-1.6f, 1.5f, 0), 8.0f);
            cut_shot(SP.towerBase + V3(-30, 6, -30), SP.tower, 6.0f);
            say(SP_LOU, "The evidence went to the newspaper this morning. Kane is running. Helicopter on his tower.");
            say(SP_TEO, "Then I'm going to be in the air before he is.");
            say(SP_DANI, "And I'll make sure he doesn't get to that helicopter in one piece. Let's end this.");
            next_step();
            break;
        case 1:
            if (cutscene_active()) break;
            m.state = MS_RUN;
            spawn_buddy();
            give_weapon(WP_RIFLE, 240);
            select_weapon(WP_RIFLE);
            G.noPolice = true;
            for (int i = 0; i < 8; i++) {
                float a = i * TAU / 8;
                v3 p = SP.towerBase + V3(cosf(a) * 16.0f, 0, sinf(a) * 16.0f);
                p = snap_to_sidewalk(p);
                int pi = spawn_armed_ped(p, a + PI, FAC_KANE, i % 2 ? WP_RIFLE : WP_SHOTGUN, PED_GUARD, 7);
                track_ped(pi);
            }
            objective("Go to Kane Tower.");
            next_step();
            break;
        case 2: {
            goal(SP.towerBase, 12);
            int alive = group_alive(7);
            if (m.buddy >= 0 && (!g_peds[m.buddy].active || g_peds[m.buddy].dead)) { mission_fail("Dani went down."); break; }
            if (player_at(SP.towerBase, 60) || alive < 8) objective("Take out Kane Security. (%d left)", alive);
            if (alive == 0) {
                // Kane's helicopter lifts off; a second one waits for us
                v3 hp = SP.tower;
                int kh = vehicle_spawn(VT_HELI, hp + V3(0, 1.5f, 0), 0, 0x101010);
                track_veh(1, kh);
                g_kaneHeli = kh;
                if (kh >= 0) { g_veh[kh].driver = 1; g_veh[kh].ai = AI_RACER + 2; g_veh[kh].rotor = 1; g_veh[kh].health = 1400; }
                v3 lot = SP.towerBase + V3(18, 0, 0);
                lot.y = world_ground(lot + V3(0, 3, 0), 3.0f);
                int myh = vehicle_spawn(VT_HELI, lot, 0, 0xFF4F9A);
                track_veh(2, myh);
                say(SP_KANE, "You think this is over? I own this island. I'll be back with lawyers.");
                say(SP_TEO, "Dani, there's a chopper in the plaza! Get in, I'll fly. You aim.");
                objective("Get in the helicopter.");
                next_step();
            }
        } break;
        case 3: {
            int myh = m.veh[2];
            if (myh < 0 || !g_veh[myh].active || g_veh[myh].wrecked) { mission_fail("The helicopter was destroyed."); break; }
            goal(g_veh[myh].rb.pos, 5);
            if (G.player.vehicle == myh) { objective("Shoot down Kane's black helicopter."); next_step(); }
        } break;
        case 4: {
            int kh = m.veh[1];
            if (kh < 0 || !g_veh[kh].active) { mission_fail("Kane escaped."); break; }
            Vehicle& v = g_veh[kh];
            goal(v.rb.pos, 8);
            objective("Shoot down Kane's black helicopter. (%d%%)", (int)(maxf(v.health, 0.0f) / 14.0f));
            if (dist_xz(v.rb.pos, player_pos()) > 1500) { mission_fail("Kane escaped."); break; }
            if (v.wrecked || v.health <= 0) {
                say(SP_KANE, "No, no, no-");
                say(SP_DANI, "And that's the last resort closing for good.");
                say(SP_TEO, "Let's go home. Lou's making her terrible victory punch.");
                next_step();
            }
        } break;
        case 5:
            if (!talking()) {
                cut_begin();
                cut_shot(SP.shack + V3(-14, 4.0f, 10), SP.shack + V3(-2, 1.4f, 0), 7.0f);
                cut_shot(SP.shack + V3(30, 12, -30), SP.shack + V3(-30, 0, 30), 7.0f);
                say(SP_LOU, "The council cancelled the resort. Kane's assets are frozen. And my bar stays.");
                say(SP_DANI, "Forty thousand dollars of trouble, and we'd do it all again.");
                say(SP_TEO, "Speak for yourself. I'm opening a helicopter tour company.");
                say(SP_LOU, "Drinks are on the house. Tonight only!");
                next_step();
            }
            break;
        case 6:
            if (!cutscene_active() && !talking()) mission_pass();
            break;
    }
    (void)dt;
}

typedef void (*MissionFn)(float dt);
static const MissionFn MISSION_FNS[NUM_MISSIONS] = {m_wheels, m_house_rules, m_high_altitude, m_paper_trail, m_boat_party, m_demolition, m_night_shift, m_skydive, m_last_resort};

// ---------------------------------------------------------------------
//  Hostile vehicles used by missions (boats that chase, Kane's helicopter)
// ---------------------------------------------------------------------
static void story_vehicles_update(float dt) {
    v3 pp = player_pos();
    v3 pv = G.player.vehicle >= 0 ? g_veh[G.player.vehicle].rb.vel : G.player.ch.vel;
    for (int i = 0; i < MAX_VEHICLES; i++) {
        Vehicle& v = g_veh[i];
        if (!v.active || v.wrecked || v.driver <= 0) continue;
        if (v.ai == AI_RACER + 1) {
            // chaser (cars and boats): drive straight at the player
            ai_drive_direct(v, pp, pv, 34.0f);
        } else if (v.ai == AI_RACER + 2) {
            // Kane's helicopter: climb, then fly away from the player towards the open sea
            v3 away = norm(flat(v.rb.pos - pp) + V3(0.3f, 0, 0.2f));
            v3 goalP = v.rb.pos + away * 80.0f;
            goalP.y = maxf(terrain_height(goalP.x, goalP.z), 0.0f) + 120.0f;
            v3 dv = (goalP - v.rb.pos) * 0.25f - v.rb.vel;
            v3 local = rb_dir_to_local(&v.rb, dv);
            v.inPitch = clampf(-local.z * 0.06f, -0.8f, 0.8f);
            v.inRoll = clampf(local.x * 0.06f, -0.8f, 0.8f);
            v.inLift = clampf(dv.y * 0.12f, -1, 1);
            float wantYaw = atan2f(-away.x, -away.z);
            float yaw = yaw_of(qforward(v.rb.rot));
            v.inYaw = clampf(-wrap_angle(wantYaw - yaw) * 1.5f, -1, 1);
            // the door gunner shoots back now and then
            if (dist(v.rb.pos, pp) < 140 && rng_chance(&g_aiRng, dt * 0.8f)) {
                v3 from = v.rb.pos - V3(0, 1.0f, 0);
                v3 dir = norm(pp - from + rng_unit(&g_aiRng) * 6.0f);
                fire_shot(from, dir, 200, 10, -3);
                shot_fx(WP_RIFLE, from, false);
            }
        }
    }
}

// ---------------------------------------------------------------------
//  Switching between Dani and Teo (F4)
// ---------------------------------------------------------------------
static float g_fadeT;          // > 0 fading to black / from black
static bool g_fadeSwap;
static v3 g_heroPos[NUM_HEROES];
static float g_heroYaw[NUM_HEROES];
static bool g_heroPlaced[NUM_HEROES];

static void hero_switch_begin() {
    if (mission_active() || g_fadeT > 0 || G.player.ch.state != CS_WALK) return;
    g_fadeT = 1.0f;
    g_fadeSwap = true;
    audio_play_2d(SND_SWOOSH_UI, 0.6f);
}

static void hero_switch_do() {
    Player& p = G.player;
    if (p.vehicle >= 0) player_exit_vehicle(true);
    g_heroPos[G.hero] = p.ch.pos;
    g_heroYaw[G.hero] = p.ch.yaw;
    g_heroPlaced[G.hero] = true;
    G.save.heroLook[G.hero] = p.ch.look;
    int other = 1 - G.hero;
    G.hero = other;
    v3 pos = g_heroPlaced[other] ? g_heroPos[other] : (other == 1 ? SP.shack + V3(-9, 0, 4) : W.playerStart);
    pos.y = world_ground(pos + V3(0, 3, 0), 3.0f) + 0.05f;
    float hp = p.ch.health, ar = p.ch.armor;
    int w = p.weapon;
    character_init(p.ch, pos, g_heroPlaced[other] ? g_heroYaw[other] : 0, hero_look(other));
    p.ch.health = maxf(hp, 60.0f);
    p.ch.armor = ar;
    p.ch.weapon = w;
    G.cam.yaw = p.ch.yaw;
    g_wanted.stars = 0;
    char buf[64];
    snprintf(buf, sizeof(buf), "%s", HERO_FULL[other]);
    msg_sub(buf, 2.5f);
}

static void hero_switch_update(float dt) {
    if (g_fadeT <= 0) return;
    float before = g_fadeT;
    g_fadeT -= dt * 2.2f;
    if (g_fadeSwap && before > 0.5f && g_fadeT <= 0.5f) { hero_switch_do(); g_fadeSwap = false; }
    if (g_fadeT < 0) g_fadeT = 0;
}

// ---------------------------------------------------------------------
//  Per-frame story update (called from game_update)
// ---------------------------------------------------------------------
static void story_update(float dt) {
    dialogue_update(dt);
    cutscene_update(dt);
    hero_switch_update(dt);
    story_peds_update();
    story_vehicles_update(dt);
    if (keyp(KEY_F4) && G.mode == GM_PLAY) hero_switch_begin();

    if (g_m.state == MS_NONE) {
        if (story_done() || G.mode != GM_PLAY) return;
        int id = story_step();
        v3 sp = mission_start_pos(id);
        const MissionDef& d = MISSIONS[id];
        if (G.player.vehicle < 0 && dist_xz(G.player.ch.pos, sp) < 2.2f && fabsf(G.player.ch.pos.y - sp.y) < 3) {
            if (d.hero != G.hero) {
                char buf[96];
                snprintf(buf, sizeof(buf), "This job is for %s. Press F4 to switch.", HERO_NAMES[d.hero]);
                msg_help(buf);
            } else {
                start_mission(id);
            }
        }
        return;
    }
    if (g_m.state == MS_PASSED || g_m.state == MS_FAILED) {
        g_m.resultT += dt;
        if (g_m.resultT > 4.5f) { mission_cleanup(); g_m.state = MS_NONE; }
        return;
    }
    g_m.t += dt;
    g_m.stepT += dt;
    if (g_m.timerOn) {
        if (g_m.timer <= 0) mission_fail("Out of time.");
    }
    MISSION_FNS[g_m.id](dt);
}

// the player was knocked out or busted during a mission
static void story_on_player_down(bool arrested) {
    if (mission_active()) mission_fail(arrested ? "You were busted." : "You were knocked out.");
}

static void story_init() {
    story_places_init();
    memset(&g_m, 0, sizeof(g_m));
    g_m.state = MS_NONE;
    for (int i = 0; i < 8; i++) g_m.veh[i] = -1;
    g_m.buddy = -1;
}

// goal used by the minimap / GPS: current objective or the next mission marker
static bool story_target(v3* out) {
    if (mission_active() && g_m.hasGoal) { *out = g_m.goal; return true; }
    if (g_m.state == MS_NONE && !story_done()) { *out = mission_start_pos(story_step()); return true; }
    return false;
}

// ---------------------------------------------------------------------
//  World rendering: Lou's Shack + mission markers
// ---------------------------------------------------------------------
static void draw_marker(v3 p, float r, v3 col, float t) {
    float pulse = 1.0f + 0.06f * sinf(t * 4.0f);
    // a thin glowing ring on the ground (two stacked bands, the upper one fainter)
    dyn_add(MESH_MARKER, inst_make(p + V3(0, 0.05f, 0), qyaw(t * 0.5f), V3(r * pulse, 4.0f, r * pulse), V4(col * 1.6f, 1), V4((float)MAT_NEON, 0, 0, 0)));
    dyn_add(MESH_MARKER, inst_make(p + V3(0, 0.45f, 0), qyaw(-t * 0.5f), V3(r * pulse * 1.02f, 1.2f, r * pulse * 1.02f), V4(col * 0.8f, 1), V4((float)MAT_NEON, 0, 0, 0)));
    dyn_add(MESH_ARROW, inst_make(p + V3(0, 3.2f + 0.25f * sinf(t * 3.0f), 0), qyaw(t * 1.5f), V3(0.9f, 0.9f, 0.9f), V4(col * 2.0f, 1), V4((float)MAT_NEON, 0, 0, 0)));
    sprite_add(p + V3(0, 0.6f, 0), r * 1.6f, V4(col.x, col.y, col.z, 0.35f), 2);
}

static void story_render(v3 cam, float t) {
    // Lou's Shack: a small wooden beach bar with a neon sign
    if (dist2(SP.shack, cam) < 600.0f * 600.0f) {
        v3 b = SP.shack;
        quat q = qyaw(SP.shackYaw);
        auto box = [&](v3 c, v3 he, u32 col, int mat) {
            dyn_add(MESH_BOX_CENTER, inst_make(b + qrot(q, c), q, he * 2.0f, V4(hex3(col), 1), V4((float)mat, 0, 0, 0)));
        };
        box(V3(0, 0.15f, 0), V3(4.5f, 0.15f, 3.2f), 0xA07850, MAT_WOOD);         // deck
        box(V3(0, 0.75f, -1.2f), V3(3.2f, 0.45f, 0.35f), 0x7A5230, MAT_WOOD);     // counter
        box(V3(0, 1.22f, -1.25f), V3(3.3f, 0.05f, 0.45f), 0xE8D5B0, MAT_WOOD);    // counter top
        box(V3(0, 1.6f, 1.4f), V3(3.2f, 1.3f, 0.12f), 0x8A6440, MAT_WOOD);        // back wall
        for (int k = -1; k <= 1; k += 2) {
            box(V3(k * 3.4f, 1.6f, -2.6f), V3(0.1f, 1.45f, 0.1f), 0x5A3A20, MAT_WOOD);
            box(V3(k * 3.4f, 1.6f, 1.4f), V3(0.1f, 1.45f, 0.1f), 0x5A3A20, MAT_WOOD);
        }
        // thatched roof
        dyn_add(MESH_PRISM, inst_make(b + qrot(q, V3(0, 3.0f, -0.6f)), q * qyaw(PI * 0.5f), V3(8.2f, 1.4f, 9.6f), V4(hex3(0xC9A45C), 1), V4((float)MAT_PALMLEAF, 0, 0, 0)));
        // neon sign + bottles
        u32 neon = (fmodf(t, 3.0f) < 2.7f) ? 0xFF4FB0 : 0x802060;
        box(V3(0, 2.6f, -2.55f), V3(1.6f, 0.08f, 0.04f), neon, MAT_NEON);
        box(V3(0, 2.32f, -2.55f), V3(1.1f, 0.06f, 0.04f), 0x3DE0D0, MAT_NEON);
        for (int k = 0; k < 9; k++) box(V3(-2.4f + k * 0.6f, 2.0f, 1.2f), V3(0.07f, 0.16f, 0.07f), PASTELS[k % 10], MAT_GLASS);
        // stools
        for (int k = 0; k < 4; k++) {
            v3 sp = V3(-2.1f + k * 1.4f, 0, -2.1f);
            dyn_add(MESH_CYL, inst_make(b + qrot(q, sp), q, V3(0.05f, 0.75f, 0.05f), V4(0.8f, 0.8f, 0.8f, 1), V4((float)MAT_METAL, 0, 0, 0)));
            dyn_add(MESH_CYL, inst_make(b + qrot(q, sp + V3(0, 0.75f, 0)), q, V3(0.22f, 0.06f, 0.22f), V4(hex3(0xFF4F9A), 1), V4((float)MAT_CLOTH, 0, 0, 0)));
        }
        if (g_sky.night > 0.2f) sprite_add(b + qrot(q, V3(0, 2.5f, -2.7f)), 3.0f, V4(1.0f, 0.3f, 0.7f, 0.5f * g_sky.night), 2);
    }
    // Rook's garage sign
    if (dist2(SP.garage, cam) < 500.0f * 500.0f) {
        v3 g = SP.garage + V3(0, 0, 0);
        dyn_add(MESH_BOX_CENTER, inst_make(g + V3(3.5f, 3.2f, 3.5f), qyaw(0.6f), V3(3.4f, 0.8f, 0.15f), V4(hex3(0x202428), 1), V4((float)MAT_METAL, 0, 0, 0)));
        dyn_add(MESH_BOX_CENTER, inst_make(g + V3(3.4f, 3.2f, 3.4f), qyaw(0.6f), V3(2.9f, 0.18f, 0.16f), V4(hex3(0xB7E35A), 1), V4((float)MAT_NEON, 0, 0, 0)));
    }
    // markers
    if (G.mode == GM_PLAY || G.mode == GM_PAUSE) {
        if (g_m.state == MS_NONE && !story_done()) {
            v3 sp = mission_start_pos(story_step());
            if (dist2(sp, cam) < 400 * 400) draw_marker(sp, 1.4f, V3(1.0f, 0.78f, 0.2f), t);
        } else if (mission_active() && g_m.hasGoal && g_m.goalR >= 6.0f) {
            if (dist2(g_m.goal, cam) < 600 * 600) draw_marker(V3(g_m.goal.x, world_ground(g_m.goal + V3(0, 5, 0), 5.0f), g_m.goal.z), minf(g_m.goalR * 0.5f, 6.0f), V3(1.0f, 0.85f, 0.25f), t);
        }
    }
}

// ---------------------------------------------------------------------
//  HUD pieces: subtitles, objective, timer, result screens, fades
// ---------------------------------------------------------------------
static void story_hud_draw() {
    float s = g_ui.scale;
    float W_ = g_ui.w, H_ = g_ui.h;
    // cutscene letterbox
    if (g_letterbox > 0.01f) {
        float bh = 110 * s * g_letterbox;
        ui_rect(0, 0, W_, bh, rgba8(0, 0, 0, 255));
        ui_rect(0, H_ - bh, W_, bh, rgba8(0, 0, 0, 255));
        if (g_cutscene) ui_text(W_ - 40 * s, H_ - 40 * s, 18 * s, "ENTER  skip", rgba8(200, 200, 200, 160), ALIGN_RIGHT);
    }
    // subtitles
    const Line* l = current_line();
    if (l && G.settings.subtitles) {
        char buf[220];
        snprintf(buf, sizeof(buf), "%s:  %s", SPEAKER_NAMES[l->speaker], l->text);
        float size = 27 * s;
        float tw = ui_text_width(buf, size);
        float y = H_ - (g_letterbox > 0.5f ? 150 : 190) * s;
        float a = clampf(g_lineT * 6.0f, 0, 1);
        ui_rect(W_ * 0.5f - tw * 0.5f - 20 * s, y - 34 * s, tw + 40 * s, 48 * s, rgba8(0, 0, 0, (int)(130 * a)));
        float nw = ui_text_width(SPEAKER_NAMES[l->speaker], size);
        ui_text(W_ * 0.5f - tw * 0.5f, y, size, SPEAKER_NAMES[l->speaker], rgba_hex(SPEAKER_COLORS[l->speaker], (int)(255 * a)));
        ui_text(W_ * 0.5f - tw * 0.5f + nw, y, size, buf + strlen(SPEAKER_NAMES[l->speaker]), rgba8(255, 255, 255, (int)(255 * a)));
    }
    // objective
    if (mission_active() && g_m.state == MS_RUN && g_m.objective[0] && !g_cutscene) {
        // strip the ~ highlight markers
        char clean[128];
        int k = 0;
        for (const char* c = g_m.objective; *c && k < 127; c++) if (*c != '~') clean[k++] = *c;
        clean[k] = 0;
        float size = 26 * s;
        float tw = ui_text_width(clean, size);
        float y = H_ - 120 * s;
        ui_rect(W_ * 0.5f - tw * 0.5f - 18 * s, y - 32 * s, tw + 36 * s, 44 * s, rgba8(10, 10, 20, 150));
        ui_rect(W_ * 0.5f - tw * 0.5f - 18 * s, y + 10 * s, tw + 36 * s, 3 * s, rgba8(255, 200, 80, 220));
        ui_text(W_ * 0.5f, y, size, clean, rgba8(255, 236, 190, 255), ALIGN_CENTER);
    }
    if (g_m.timerOn && mission_active()) {
        char buf[32];
        int tt = (int)maxf(g_m.timer, 0.0f);
        snprintf(buf, sizeof(buf), "%d:%02d", tt / 60, tt % 60);
        ui_text_shadow(W_ - 40 * s, 260 * s, 44 * s, buf, g_m.timer < 15 ? rgba8(255, 90, 90) : rgba8(255, 255, 255), ALIGN_RIGHT);
    }
    // result banners
    if (g_m.state == MS_PASSED || g_m.state == MS_FAILED) {
        float t = g_m.resultT;
        float a = clampf(t * 3.0f, 0, 1) * clampf((4.5f - t) * 2.0f, 0, 1);
        bool ok = g_m.state == MS_PASSED;
        float y = H_ * 0.34f;
        ui_rect(0, y - 70 * s, W_, 130 * s, rgba8(0, 0, 0, (int)(150 * a)));
        ui_text_shadow(W_ * 0.5f, y, 74 * s, ok ? "MISSION COMPLETE" : "MISSION FAILED", ok ? rgba8(255, 210, 90, (int)(255 * a)) : rgba8(255, 80, 90, (int)(255 * a)), ALIGN_CENTER, 0.1f);
        char buf[128];
        if (ok) snprintf(buf, sizeof(buf), "%s     +$%d", MISSIONS[g_m.id].title, MISSIONS[g_m.id].reward);
        else snprintf(buf, sizeof(buf), "%s", g_m.failReason);
        ui_text_shadow(W_ * 0.5f, y + 44 * s, 28 * s, buf, rgba8(255, 255, 255, (int)(230 * a)), ALIGN_CENTER);
    }
    // character switch fade
    if (g_fadeT > 0) {
        float a = 1.0f - fabsf(g_fadeT - 0.5f) * 2.0f;
        ui_rect(0, 0, W_, H_, rgba8(0, 0, 0, (int)(255 * saturate(a * 1.3f))));
    }
}

// ---------------------------------------------------------------------
//  Story tab in the pause menu
// ---------------------------------------------------------------------
static void story_tab_draw(float x0, float y0, float w, float h) {
    float s = g_ui.scale;
    ui_rect(x0, y0, w, h, CA(10, 10, 22, 160));
    // left: mission list
    float lw = 640 * s;
    ui_text(x0 + 40 * s, y0 + 60 * s, 34 * s, "LAST RESORT", CA(255, 255, 255, 255), ALIGN_LEFT, 0, 0.1f);
    ui_text(x0 + 40 * s, y0 + 96 * s, 20 * s, "Save Lou's Shack from Victor Kane.", CA(200, 200, 215, 255));
    int cur = story_step();
    for (int i = 0; i < NUM_MISSIONS; i++) {
        float y = y0 + 130 * s + i * 62 * s;
        bool done = i < cur, now = i == cur;
        u32 bg = now ? rgba8(255, 90, 180, 150) : CA(255, 255, 255, done ? 22 : 10);
        ui_rect(x0 + 30 * s, y, lw - 30 * s, 54 * s, bg);
        char buf[96];
        snprintf(buf, sizeof(buf), "%d.  %s", i + 1, i <= cur ? MISSIONS[i].title : "???");
        ui_text(x0 + 50 * s, y + 36 * s, 25 * s, buf, done ? CA(170, 230, 190, 255) : (now ? CA(255, 255, 255, 255) : CA(150, 150, 165, 255)));
        ui_text(x0 + lw - 20 * s, y + 36 * s, 19 * s, i <= cur ? HERO_NAMES[MISSIONS[i].hero] : "", rgba_hex(HERO_COLORS[MISSIONS[i].hero], 255), ALIGN_RIGHT);
        if (done) ui_text(x0 + lw - 90 * s, y + 36 * s, 19 * s, "done", CA(170, 230, 190, 255), ALIGN_RIGHT);
    }
    // right: current job + the cast
    float rx = x0 + lw + 60 * s;
    if (cur < NUM_MISSIONS) {
        ui_text(rx, y0 + 60 * s, 24 * s, mission_active() ? "CURRENT JOB" : "NEXT JOB", CA(190, 190, 210, 255));
        ui_text(rx, y0 + 108 * s, 44 * s, MISSIONS[cur].title, CA(255, 210, 90, 255), ALIGN_LEFT, 0, 0.08f);
        ui_text(rx, y0 + 150 * s, 22 * s, MISSIONS[cur].blurb, CA(230, 230, 240, 255));
        char buf[128];
        snprintf(buf, sizeof(buf), "Play as %s  -  reward $%d", HERO_FULL[MISSIONS[cur].hero], MISSIONS[cur].reward);
        ui_text(rx, y0 + 186 * s, 21 * s, buf, rgba_hex(HERO_COLORS[MISSIONS[cur].hero], 255));
        if (mission_active()) {
            char clean[128]; int k = 0;
            for (const char* c = g_m.objective; *c && k < 127; c++) if (*c != '~') clean[k++] = *c;
            clean[k] = 0;
            ui_text(rx, y0 + 222 * s, 21 * s, clean, CA(255, 236, 190, 255));
        } else {
            ui_text(rx, y0 + 222 * s, 21 * s, "Go to the yellow marker (follow the GPS line).", CA(200, 200, 215, 255));
        }
    } else {
        ui_text(rx, y0 + 108 * s, 44 * s, "Story complete!", CA(255, 210, 90, 255), ALIGN_LEFT, 0, 0.08f);
        ui_text(rx, y0 + 150 * s, 22 * s, "Lou's Shack is saved. The island is yours.", CA(230, 230, 240, 255));
    }
    struct Bio { int who; const char* line; } bios[] = {
        {SP_DANI, "Dani Marlowe - getaway driver and mechanic. Never met an engine she couldn't wake up."},
        {SP_TEO, "Teo Calder - ex-navy helicopter pilot, terrible dancer, loyal to a fault."},
        {SP_LOU, "Aunt Lou - runs Lou's Shack on Coral Beach. Makes a dangerous punch."},
        {SP_ROOK, "Rook - fixer in Port Brava. Asks no questions, answers fewer."},
        {SP_KANE, "Victor Kane - developer who wants Coral Beach for a private resort."},
    };
    for (int i = 0; i < ARRAY_COUNT(bios); i++) {
        float y = y0 + 300 * s + i * 54 * s;
        ui_rect(rx, y, 10 * s, 40 * s, rgba_hex(SPEAKER_COLORS[bios[i].who], 255));
        ui_text(rx + 24 * s, y + 28 * s, 20 * s, bios[i].line, CA(225, 225, 235, 255));
    }
    ui_text(rx, y0 + h - 40 * s, 19 * s, "F4: switch between Dani and Teo (outside missions)", CA(180, 180, 195, 230));
}
