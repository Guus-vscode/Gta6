// =====================================================================
//  NEON PALMS - combat.cpp
//  Weapons for the player and NPCs: firing, damage, deaths, grenades,
//  pickups, the weapon wheel, and the AI of armed peds (gang members,
//  cops on foot, and the partner who follows the player).
// =====================================================================

static void on_ped_killed(Ped& p, int shooter);
// g_blame (declared in player.cpp): who caused the current explosion (-1 player, -2 nobody)

// ---------------------------------------------------------------------
//  Inventory helpers
// ---------------------------------------------------------------------
static inline bool has_weapon(int w) { return w == WP_FIST || (G.player.owned & (1u << w)) != 0; }

static void give_weapon(int w, int ammo) {
    Player& p = G.player;
    bool had = has_weapon(w);
    p.owned |= 1u << w;
    if (WDEF[w].clip > 0) {
        int total = p.ammo[w] + p.clip[w] + ammo;
        total = mini(total, WDEF[w].maxAmmo + WDEF[w].clip);
        int c = mini(total, WDEF[w].clip);
        if (!had || p.clip[w] == 0) { p.clip[w] = c; p.ammo[w] = total - c; }
        else p.ammo[w] = total - p.clip[w];
    }
    if (!had) p.weapon = w;
}

static void player_weapons_reset() {
    Player& p = G.player;
    for (int i = 0; i < WP_COUNT; i++) { p.ammo[i] = 0; p.clip[i] = 0; }
    p.owned = 0;
    p.weapon = WP_FIST;
}

static int weapon_total_ammo(int w) { return G.player.ammo[w] + G.player.clip[w]; }

// ---------------------------------------------------------------------
//  Damage
// ---------------------------------------------------------------------
static void player_damage(float dmg, v3 from) {
    Player& p = G.player;
    if (p.invuln > 0 || dmg <= 0) return;
    float diff = G.settings.difficulty == 0 ? 0.6f : (G.settings.difficulty == 2 ? 1.35f : 1.0f);
    dmg *= diff;
    if (p.ch.armor > 0) {
        float a = minf(p.ch.armor, dmg * 0.7f);
        p.ch.armor -= a;
        dmg -= a;
    }
    p.ch.health -= dmg;
    p.lastHurtT = 0;
    G.damageFlash = maxf(G.damageFlash, clampf(dmg / 25.0f, 0.25f, 0.8f));
    v3 d = flat(from - p.ch.pos);
    if (len2(d) > 0.01f) {
        G.hitDirYaw = atan2f(-d.x, -d.z);
        G.hitDirT = 1.2f;
    }
}

static void ped_damage(int idx, float dmg, v3 dir, int shooter, bool head) {
    Ped& p = g_peds[idx];
    if (!p.active || p.dead) return;
    p.ch.health -= dmg * (head ? 2.5f : 1.0f);
    p.lastHitT = 0;
    // blood-ish puff (kept mild)
    v3 hp = p.ch.pos + V3(0, head ? 1.6f : 1.1f, 0);
    if (G.settings.blood)
        for (int k = 0; k < 3; k++) spawn_smoke(hp, dir * 1.5f + rng_unit(&g_prng) * 0.8f, 0.18f, 0.35f, V3(0.45f, 0.03f, 0.04f), 0.8f);
    if (p.ch.health <= 0) {
        p.dead = true;
        p.killedByPlayer = shooter == -1;
        if (p.ch.state != CS_RAGDOLL) character_ragdoll(p.ch, dir * 4.0f + V3(0, 1.5f, 0));
        on_ped_killed(p, shooter);
    } else if (p.mode == PED_COMBAT || p.mode == PED_COP || p.faction == FAC_COP) {
        // flinch but keep fighting; big hits knock them down
        if (dmg > 60) character_ragdoll(p.ch, dir * 3.0f + V3(0, 1.5f, 0));
        p.alertT = 10;
    } else {
        character_ragdoll(p.ch, dir * 5.0f + V3(0, 2, 0));
    }
    if (shooter == -1 && head) G.st->headshots++;
}

// ---------------------------------------------------------------------
//  Hitscan shots for everyone. shooter: -1 player, >= 0 ped index
// ---------------------------------------------------------------------
static int g_shotsThisFrame;

static bool fire_shot(v3 origin, v3 dir, float range, float damage, int shooter, bool tracer = true) {
    RayHit hit;
    float best = range;
    bool any = world_raycast(origin, dir, range, &hit, COLF_PROP);
    if (any) best = hit.t;
    int hitPed = -1, hitVeh = -1;
    bool head = false, hitPlayer = false;
    for (int i = 0; i < MAX_PEDS; i++) {
        Ped& p = g_peds[i];
        if (!p.active || i == shooter || p.ch.state == CS_IN_VEHICLE) continue;
        if (p.dead && p.ch.state == CS_DEAD) continue;
        if (shooter >= 0 && g_peds[shooter].faction == p.faction && p.faction != FAC_CIVIL) continue;   // no friendly fire
        if (dist2(p.ch.pos, origin) > sqr(best + 2)) continue;
        bool lying = p.ch.state == CS_RAGDOLL || p.ch.state == CS_LIE;
        for (int s = 0; s < 3; s++) {
            v3 c = p.ch.pos + V3(0, lying ? 0.3f : (s == 0 ? 0.55f : s == 1 ? 1.2f : 1.62f), 0);
            float r = s == 2 ? 0.16f : 0.32f;
            v3 oc = c - origin;
            float t = dot(oc, dir);
            if (t < 0 || t > best) continue;
            if (len2(oc - dir * t) < r * r) { best = t; hitPed = i; hitVeh = -1; head = s == 2 && !lying; hitPlayer = false; }
        }
    }
    // the player (on foot)
    Player& pl = G.player;
    if (shooter != -1 && pl.vehicle < 0 && pl.ch.state != CS_DEAD) {
        for (int s = 0; s < 2; s++) {
            v3 c = pl.ch.pos + V3(0, s == 0 ? 0.6f : 1.35f, 0);
            v3 oc = c - origin;
            float t = dot(oc, dir);
            if (t < 0 || t > best) continue;
            if (len2(oc - dir * t) < 0.36f * 0.36f) { best = t; hitPlayer = true; hitPed = -1; hitVeh = -1; }
        }
    }
    for (int i = 0; i < MAX_VEHICLES; i++) {
        Vehicle& v = g_veh[i];
        if (!v.active || (shooter == -1 && i == pl.vehicle)) continue;
        if (shooter >= 0 && g_peds[shooter].ride == i) continue;
        const VehicleDef& d = vdef(&v);
        if (dist2(v.rb.pos, origin + dir * clampf(dot(v.rb.pos - origin, dir), 0, best)) > sqr(len(d.halfExt) + 1)) continue;
        for (int s = 0; s < d.nSph; s++) {
            v3 c = rb_local_to_world(&v.rb, V3(d.sph[s].x, d.sph[s].y, d.sph[s].z));
            v3 oc = c - origin;
            float t = dot(oc, dir);
            if (t < 0 || t > best) continue;
            if (len2(oc - dir * t) < d.sph[s].w * d.sph[s].w) { best = t; hitVeh = i; hitPed = -1; hitPlayer = false; }
        }
    }
    v3 hp = origin + dir * best;
    if (shooter == -1) {
        for (int i = 0; i < MAX_PEDS; i++) {
            Ped& p = g_peds[i];
            if (!p.active || p.dead || p.mode != PED_GUARD) continue;
            v3 oc = p.ch.pos - origin;
            float t = clampf(dot(oc, dir), 0, best);
            if (len2(oc - dir * t) < 8.0f * 8.0f) p.alertT = 10;
        }
    }
    if (tracer && g_shotsThisFrame < 24) {
        g_shotsThisFrame++;
        int n = clampi((int)(best / 6.0f), 2, 10);
        for (int k = 1; k < n; k++) sprite_add(origin + dir * (best * k / n), 0.05f, V4(3, 2.4f, 1.2f, 0.5f), 2);
    }
    bool living = false;
    if (hitPed >= 0) {
        ped_damage(hitPed, damage, dir, shooter, head);
        living = true;
        if (shooter == -1) {
            G.hitMarker = 0.25f;
            Ped& p = g_peds[hitPed];
            if (p.faction == FAC_COP) wanted_crime(2, p.ch.pos, 1000.0f);
            else if (p.faction == FAC_CIVIL) wanted_crime(1, p.ch.pos, 60.0f);
        }
    } else if (hitPlayer) {
        player_damage(damage, origin);
        living = true;
    } else if (hitVeh >= 0) {
        Vehicle& v = g_veh[hitVeh];
        if (shooter == -1) v.playerHitT = G.time + 0.001f;
        vehicle_damage(v, damage * 3.0f);
        v.sleeping = false;
        for (int k = 0; k < 5; k++) spawn_spark(hp, rng_unit(&g_prng) * 4.0f - dir * 3.0f);
        // occupants can be hit through the windows
        if (hitVeh == pl.vehicle && shooter != -1 && rng_chance(&g_gameRng, 0.18f)) player_damage(damage * 0.5f, origin);
        if (shooter == -1) {
            G.hitMarker = 0.2f;
            if (v.type == VT_POLICE) wanted_crime(1, v.rb.pos, 1000.0f);
        }
    } else if (any) {
        for (int k = 0; k < 4; k++) spawn_spark(hp, rng_unit(&g_prng) * 3.0f + hit.n * 2.0f);
        spawn_smoke(hp, hit.n, 0.35f, 0.7f, V3(0.7f, 0.65f, 0.6f), 0.4f);
    } else if (hp.y < 1.0f && terrain_height(hp.x, hp.z) < 0) {
        spawn_spray(V3(hp.x, 0.2f, hp.z), V3(0, 3, 0), 0.4f, 0.5f);
    }
    return living;
}

// witnesses call the police a little later
static float g_reportT = -1;
static v3 g_reportPos;
static void report_crime(v3 where) {
    if (g_wanted.stars > 0 || g_reportT > 0) return;
    g_reportT = rng_range(&g_gameRng, 6.0f, 12.0f);
    g_reportPos = where;
}
static void reports_update(float dt) {
    if (g_reportT <= 0) return;
    g_reportT -= dt;
    if (g_reportT <= 0) {
        g_reportT = -1;
        if (g_wanted.stars == 0 && !G.noPolice) {
            wanted_add(1);
            g_wanted.lastSeen = g_reportPos;
            msg_sub("Someone called the police.", 3.0f);
        }
    }
}

static bool g_groupAlert[8];

// gunshot sound + panic for any shooter
static void shot_fx(int w, v3 origin, bool byPlayer) {
    const WeaponDef& d = WDEF[w];
    float pitch = d.soundPitch * rng_range(&g_prng, 0.95f, 1.05f);
    if (byPlayer) audio_play_2d(d.sound, w == WP_SMG ? 0.55f : 0.75f, 0, pitch);
    else audio_play_at(d.sound, origin, 0.8f, 30.0f, pitch);
    bool witnessed = false;
    for (int i = 0; i < MAX_PEDS; i++) {
        Ped& p = g_peds[i];
        if (!p.active || p.dead) continue;
        float d2 = dist2(p.ch.pos, origin);
        if (p.faction == FAC_CIVIL && d2 < 50.0f * 50.0f) { ped_flee_from(p, origin, 12.0f); if (d2 < 35.0f * 35.0f) witnessed = true; }
        if (p.mode == PED_GUARD && d2 < 70.0f * 70.0f) p.alertT = 10;
    }
    if (byPlayer) {
        if (cop_nearby(origin, 60.0f)) wanted_crime(1, origin, 1000.0f);
        else if (witnessed) report_crime(origin);
    }
}

// fire weapon w from origin towards dir (applies pellets and spread)
static void weapon_fire(int w, v3 origin, v3 dir, int shooter, float spreadMul, float dmgMul) {
    const WeaponDef& d = WDEF[w];
    if (w == WP_RPG) {
        g_blame = shooter;
        fire_rocket(origin + dir * 0.8f, dir, V3(0, 0, 0), -1);
        return;
    }
    v3 up = fabsf(dir.y) > 0.95f ? V3(1, 0, 0) : V3(0, 1, 0);
    v3 r = norm(cross(dir, up)), u = cross(r, dir);
    for (int k = 0; k < d.pellets; k++) {
        float a = rng_range(&g_prng, 0, TAU), m = sqrtf(rng_f(&g_prng)) * d.spread * spreadMul;
        v3 dd = norm(dir + r * (cosf(a) * m) + u * (sinf(a) * m));
        fire_shot(origin, dd, d.range, d.damage * dmgMul, shooter, k < 3);
    }
}

// ---------------------------------------------------------------------
//  Grenades (projectile kind 1)
// ---------------------------------------------------------------------
static void throw_grenade(v3 p, v3 vel, int shooter) {
    for (int i = 0; i < MAX_PROJ; i++) {
        if (g_proj[i].active) continue;
        g_proj[i].active = true;
        g_proj[i].p = p;
        g_proj[i].v = vel;
        g_proj[i].life = 2.6f;
        g_proj[i].owner = shooter;
        g_proj[i].kind = 1;
        audio_play_at(SND_WHOOSH, p, 0.5f, 10.0f, 1.6f);
        return;
    }
}

// ---------------------------------------------------------------------
//  World pickups (weapons, health, armor) + drops from enemies
// ---------------------------------------------------------------------
enum PickupKind { PK_WEAPON, PK_HEALTH, PK_ARMOR, PK_CASH, PK_AMMO };
struct Pickup {
    bool active;
    int kind, weapon, amount;
    v3 p;
    float respawnT;   // > 0 counting down until it comes back (fixed pickups)
    bool fixed;
    float life;       // dropped pickups vanish
};
#define MAX_PICKUPS 96
static Pickup g_pick[MAX_PICKUPS];

static int pickup_add(int kind, int weapon, int amount, v3 p, bool fixed) {
    for (int i = 0; i < MAX_PICKUPS; i++) {
        if (g_pick[i].active || g_pick[i].respawnT > 0) continue;
        Pickup& k = g_pick[i];
        memset(&k, 0, sizeof(k));
        k.active = true;
        k.kind = kind; k.weapon = weapon; k.amount = amount; k.p = p; k.fixed = fixed;
        k.life = fixed ? 1e9f : 40.0f;
        return i;
    }
    return -1;
}

static v3 ground_at(float x, float z) {
    v3 p = V3(x, 0, z);
    p.y = world_ground(V3(x, 400, z), 0.0f);
    return p;
}

static void pickups_init() {
    memset(g_pick, 0, sizeof(g_pick));
    struct Fixed { int kind, w, amount; float x, z; } list[] = {
        {PK_WEAPON, WP_BAT, 1, 1210, 150},       {PK_WEAPON, WP_PISTOL, 30, -130, -260},   {PK_WEAPON, WP_SMG, 60, 790, -860},
        {PK_WEAPON, WP_SHOTGUN, 16, -640, 20},   {PK_WEAPON, WP_RIFLE, 60, -820, 860},     {PK_WEAPON, WP_SNIPER, 10, -620, -610},
        {PK_WEAPON, WP_RPG, 3, 880, -980},       {PK_WEAPON, WP_GRENADE, 5, 420, 760},     {PK_HEALTH, 0, 50, -210, 190},
        {PK_HEALTH, 0, 50, 1240, 380},           {PK_HEALTH, 0, 50, 300, -420},            {PK_ARMOR, 0, 100, 620, 120},
        {PK_ARMOR, 0, 100, -420, -380},          {PK_HEALTH, 0, 50, -760, 940},            {PK_ARMOR, 0, 100, 900, -760},
        {PK_WEAPON, WP_PISTOL, 30, 1320, -40},   {PK_HEALTH, 0, 50, 60, 520},              {PK_WEAPON, WP_SMG, 60, -300, 640},
    };
    for (int i = 0; i < ARRAY_COUNT(list); i++) {
        v3 p = ground_at(list[i].x, list[i].z);
        // keep pickups off the water and out of buildings: nudge to the nearest sidewalk
        RoadHit rh;
        if (road_nearest(p.x, p.z, 60.0f, &rh)) {
            const RoadEdge& e = W.edges[rh.edge];
            v3 right = V3(-rh.dir.z, 0, rh.dir.x);
            float side = rh.lateral >= 0 ? 1.0f : -1.0f;
            p = p - right * rh.lateral + right * side * (e.halfW + e.sideW * 0.5f);
            p = ground_at(p.x, p.z);
        }
        if (p.y < 0.3f) continue;
        pickup_add(list[i].kind, list[i].w, list[i].amount, p + V3(0, 0.6f, 0), true);
    }
}

static void pickup_collect(Pickup& k) {
    Player& p = G.player;
    char buf[96];
    switch (k.kind) {
        case PK_WEAPON:
            give_weapon(k.weapon, k.amount);
            snprintf(buf, sizeof(buf), "%s  +%d", WDEF[k.weapon].name, k.amount);
            msg_sub(buf, 2.0f);
            break;
        case PK_AMMO:
            if (has_weapon(k.weapon)) give_weapon(k.weapon, k.amount);
            else give_weapon(k.weapon, k.amount);
            snprintf(buf, sizeof(buf), "%s ammo  +%d", WDEF[k.weapon].name, k.amount);
            msg_sub(buf, 1.6f);
            break;
        case PK_HEALTH:
            if (p.ch.health >= 100) return;
            p.ch.health = minf(100.0f, p.ch.health + k.amount);
            msg_sub("Health", 1.2f);
            break;
        case PK_ARMOR:
            if (p.ch.armor >= 100) return;
            p.ch.armor = minf(100.0f, p.ch.armor + k.amount);
            msg_sub("Body armor", 1.2f);
            break;
        case PK_CASH:
            add_money(k.amount);
            snprintf(buf, sizeof(buf), "+$%d", k.amount);
            msg_sub(buf, 1.2f);
            break;
    }
    audio_play_2d(k.kind == PK_CASH ? SND_CASH : SND_PICKUP, 0.6f);
    k.active = false;
    if (k.fixed) k.respawnT = 180.0f;
}

static void pickups_update(float dt, v3 pp) {
    for (int i = 0; i < MAX_PICKUPS; i++) {
        Pickup& k = g_pick[i];
        if (!k.active) {
            if (k.respawnT > 0) { k.respawnT -= dt; if (k.respawnT <= 0) { k.respawnT = 0; k.active = true; } }
            continue;
        }
        k.life -= dt;
        if (k.life <= 0) { k.active = false; continue; }
        float d2 = dist2(k.p, pp);
        if (G.player.vehicle < 0 && d2 < 1.6f * 1.6f && G.player.ch.state != CS_RAGDOLL) pickup_collect(k);
    }
}

static void pickups_render(v3 cam, float t) {
    for (int i = 0; i < MAX_PICKUPS; i++) {
        Pickup& k = g_pick[i];
        if (!k.active) continue;
        if (dist2(k.p, cam) > 160.0f * 160.0f) continue;
        float bob = sinf(t * 2.0f + i) * 0.1f;
        quat q = qyaw(t * 1.5f + i);
        v3 pos = k.p + V3(0, bob, 0);
        v4 glow;
        int mesh;
        switch (k.kind) {
            case PK_WEAPON: mesh = MESH_WEAP0 + k.weapon; glow = V4(1.0f, 0.6f, 0.2f, 0.5f); break;
            case PK_HEALTH: mesh = MESH_PICK_HEALTH; glow = V4(0.2f, 1.0f, 0.4f, 0.5f); break;
            case PK_ARMOR: mesh = MESH_PICK_ARMOR; glow = V4(0.3f, 0.6f, 1.0f, 0.5f); break;
            case PK_CASH: mesh = MESH_PICK_CASH; glow = V4(0.3f, 1.0f, 0.4f, 0.5f); break;
            default: mesh = MESH_PICK_AMMO; glow = V4(1.0f, 0.85f, 0.3f, 0.5f); break;
        }
        float sc = k.kind == PK_WEAPON ? 1.6f : 1.0f;
        if (k.kind == PK_WEAPON && k.weapon == WP_BAT) q = q * qaxis(V3(0, 0, 1), PI * 0.5f);
        dyn_add(mesh, inst_make(pos, q, V3(sc, sc, sc), V4(1, 1, 1, 1), V4(0, 0, 0, 0)));
        sprite_add(pos, 1.0f + 0.15f * sinf(t * 4.0f), glow, 2);
    }
}

static void drop_from_ped(const Ped& p) {
    v3 at = p.ch.pos + V3(rng_range(&g_gameRng, -0.5f, 0.5f), 0.4f, rng_range(&g_gameRng, -0.5f, 0.5f));
    at.y = world_ground(at + V3(0, 1, 0), 1.0f) + 0.4f;
    if (p.ch.weapon >= WP_PISTOL && p.ch.weapon < WP_COUNT && rng_chance(&g_gameRng, 0.75f)) {
        const WeaponDef& d = WDEF[p.ch.weapon];
        pickup_add(PK_AMMO, p.ch.weapon, maxi(d.clip, d.ammoBox / 2), at, false);
    }
    if (rng_chance(&g_gameRng, 0.5f)) pickup_add(PK_CASH, 0, 20 + rng_int(&g_gameRng, 80), at + V3(0.4f, 0, 0.3f), false);
}

// ---------------------------------------------------------------------
//  Kill bookkeeping: stats, wanted level, drops
// ---------------------------------------------------------------------
static int g_missionKills[8];   // kills per mission group

static void on_ped_killed(Ped& p, int shooter) {
    if (p.group > 0 && p.group < 8) g_missionKills[p.group]++;
    if (p.ch.weapon >= WP_BAT) drop_from_ped(p);
    if (shooter != -1) return;
    Stats& st = *G.st;
    if (p.faction == FAC_COP) { st.copKills++; wanted_crime(2, p.ch.pos, 1000.0f); if (g_wanted.stars < 2) wanted_add(2 - g_wanted.stars); }
    else if (p.faction == FAC_GANG || p.faction == FAC_KANE) st.gangKills++;
    else if (p.faction == FAC_CIVIL) { st.civKills++; wanted_crime(1, p.ch.pos, 80.0f); }
}

// ---------------------------------------------------------------------
//  Player weapon handling
// ---------------------------------------------------------------------
static const int WHEEL_SLOTS[8] = {WP_PISTOL, WP_SMG, WP_SHOTGUN, WP_RIFLE, WP_SNIPER, WP_RPG, WP_GRENADE, WP_BAT};

static void select_weapon(int w) {
    Player& p = G.player;
    if (!has_weapon(w) || p.weapon == w) return;
    p.weapon = w;
    p.reloadT = 0;
    p.ch.reloadT = 0;
    audio_play_2d(SND_CLICK, 0.4f, 0, 0.8f);
}

static void cycle_weapon(int dir) {
    Player& p = G.player;
    for (int k = 1; k <= WP_COUNT; k++) {
        int w = ((p.weapon + dir * k) % WP_COUNT + WP_COUNT) % WP_COUNT;
        if (has_weapon(w)) { select_weapon(w); return; }
    }
}

static void start_reload() {
    Player& p = G.player;
    int w = p.weapon;
    const WeaponDef& d = WDEF[w];
    if (d.clip <= 1 || p.reloadT > 0 || p.clip[w] >= d.clip || p.ammo[w] <= 0) return;
    p.reloadT = d.reload;
    p.ch.reloadT = 1.0f;
    audio_play_2d(SND_RELOAD, 0.5f);
}

static void finish_reload() {
    Player& p = G.player;
    int w = p.weapon;
    int need = WDEF[w].clip - p.clip[w];
    int take = mini(need, p.ammo[w]);
    p.clip[w] += take;
    p.ammo[w] -= take;
}

static bool in_aim() { return g_in.mdown[1] || (g_in.pad && g_in.lt > 0.5f); }
static bool in_fire() { return g_in.mdown[0] || (g_in.pad && g_in.rt > 0.5f); }

// aim assist for gamepads: nudge the camera towards the closest hostile near the crosshair
static void aim_assist(float dt) {
    if (!g_in.pad || !G.settings.aimAssist) return;
    v3 cf = norm(G.cam.target - G.cam.pos);
    float best = 0.96f;
    v3 tgt = V3(0, 0, 0);
    bool found = false;
    for (int i = 0; i < MAX_PEDS; i++) {
        Ped& pd = g_peds[i];
        if (!pd.active || pd.dead || pd.ch.state == CS_IN_VEHICLE) continue;
        bool hostile = pd.mode == PED_COMBAT || (pd.faction == FAC_COP && g_wanted.stars > 0);
        if (!hostile) continue;
        v3 to = pd.ch.pos + V3(0, 1.3f, 0) - G.cam.pos;
        float l = len(to);
        if (l > 70) continue;
        float c = dot(to / l, cf);
        if (c > best) { best = c; tgt = to / l; found = true; }
    }
    if (!found) return;
    float wantYaw = atan2f(-tgt.x, -tgt.z), wantPitch = asinf(clampf(tgt.y, -1, 1));
    G.cam.yaw += wrap_angle(wantYaw - G.cam.yaw) * saturate(dt * 6.0f);
    G.cam.pitch += (wantPitch - G.cam.pitch) * saturate(dt * 6.0f);
}

static void player_weapons(float dt) {
    Player& p = G.player;
    Character& c = p.ch;
    p.shootCd -= dt;
    p.punchCd -= dt;
    p.lastHurtT += dt;
    g_shotsThisFrame = 0;
    if (c.recoil > 0) c.recoil = maxf(0.0f, c.recoil - dt * 6.0f);
    if (c.attackT > 0) c.attackT = maxf(0.0f, c.attackT - dt * 2.4f);
    // health regeneration up to 50%
    if (p.lastHurtT > 6.0f && c.health > 0 && c.health < 50) c.health = minf(50.0f, c.health + dt * 4.0f);
    if (G.hitDirT > 0) G.hitDirT -= dt;

    // ---- weapon wheel (hold TAB / LB) ----
    bool wheelKey = key(KEY_TAB) || padd(PAD_LB);
    if (p.vehicle >= 0 && vdef(&g_veh[p.vehicle]).cls != VC_CAR) wheelKey = false;
    if (wheelKey && !p.wheelOpen) { p.wheelOpen = true; p.wheelVec = V2(0, 0); audio_play_2d(SND_SWOOSH_UI, 0.4f); }
    if (p.wheelOpen) {
        p.wheelVec.x += g_in.mdx * 0.02f;
        p.wheelVec.y += g_in.mdy * 0.02f;
        if (g_in.pad && (fabsf(g_in.rx) > 0.3f || fabsf(g_in.ry) > 0.3f)) p.wheelVec = V2(g_in.rx, -g_in.ry) * 3.0f;
        float l = len(p.wheelVec);
        if (l > 3.0f) p.wheelVec = p.wheelVec * (3.0f / l);
        if (l > 0.8f) {
            float a = atan2f(p.wheelVec.x, -p.wheelVec.y);   // 0 = up, clockwise
            int slot = ((int)floorf((a + TAU + PI / 8) / (TAU / 8))) % 8;
            p.wheelSel = slot;
        }
        g_in.mdx = g_in.mdy = 0;
        G.timeScale = approach_exp(G.timeScale, 0.25f, 10.0f, dt);
        if (!wheelKey) {
            p.wheelOpen = false;
            int w = WHEEL_SLOTS[p.wheelSel];
            if (w == WP_BAT && !has_weapon(WP_BAT)) w = WP_FIST;
            if (has_weapon(w)) select_weapon(w);
            G.timeScale = 1.0f;
        }
        return;
    }
    // number keys and mouse wheel
    for (int k = 0; k < 9; k++) {
        if (keyp(KEY_1 + k)) {
            static const int map[9] = {WP_FIST, WP_BAT, WP_PISTOL, WP_SMG, WP_SHOTGUN, WP_RIFLE, WP_SNIPER, WP_RPG, WP_GRENADE};
            select_weapon(map[k]);
        }
    }
    bool aimNow = in_aim();
    if (g_in.wheel != 0 && !(aimNow && p.weapon == WP_SNIPER)) cycle_weapon(g_in.wheel > 0 ? 1 : -1);
    if (padp(PAD_LEFT)) cycle_weapon(-1);

    int w = p.weapon;
    if (!has_weapon(w)) { w = p.weapon = WP_FIST; }
    const WeaponDef& d = WDEF[w];
    c.weapon = w;

    // reload timer
    if (p.reloadT > 0) {
        p.reloadT -= dt;
        c.reloadT = saturate(p.reloadT / maxf(d.reload, 0.01f));
        if (p.reloadT <= 0) { p.reloadT = 0; c.reloadT = 0; finish_reload(); }
    }
    if (keyp(KEY_R) && p.vehicle < 0) start_reload();
    if (padp(PAD_B) && p.vehicle < 0 && c.state == CS_WALK) start_reload();

    // ---- in vehicles ----
    if (p.vehicle >= 0) {
        Vehicle& v = g_veh[p.vehicle];
        const VehicleDef& vd = vdef(&v);
        bool fire = in_fire();
        if ((vd.cls == VC_HELI || v.type == VT_JET) && fire && p.shootCd <= 0) {
            p.shootCd = 0.55f;
            v3 f = qforward(v.rb.rot);
            v3 side = qright(v.rb.rot) * (rng_chance(&g_prng, 0.5f) ? 1.6f : -1.6f);
            v3 origin = v.rb.pos + side + f * 3.0f - qup(v.rb.rot) * 0.6f;
            v3 aimDir = f;
            if (vd.cls == VC_HELI) {
                v3 cf = norm(G.cam.target - G.cam.pos);
                aimDir = norm(lerp(f, cf, 0.7f));
            }
            g_blame = -1;
            fire_rocket(origin, aimDir, v.rb.vel, p.vehicle);
        }
        // drive-by with small guns
        p.aiming = false;
        if (vd.cls == VC_CAR && aimNow) {
            int dw = has_weapon(WP_SMG) ? WP_SMG : (has_weapon(WP_PISTOL) ? WP_PISTOL : -1);
            if (dw >= 0) {
                p.aiming = true;
                const WeaponDef& dd = WDEF[dw];
                bool trig = dd.automatic ? fire : (g_in.mpressed[0] || (g_in.pad && g_in.rt > 0.5f && p.shootCd <= -0.1f));
                if (trig && p.shootCd <= 0 && p.clip[dw] + p.ammo[dw] > 0) {
                    if (p.clip[dw] == 0) { int take = mini(dd.clip, p.ammo[dw]); p.clip[dw] = take; p.ammo[dw] -= take; }
                    p.clip[dw]--;
                    p.shootCd = dd.interval;
                    v3 cf = norm(G.cam.target - G.cam.pos);
                    RayHit h;
                    v3 aimPt = G.cam.pos + cf * 150.0f;
                    if (world_raycast(G.cam.pos + cf * 4.0f, cf, 150.0f, &h, COLF_PROP)) aimPt = h.p;
                    v3 origin = v.rb.pos + qup(v.rb.rot) * 0.6f + flat(cf) * 1.2f;
                    weapon_fire(dw, origin, norm(aimPt - origin), -1, 2.0f, 1.0f);
                    shot_fx(dw, origin, true);
                    G.st->shotsFired++;
                    G.cam.shake = maxf(G.cam.shake, 0.05f);
                }
            }
        }
        return;
    }
    if (c.state != CS_WALK) { p.aiming = false; return; }

    // ---- on foot ----
    bool gun = w >= WP_PISTOL && w <= WP_RPG;
    bool fire = in_fire();
    bool firePressed = g_in.mpressed[0] || (g_in.pad && g_in.rt > 0.5f && p.shootCd <= -0.12f);
    p.aiming = aimNow && (gun || w == WP_GRENADE);
    if (p.aiming) aim_assist(dt);
    c.aimPitch = clampf(G.cam.pitch + 0.08f, -1.2f, 1.2f);
    bool hip = !p.aiming && gun && (fire || firePressed);
    if (hip) { c.yaw = G.cam.yaw; c.aim = maxf(c.aim, 0.7f); }

    if (gun && (p.aiming || hip)) {
        bool trig = d.automatic ? fire : firePressed;
        if (trig && p.shootCd <= 0 && p.reloadT <= 0) {
            if (p.clip[w] <= 0) {
                if (p.ammo[w] > 0) start_reload();
                else if (firePressed) { audio_play_2d(SND_CLICK, 0.5f); p.shootCd = 0.3f; }
            } else {
                p.clip[w]--;
                p.shootCd = d.interval;
                v3 cf = norm(G.cam.target - G.cam.pos);
                RayHit h;
                float range = d.range;
                v3 aimPt = G.cam.pos + cf * range;
                if (world_raycast(G.cam.pos + cf * 1.5f, cf, range, &h, COLF_PROP)) aimPt = h.p;
                v3 hand = c.pos + V3(0, 1.45f, 0) + qrot(qyaw(c.yaw), V3(0.28f, 0, -0.55f));
                v3 dir = norm(aimPt - hand);
                float spreadMul = p.aiming ? 1.0f : 2.2f;
                if (len_xz(c.vel) > 2.0f) spreadMul *= 1.6f;
                weapon_fire(w, hand, dir, -1, spreadMul, 1.0f);
                shot_fx(w, hand, true);
                G.st->shotsFired++;
                c.recoil = 1.0f;
                G.cam.pitch += d.recoil * rng_range(&g_prng, 0.6f, 1.0f);
                G.cam.yaw += d.recoil * rng_range(&g_prng, -0.3f, 0.3f);
                G.cam.shake = maxf(G.cam.shake, d.recoil * 0.6f);
                if (w == WP_RPG && p.clip[w] == 0 && p.ammo[w] > 0) start_reload();
                if (p.clip[w] == 0 && p.ammo[w] > 0 && w != WP_RPG) start_reload();
            }
        }
    } else if (w == WP_GRENADE) {
        if ((firePressed || (p.aiming && firePressed)) && p.shootCd <= 0 && p.clip[w] + p.ammo[w] > 0) {
            if (p.clip[w] == 0) { p.clip[w] = 1; p.ammo[w]--; }
            p.clip[w]--;
            if (p.clip[w] == 0 && p.ammo[w] > 0) { p.clip[w] = 1; p.ammo[w]--; }
            p.shootCd = d.interval;
            c.attackT = 1.0f;
            c.yaw = G.cam.yaw;
            v3 cf = norm(G.cam.target - G.cam.pos);
            v3 dir = norm(cf + V3(0, 0.35f, 0));
            float power = p.aiming ? 17.0f : 13.0f;
            throw_grenade(c.pos + V3(0, 1.7f, 0) + flat(cf) * 0.5f, dir * power + c.vel * 0.5f, -1);
            G.st->shotsFired++;
        }
    } else if ((w == WP_FIST || w == WP_BAT) && g_in.mpressed[0] && p.punchCd <= 0) {
        p.punchCd = d.interval;
        c.attackT = 1.0f;
        audio_play_2d(SND_WHOOSH, 0.3f, 0, 1.8f);
        v3 f = V3(-sinf(c.yaw), 0, -cosf(c.yaw));
        for (int i = 0; i < MAX_PEDS; i++) {
            Ped& pd = g_peds[i];
            if (!pd.active || pd.dead || pd.ch.state == CS_IN_VEHICLE) continue;
            v3 dlt = pd.ch.pos - c.pos;
            if (len(dlt) < d.range && dot(norm(dlt), f) > 0.4f) {
                ped_damage(i, d.damage, f, -1, false);
                if (!pd.dead) character_ragdoll(pd.ch, f * (w == WP_BAT ? 6.0f : 4.5f) + V3(0, 2.5f, 0));
                audio_play_at(SND_PUNCH, pd.ch.pos, 1.0f);
                if (pd.faction == FAC_COP) wanted_crime(1, pd.ch.pos, 1000.0f);
                else if (pd.faction == FAC_CIVIL) wanted_crime(1, pd.ch.pos, 25.0f);
                if (pd.mode != PED_COMBAT && pd.faction == FAC_GANG) { pd.mode = PED_COMBAT; pd.alertT = 10; }
                break;
            }
        }
    }
}

// ---------------------------------------------------------------------
//  Armed ped AI: gang members, cops on foot, the partner
// ---------------------------------------------------------------------
static bool line_of_sight(v3 a, v3 b) {
    v3 d = b - a;
    float l = len(d);
    if (l < 0.1f) return true;
    RayHit h;
    return !world_raycast(a, d / l, l - 0.3f, &h, COLF_PROP | COLF_TREE);
}

static v3 player_target_pos() {
    Player& p = G.player;
    if (p.vehicle >= 0) return g_veh[p.vehicle].rb.pos;
    return p.ch.pos;
}

// choose a target for an armed ped: returns false if none
static bool ped_pick_target(Ped& p, int self, v3* out, int* outPed) {
    *outPed = -2;
    float best = 1e9f;
    bool found = false;
    v3 me = p.ch.pos;
    bool hatesPlayer = p.faction == FAC_GANG || p.faction == FAC_KANE || (p.faction == FAC_COP && g_wanted.stars >= 2);
    if (hatesPlayer && G.player.ch.health > 0) {
        v3 t = player_target_pos();
        float d = dist(t, me);
        if (d < 120.0f) { best = d; *out = t; *outPed = -1; found = true; }
    }
    for (int i = 0; i < MAX_PEDS; i++) {
        if (i == self) continue;
        Ped& o = g_peds[i];
        if (!o.active || o.dead || o.ch.state == CS_IN_VEHICLE) continue;
        bool enemy = false;
        if (p.faction == FAC_BUDDY) enemy = o.mode == PED_COMBAT || (o.faction == FAC_COP && g_wanted.stars >= 2 && o.mode == PED_COP);
        else if (p.faction == FAC_GANG || p.faction == FAC_KANE) enemy = o.faction == FAC_BUDDY;
        else if (p.faction == FAC_COP) enemy = o.faction == FAC_BUDDY && g_wanted.stars >= 2;
        if (!enemy) continue;
        float d = dist(o.ch.pos, me);
        if (d < best && d < 90.0f) { best = d; *out = o.ch.pos; *outPed = i; found = true; }
    }
    return found;
}

static void armed_ped_shoot(Ped& p, int self, v3 target, int targetPed, float dist, float dt) {
    Character& c = p.ch;
    int w = c.weapon;
    if (w < WP_PISTOL || w > WP_RIFLE) w = WP_PISTOL;
    const WeaponDef& d = WDEF[w];
    p.fireT -= dt;
    if (p.fireT > 0) return;
    if (p.clipLeft <= 0) {
        // reload
        p.clipLeft = d.clip;
        p.fireT = d.reload * rng_range(&g_aiRng, 1.0f, 1.5f);
        c.reloadT = 1.0f;
        return;
    }
    if (p.burst <= 0) {
        p.burst = d.automatic ? 3 + rng_int(&g_aiRng, 4) : 1 + rng_int(&g_aiRng, 2);
        p.fireT = rng_range(&g_aiRng, 0.5f, 1.4f) * (G.settings.difficulty == 0 ? 1.5f : 1.0f);
        return;
    }
    p.burst--;
    p.clipLeft--;
    p.fireT = d.interval * (d.automatic ? 1.3f : 2.5f);
    v3 from = c.pos + V3(0, 1.45f, 0) + qrot(qyaw(c.yaw), V3(0.25f, 0, -0.5f));
    v3 aimAt = target + V3(0, targetPed == -1 && G.player.vehicle >= 0 ? 0.6f : 1.15f, 0);
    // inaccuracy grows with distance and target speed; accuracy improves while the target stands still
    v3 tvel = targetPed == -1 ? (G.player.vehicle >= 0 ? g_veh[G.player.vehicle].rb.vel : G.player.ch.vel) : (targetPed >= 0 ? g_peds[targetPed].ch.vel : V3(0, 0, 0));
    float miss = (1.0f - p.accuracy) * (0.35f + dist * 0.025f) + len(tvel) * 0.04f;
    if (G.settings.difficulty == 0) miss *= 1.5f;
    aimAt += rng_unit(&g_aiRng) * miss;
    v3 dir = norm(aimAt - from);
    float dmgMul = targetPed == -1 ? 0.45f : 0.8f;
    weapon_fire(w, from, dir, self, 1.0f, dmgMul);
    shot_fx(w, from, false);
    c.recoil = 1.0f;
}

static void armed_ped_update(Ped& p, int self, float dt) {
    Character& c = p.ch;
    if (c.state == CS_RAGDOLL) {
        if (character_ragdoll_step(c, dt)) {
            if (p.dead || c.health <= 0) { c.state = CS_DEAD; p.dead = true; c.stateTime = 0; c.vel = V3(0, 0, 0); }
            else { c.state = CS_WALK; c.vel = V3(0, 0, 0); }
        }
        return;
    }
    if (c.state == CS_DEAD) { c.stateTime += dt; p.deadT += dt; return; }
    if (c.state == CS_IN_VEHICLE) return;
    p.lastHitT += dt;
    if (c.recoil > 0) c.recoil = maxf(0.0f, c.recoil - dt * 6.0f);
    if (c.reloadT > 0) c.reloadT = maxf(0.0f, c.reloadT - dt * 0.7f);
    v3 me = c.pos;
    v3 target;
    int tPed;
    bool has = ped_pick_target(p, self, &target, &tPed);
    v3 wantVel = V3(0, 0, 0);
    bool shooting = false;
    if (p.mode == PED_GUARD) {
        // idle until the player comes close or shots are fired
        if (has && dist(target, me) < 22.0f && line_of_sight(me + V3(0, 1.6f, 0), target + V3(0, 1.2f, 0))) p.alertT = 10;
        if (p.group > 0 && p.group < 8 && g_groupAlert[p.group]) p.alertT = 10;
        if (p.alertT > 0) { p.mode = PED_COMBAT; if (p.group > 0 && p.group < 8) g_groupAlert[p.group] = true; }
        else { c.aim = approach_exp(c.aim, 0.0f, 6.0f, dt); }
    }
    if (p.mode == PED_FOLLOW && !has) {
        // stay near the player
        v3 pp = G.player.ch.pos;
        float d = dist_xz(pp, me);
        if (d > 4.0f) {
            float spd = d > 12.0f ? 6.0f : (d > 7.0f ? 4.5f : 2.2f);
            wantVel = norm(flat(pp - me)) * spd;
        }
        c.aim = approach_exp(c.aim, 0.0f, 6.0f, dt);
        if (d > 60.0f) {
            // teleport behind the player when left far behind
            v3 back = pp - V3(-sinf(G.player.ch.yaw), 0, -cosf(G.player.ch.yaw)) * 2.5f;
            back.y = world_ground(back + V3(0, 2, 0), 2.0f);
            c.pos = back;
        }
    } else if ((p.mode == PED_COMBAT || p.mode == PED_FOLLOW || p.mode == PED_COP) && has) {
        float d = dist(target, me);
        bool los = line_of_sight(me + V3(0, 1.6f, 0), target + V3(0, 1.2f, 0));
        v3 to = flat(target - me);
        v3 tn = norm(to);
        float desired = c.weapon == WP_SHOTGUN ? 8.0f : (c.weapon == WP_SNIPER ? 40.0f : 16.0f);
        if (p.faction == FAC_COP && g_wanted.stars < 2) desired = 1.5f;   // run up and arrest
        if (!los || d > desired + 8.0f) wantVel = tn * 5.0f;
        else if (d < desired * 0.5f && p.faction != FAC_COP) wantVel = -tn * 2.5f;
        else {
            // strafe while shooting
            p.strafeT -= dt;
            if (p.strafeT <= 0) { p.strafeT = rng_range(&g_aiRng, 1.0f, 2.8f); p.strafeDir = rng_chance(&g_aiRng, 0.3f) ? 0.0f : (rng_chance(&g_aiRng, 0.5f) ? 1.0f : -1.0f); }
            v3 side = V3(-tn.z, 0, tn.x);
            wantVel = side * (p.strafeDir * 2.2f);
        }
        bool canShoot = los && d < WDEF[c.weapon >= WP_PISTOL ? c.weapon : WP_PISTOL].range * 0.8f && c.weapon >= WP_PISTOL;
        if (p.faction == FAC_COP && g_wanted.stars < 2) canShoot = false;
        if (canShoot) {
            shooting = true;
            c.yaw = atan2f(-to.x, -to.z);
            c.aim = approach_exp(c.aim, 1.0f, 10.0f, dt);
            c.aimPitch = atan2f(target.y + 1.0f - (me.y + 1.45f), maxf(len(to), 0.1f));
            if (c.aim > 0.8f) armed_ped_shoot(p, self, target, tPed, d, dt);
        } else {
            c.aim = approach_exp(c.aim, 0.0f, 6.0f, dt);
        }
    } else {
        c.aim = approach_exp(c.aim, 0.0f, 6.0f, dt);
        if (p.mode == PED_COMBAT && !has) { p.mode = PED_GUARD; p.alertT = 0; }
    }
    if (p.alertT > 0) p.alertT -= dt;
    // integrate movement
    float accel = 8.0f;
    c.vel.x = approach_exp(c.vel.x, wantVel.x, accel, dt);
    c.vel.z = approach_exp(c.vel.z, wantVel.z, accel, dt);
    c.pos.x += c.vel.x * dt;
    c.pos.z += c.vel.z * dt;
    float sp = len_xz(c.vel);
    if (!shooting && sp > 0.3f) c.yaw += wrap_angle(atan2f(-c.vel.x, -c.vel.z) - c.yaw) * saturate(dt * 10.0f);
    float g = world_ground(c.pos + V3(0, 0.8f, 0), 0.0f);
    float ws = water_surface_at(c.pos.x, c.pos.z);
    if (ws > g + 1.2f) { c.pos.x -= c.vel.x * dt * 2.0f; c.pos.z -= c.vel.z * dt * 2.0f; c.vel = V3(0, 0, 0); }
    c.pos.y = approach_exp(c.pos.y, g, 20.0f, dt);
    character_collide_static(c, 0.3f);
    c.animSpeed = sp / 2.4f;
    c.animPhase += sp * dt * 3.2f;
}

// ---------------------------------------------------------------------
//  Spawning armed peds
// ---------------------------------------------------------------------
static Look gang_look(Rng* r) {
    Look l = random_look(r);
    l.female = rng_chance(r, 0.2f) ? 1 : 0;
    if (l.female) l.hairStyle = HAIR_PONY;
    else l.hairStyle = rng_chance(r, 0.5f) ? HAIR_BUZZ : HAIR_SHORT;
    l.top = rng_chance(r, 0.5f) ? TOP_TANK : TOP_HOODIE;
    l.shirt = 0x6A2C91;          // the purple of the Barracudas
    l.jacket = 0x4B1F68;
    l.bottom = BOT_PANTS;
    l.pants = 0x1C1C22;
    l.hat = rng_chance(r, 0.4f) ? HAT_CAP : HAT_NONE;
    l.hatCol = 0x6A2C91;
    l.glasses = rng_chance(r, 0.3f) ? 1 : 0;
    l.bulk = rng_range(r, 1.0f, 1.25f);
    return l;
}

static Look cop_look(Rng* r) {
    Look l = random_look(r);
    l.top = TOP_SHIRT;
    l.shirt = 0x2A3E66;
    l.bottom = BOT_PANTS;
    l.pants = 0x1A2238;
    l.shoes = 0x111111; l.shoeStyle = SHOE_BOOT;
    l.hat = HAT_CAP; l.hatCol = 0x1A2238;
    l.glasses = rng_chance(r, 0.4f) ? 2 : 0;
    if (l.hairStyle == HAIR_LONG || l.hairStyle == HAIR_AFRO) l.hairStyle = HAIR_PONY;
    return l;
}

static int spawn_armed_ped(v3 pos, float yaw, int faction, int weapon, int mode, int group) {
    int i = ped_alloc();
    if (i < 0) return -1;
    Ped& p = g_peds[i];
    static Rng r = rng_make(4242);
    Look l = faction == FAC_COP ? cop_look(&r) : (faction == FAC_GANG ? gang_look(&r) : random_look(&r));
    if (faction == FAC_KANE) { l.top = TOP_SUIT; l.jacket = 0x1C1C1C; l.shirt = 0xF0F0F0; l.pants = 0x1C1C1C; l.glasses = 1; l.hat = HAT_NONE; }
    pos.y = world_ground(pos + V3(0, 2, 0), 2.0f);
    character_init(p.ch, pos, yaw, l);
    p.faction = faction;
    p.mode = mode;
    p.group = group;
    p.ch.weapon = weapon;
    p.clipLeft = WDEF[weapon].clip;
    p.accuracy = faction == FAC_COP ? 0.65f : (faction == FAC_KANE ? 0.7f : 0.5f);
    p.ch.health = faction == FAC_KANE ? 150 : 100;
    p.keep = group > 0;
    p.speed = 1.4f;
    p.cop = faction == FAC_COP;
    return i;
}

// cops jump out of police cars that stopped near the player
static void cops_dismount(float dt) {
    (void)dt;
    if (g_wanted.stars <= 0) return;
    v3 pp = player_target_pos();
    for (int i = 0; i < MAX_VEHICLES; i++) {
        Vehicle& v = g_veh[i];
        if (!v.active || v.wrecked || v.ai != AI_POLICE || v.copsOut) continue;
        if (dist(v.rb.pos, pp) > 22.0f || len(v.rb.vel) > 3.0f) continue;
        if (G.player.vehicle >= 0 && len(g_veh[G.player.vehicle].rb.vel) > 8.0f) continue;
        v.copsOut = true;
        int n = 1 + (g_wanted.stars >= 2 ? 1 : 0);
        for (int k = 0; k < n; k++) {
            v3 door = rb_local_to_world(&v.rb, V3(k == 0 ? -1.4f : 1.4f, 0, -0.3f));
            int w = g_wanted.stars >= 4 ? (k == 0 ? WP_RIFLE : WP_SHOTGUN) : (g_wanted.stars >= 3 && k == 1 ? WP_SHOTGUN : WP_PISTOL);
            int pi = spawn_armed_ped(door, yaw_of(qforward(v.rb.rot)), FAC_COP, w, PED_COP, 0);
            if (pi >= 0) g_peds[pi].vehicle = i;
        }
        v.inThrottle = 0;
        v.inBrake = 1;
    }
}

// count living hostiles of a mission group
static int group_alive(int group) {
    int n = 0;
    for (int i = 0; i < MAX_PEDS; i++) if (g_peds[i].active && !g_peds[i].dead && g_peds[i].group == group) n++;
    return n;
}

// update every armed ped (called from peds_update for combat modes)
static bool ped_is_armed_mode(const Ped& p) {
    return p.mode == PED_COMBAT || p.mode == PED_FOLLOW || p.mode == PED_GUARD || (p.mode == PED_COP && p.faction == FAC_COP);
}

// arrest by cops on foot at one star
static void cops_arrest_check(float dt) {
    if (g_wanted.stars != 1 || G.player.vehicle >= 0) return;
    for (int i = 0; i < MAX_PEDS; i++) {
        Ped& p = g_peds[i];
        if (!p.active || p.dead || p.faction != FAC_COP || p.mode != PED_COP) continue;
        if (dist(p.ch.pos, G.player.ch.pos) < 2.0f && len_xz(G.player.ch.vel) < 1.5f) {
            g_wanted.arrestTimer += dt * 1.5f;
            msg_help("A cop is cuffing you! Move to resist.");
            return;
        }
    }
}

// clean up cops on foot when the heat is gone, and old bodies
static void armed_cleanup(v3 center) {
    for (int i = 0; i < MAX_PEDS; i++) {
        Ped& p = g_peds[i];
        if (!p.active) continue;
        if (p.dead && p.deadT > 45.0f && !p.keep) { p.active = false; continue; }
        if (p.faction == FAC_COP && p.mode == PED_COP && g_wanted.stars == 0 && dist_xz(p.ch.pos, center) > 60.0f) p.active = false;
    }
}
