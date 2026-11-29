// =====================================================================
//  NEON PALMS - shops.cpp
//  "Sunset Threads" clothing stores: walk into the purple marker to try
//  on tops, pants, shoes, hats, glasses and hair. The camera turns to
//  the character, every change previews live, you pay when you leave.
// =====================================================================

#define NUM_SHOPS 3
static v3 g_shopPos[NUM_SHOPS];
static const char* SHOP_NAMES[NUM_SHOPS] = {"Sunset Threads - Coral Beach", "Sunset Threads - Midtown", "Sunset Threads - Downtown"};

enum ShopCat {
    SC_TOP, SC_TOPCOL, SC_OUTER, SC_BOTTOM, SC_PANTSCOL, SC_SHOES, SC_SHOECOL, SC_HAT, SC_HATCOL, SC_GLASSES, SC_HAIR, SC_HAIRCOL, SC_BEARD, SC_COUNT
};
static const char* SHOP_CAT_NAMES[SC_COUNT] = {"Top", "Top color", "Jacket / pattern color", "Bottoms", "Bottoms color", "Shoes", "Shoe color",
                                              "Hat", "Hat color", "Glasses", "Hair", "Hair color", "Beard"};
static const int SHOP_PRICES[SC_COUNT] = {120, 40, 60, 90, 30, 80, 25, 45, 15, 70, 60, 50, 20};
static const char* TOP_NAMES[TOP_COUNT] = {"T-shirt", "Tank top", "Shirt", "Open jacket", "Hoodie", "Floral shirt", "Suit", "Swimwear"};
static const char* BOTTOM_NAMES[BOT_COUNT] = {"Long pants", "Shorts", "Skirt", "Swim shorts"};
static const char* SHOE_NAMES[SHOE_COUNT] = {"Sneakers", "Boots", "Sandals"};
static const char* HAT_NAMES[HAT_COUNT] = {"No hat", "Cap", "Beanie", "Sun hat", "Cowboy hat", "Helmet"};
static const char* GLASSES_NAMES[3] = {"None", "Sunglasses", "Aviators"};
static const char* HAIR_NAMES[HAIR_COUNT] = {"Short", "Long", "Bald", "Buzz cut", "Ponytail", "Bun", "Curly", "Bob"};
static const u32 PALETTE[] = {0xF4F4F4, 0x1C1C1C, 0xD93A3A, 0xFF4F9A, 0xFF8C42, 0xF5C400, 0x58D68D, 0x1FB5A8, 0x2E86DE, 0x6A2C91,
                              0x34495E, 0x8A6440, 0xD6C7A1, 0x3DE0D0, 0xB04DFF, 0x2C3E50, 0xE8D5B0, 0x7B3FB0};
static const u32 HAIR_PALETTE[] = {0x1A1110, 0x3B2414, 0x7A4A21, 0xC8A04F, 0x0D0D0D, 0xA33A1F, 0x7F7F7F, 0xF0E0C0, 0xFF4F9A, 0x3DE0D0};

struct ShopState {
    int shop;
    int sel;
    Look original;
    float camAngle;
    float t;
    float cooldown;     // after leaving, until the player walks out of the marker
};
static ShopState g_shop;

static v3 shop_find_spot(v3 want) {
    v3 p = snap_to_sidewalk(want);
    return p;
}

static void blip_letter_big(float x, float y, float r, u32 col, const char* letter) {
    ui_circle(x, y, r + 2 * g_ui.scale, rgba8(0, 0, 0, 200), 16);
    ui_circle(x, y, r, col, 16);
    ui_text(x, y + r * 0.55f, r * 1.5f, letter, rgba8(20, 16, 10, 255), ALIGN_CENTER);
}

static void shops_init() {
    g_shopPos[0] = shop_find_spot(SP.shack + V3(-40, 0, -60));
    g_shopPos[1] = shop_find_spot(V3(-160, 0, -260));
    g_shopPos[2] = shop_find_spot(DOWNTOWN_CENTER + V3(-90, 0, 40));
    g_shop.cooldown = 0;
}

static int palette_index(u32 c, const u32* pal, int n) {
    for (int i = 0; i < n; i++) if (pal[i] == c) return i;
    return 0;
}

// value of a category as (index, count) and a label
static void shop_value(const Look& l, int cat, int* idx, int* count, char* label, int n) {
    int np = ARRAY_COUNT(PALETTE), nh = ARRAY_COUNT(HAIR_PALETTE);
    switch (cat) {
        case SC_TOP: *idx = l.top; *count = TOP_COUNT; snprintf(label, n, "%s", TOP_NAMES[l.top]); break;
        case SC_TOPCOL: *idx = palette_index(l.shirt, PALETTE, np); *count = np; snprintf(label, n, "#%d", *idx + 1); break;
        case SC_OUTER: *idx = palette_index(l.jacket, PALETTE, np); *count = np; snprintf(label, n, "#%d", *idx + 1); break;
        case SC_BOTTOM: *idx = l.bottom; *count = BOT_COUNT; snprintf(label, n, "%s", BOTTOM_NAMES[l.bottom]); break;
        case SC_PANTSCOL: *idx = palette_index(l.pants, PALETTE, np); *count = np; snprintf(label, n, "#%d", *idx + 1); break;
        case SC_SHOES: *idx = l.shoeStyle; *count = SHOE_COUNT; snprintf(label, n, "%s", SHOE_NAMES[l.shoeStyle]); break;
        case SC_SHOECOL: *idx = palette_index(l.shoes, PALETTE, np); *count = np; snprintf(label, n, "#%d", *idx + 1); break;
        case SC_HAT: *idx = l.hat; *count = HAT_COUNT; snprintf(label, n, "%s", HAT_NAMES[l.hat]); break;
        case SC_HATCOL: *idx = palette_index(l.hatCol, PALETTE, np); *count = np; snprintf(label, n, "#%d", *idx + 1); break;
        case SC_GLASSES: *idx = l.glasses; *count = 3; snprintf(label, n, "%s", GLASSES_NAMES[l.glasses % 3]); break;
        case SC_HAIR: *idx = l.hairStyle; *count = HAIR_COUNT; snprintf(label, n, "%s", HAIR_NAMES[l.hairStyle % HAIR_COUNT]); break;
        case SC_HAIRCOL: *idx = palette_index(l.hair, HAIR_PALETTE, nh); *count = nh; snprintf(label, n, "#%d", *idx + 1); break;
        case SC_BEARD: *idx = l.beard; *count = 2; snprintf(label, n, "%s", l.beard ? "Yes" : "No"); break;
        default: *idx = 0; *count = 1; label[0] = 0; break;
    }
}

static void shop_set(Look& l, int cat, int idx) {
    switch (cat) {
        case SC_TOP: l.top = (u8)idx; break;
        case SC_TOPCOL: l.shirt = PALETTE[idx]; break;
        case SC_OUTER: l.jacket = PALETTE[idx]; break;
        case SC_BOTTOM: l.bottom = (u8)idx; break;
        case SC_PANTSCOL: l.pants = PALETTE[idx]; break;
        case SC_SHOES: l.shoeStyle = (u8)idx; break;
        case SC_SHOECOL: l.shoes = PALETTE[idx]; break;
        case SC_HAT: l.hat = (u8)idx; break;
        case SC_HATCOL: l.hatCol = PALETTE[idx]; break;
        case SC_GLASSES: l.glasses = (u8)idx; break;
        case SC_HAIR: l.hairStyle = idx; break;
        case SC_HAIRCOL: l.hair = HAIR_PALETTE[idx]; break;
        case SC_BEARD: l.beard = (u8)idx; break;
    }
}

static u32 shop_swatch(const Look& l, int cat) {
    switch (cat) {
        case SC_TOPCOL: return l.shirt;
        case SC_OUTER: return l.jacket;
        case SC_PANTSCOL: return l.pants;
        case SC_SHOECOL: return l.shoes;
        case SC_HATCOL: return l.hatCol;
        case SC_HAIRCOL: return l.hair;
        default: return 0xFFFFFFFF;
    }
}

static int shop_cost() {
    const Look& a = g_shop.original;
    const Look& b = G.player.ch.look;
    int cost = 0;
    for (int c = 0; c < SC_COUNT; c++) {
        int ia, na, ib, nb;
        char tmp[64];
        shop_value(a, c, &ia, &na, tmp, 64);
        shop_value(b, c, &ib, &nb, tmp, 64);
        bool changed = ia != ib;
        if (c == SC_TOPCOL) changed = a.shirt != b.shirt;
        if (c == SC_OUTER) changed = a.jacket != b.jacket;
        if (c == SC_PANTSCOL) changed = a.pants != b.pants;
        if (c == SC_SHOECOL) changed = a.shoes != b.shoes;
        if (c == SC_HATCOL) changed = a.hatCol != b.hatCol;
        if (c == SC_HAIRCOL) changed = a.hair != b.hair;
        if (changed) cost += SHOP_PRICES[c];
    }
    return cost;
}

static void shop_open(int i) {
    G.mode = GM_SHOP;
    g_shop.shop = i;
    g_shop.sel = 0;
    g_shop.original = G.player.ch.look;
    g_shop.camAngle = 0;
    g_shop.t = 0;
    G.player.ch.vel = V3(0, 0, 0);
    G.player.ch.weapon = WP_FIST;
    plat_capture_mouse(false);
    audio_play_2d(SND_SWOOSH_UI, 0.5f);
}

static void shop_close(bool buy) {
    int cost = shop_cost();
    if (buy && cost > 0) {
        if (G.money < cost) { msg_sub("Not enough money for all of that.", 2.5f); audio_play_2d(SND_FAIL, 0.4f); return; }
        add_money(-cost);
        G.st->moneySpent += cost;
        G.save.heroLook[G.hero] = G.player.ch.look;
        char buf[64];
        snprintf(buf, sizeof(buf), "New look!  -$%d", cost);
        msg_sub(buf, 2.5f);
        audio_play_2d(SND_CASH, 0.7f);
        game_save();
    } else {
        G.player.ch.look = g_shop.original;
    }
    G.player.ch.weapon = G.player.weapon;
    G.mode = GM_PLAY;
    g_shop.cooldown = 1.0f;
    plat_capture_mouse(true);
}

// called every frame in play: enter a store by walking into its marker
static void shops_update(float dt) {
    if (g_shop.cooldown > 0) {
        bool inside = false;
        for (int i = 0; i < NUM_SHOPS; i++) if (dist_xz(G.player.ch.pos, g_shopPos[i]) < 2.5f) inside = true;
        if (!inside) g_shop.cooldown -= dt;
        return;
    }
    if (G.mode != GM_PLAY || G.player.vehicle >= 0 || mission_active() || g_wanted.stars > 0) return;
    for (int i = 0; i < NUM_SHOPS; i++)
        if (dist_xz(G.player.ch.pos, g_shopPos[i]) < 1.6f && fabsf(G.player.ch.pos.y - g_shopPos[i].y) < 3) shop_open(i);
}

static void shops_render(v3 cam, float t) {
    if (G.mode == GM_SHOP) return;
    for (int i = 0; i < NUM_SHOPS; i++) {
        if (dist2(g_shopPos[i], cam) > 300 * 300) continue;
        draw_marker(g_shopPos[i], 1.1f, V3(0.75f, 0.35f, 1.0f), t);
        // a little sign: hanger shape in neon
        v3 sp = g_shopPos[i] + V3(0, 3.0f, 0);
        dyn_add(MESH_BOX_CENTER, inst_make(sp, qyaw(t * 0.8f), V3(1.4f, 0.08f, 0.08f), V4(1.6f, 0.7f, 2.2f, 1), V4((float)MAT_NEON, 0, 0, 0)));
    }
}

static void shop_camera() {
    Character& c = G.player.ch;
    g_shop.t += 1.0f / 60.0f;
    // in front of the character, swaying slowly; right-drag turns it
    float a = c.yaw + sinf(g_shop.t * 0.4f) * 0.45f + g_shop.camAngle;
    v3 target = c.pos + V3(0, 1.0f, 0);
    G.cam.pos = target + V3(-sinf(a) * 3.3f, 0.2f, -cosf(a) * 3.3f) + V3(cosf(a), 0, -sinf(a)) * 0.6f;
    G.cam.target = target;
    G.cam.fov = 42;
}

static bool shop_input() {
    bool up = keyp(KEY_UP) || keyp(KEY_W) || padp(PAD_UP);
    bool down = keyp(KEY_DOWN) || keyp(KEY_S) || padp(PAD_DOWN);
    bool left = keyp(KEY_LEFT) || keyp(KEY_A) || padp(PAD_LEFT);
    bool right = keyp(KEY_RIGHT) || keyp(KEY_D) || padp(PAD_RIGHT);
    if (up) { g_shop.sel = (g_shop.sel + SC_COUNT) % (SC_COUNT + 1); g_shop.sel = (g_shop.sel + SC_COUNT) % (SC_COUNT + 1); }
    if (down) g_shop.sel = (g_shop.sel + 1) % (SC_COUNT + 1);
    if (up || down) audio_play_2d(SND_BLIP, 0.3f);
    // mouse: hover rows, click arrows, drag to turn the character
    float s = g_ui.scale;
    float px = g_ui.w - 640 * s, py = 120 * s, rowH = 50 * s;
    for (int i = 0; i <= SC_COUNT; i++) {
        float y = py + 90 * s + i * rowH;
        bool in = g_in.mx >= px && g_in.mx < px + 580 * s && g_in.my >= y && g_in.my < y + rowH;
        if (in && (g_in.mdx != 0 || g_in.mdy != 0)) g_shop.sel = i;
        if (in && g_in.mpressed[0]) {
            g_shop.sel = i;
            if (i < SC_COUNT) { if (g_in.mx < px + 290 * s) left = true; else right = true; }
            else { shop_close(true); return true; }
        }
    }
    if (g_in.mdown[1]) g_shop.camAngle += g_in.mdx * 0.01f;
    if (g_shop.sel < SC_COUNT && (left || right)) {
        Look& l = G.player.ch.look;
        int idx, count;
        char tmp[64];
        shop_value(l, g_shop.sel, &idx, &count, tmp, 64);
        idx = (idx + (right ? 1 : count - 1)) % count;
        shop_set(l, g_shop.sel, idx);
        audio_play_2d(SND_CLICK, 0.4f, 0, right ? 1.1f : 0.9f);
    }
    if (keyp(KEY_ENTER) || keyp(KEY_SPACE) || padp(PAD_A)) {
        if (g_shop.sel == SC_COUNT) shop_close(true);
    }
    if (keyp(KEY_ESCAPE) || padp(PAD_B)) shop_close(false);
    if (keyp(KEY_F11)) plat_set_fullscreen(!plat_is_fullscreen());
    return true;
}

static void shop_draw() {
    float s = g_ui.scale;
    float W_ = g_ui.w, H_ = g_ui.h;
    float px = W_ - 640 * s, py = 120 * s, pw = 580 * s, rowH = 50 * s;
    ui_rect_hgrad(px - 40 * s, 0, 680 * s, H_, rgba8(8, 4, 20, 0), rgba8(8, 4, 20, 230));
    ui_text(px, py + 10 * s, 44 * s, "SUNSET THREADS", rgba8(255, 255, 255, 255), ALIGN_LEFT, 0, 0.12f);
    ui_rect_hgrad(px, py + 24 * s, 330 * s, 4 * s, rgba8(176, 77, 255), rgba8(255, 90, 180, 0));
    ui_text(px, py + 60 * s, 20 * s, SHOP_NAMES[g_shop.shop], rgba8(200, 190, 230, 230));
    {
        char mb[48];
        snprintf(mb, sizeof(mb), "$%d", G.money);
        ui_text(px + pw, py + 60 * s, 24 * s, mb, rgba8(120, 255, 160, 255), ALIGN_RIGHT);
    }
    const Look& l = G.player.ch.look;
    char buf[64];
    for (int i = 0; i < SC_COUNT; i++) {
        float y = py + 90 * s + i * rowH;
        bool sel = g_shop.sel == i;
        if (sel) ui_rect_hgrad(px, y, pw, rowH - 6 * s, rgba8(176, 77, 255, 190), rgba8(176, 77, 255, 40));
        else ui_rect(px, y, pw, rowH - 6 * s, rgba8(255, 255, 255, i % 2 ? 10 : 18));
        ui_text(px + 20 * s, y + rowH * 0.6f, 23 * s, SHOP_CAT_NAMES[i], rgba8(235, 235, 245, 255));
        int idx, count;
        shop_value(l, i, &idx, &count, buf, sizeof(buf));
        u32 sw = shop_swatch(l, i);
        float vx = px + pw - 40 * s;
        if (sw != 0xFFFFFFFF) {
            ui_rect(vx - 92 * s, y + 10 * s, 70 * s, rowH - 26 * s, rgba8(0, 0, 0, 200));
            ui_rect(vx - 90 * s, y + 12 * s, 66 * s, rowH - 30 * s, rgba_hex(sw, 255));
        } else {
            ui_text(vx - 20 * s, y + rowH * 0.6f, 22 * s, buf, rgba8(61, 225, 220, 255), ALIGN_RIGHT);
        }
        if (sel) {
            ui_chevron(vx - 10 * s, y + rowH * 0.45f, 7 * s, 1, rgba8(255, 255, 255, 230));
            float lx = sw != 0xFFFFFFFF ? vx - 104 * s : vx - 32 * s - ui_text_width(buf, 22 * s);
            ui_chevron(lx, y + rowH * 0.45f, 7 * s, -1, rgba8(255, 255, 255, 230));
        }
    }
    int cost = shop_cost();
    float by = py + 90 * s + SC_COUNT * rowH + 10 * s;
    bool selBuy = g_shop.sel == SC_COUNT;
    ui_rect(px, by, pw, 64 * s, selBuy ? rgba8(90, 215, 120, 230) : rgba8(40, 120, 70, 200));
    snprintf(buf, sizeof(buf), cost > 0 ? "BUY THIS LOOK   $%d" : "KEEP THIS LOOK", cost);
    ui_text(px + pw * 0.5f, by + 42 * s, 28 * s, buf, rgba8(255, 255, 255, 255), ALIGN_CENTER);
    if (cost > G.money) ui_text(px + pw * 0.5f, by + 92 * s, 21 * s, "Not enough money", rgba8(255, 110, 110, 255), ALIGN_CENTER);
    ui_rect(0, H_ - 66 * s, W_, 66 * s, rgba8(0, 0, 0, 120));
    ui_text(40 * s, H_ - 26 * s, 20 * s, "Up/Down: choose    Left/Right: change    ENTER on BUY: pay    ESC: leave    Right-drag: turn", rgba8(220, 220, 232, 230));
}

// icons on the big map (pause menu)
static void map_story_icons(float ox, float oy, float size, float x0, float y0, float w, float h) {
    float s = g_ui.scale;
    auto icon = [&](v3 p, u32 col, const char* letter) {
        v2 uv = world_to_map_uv(p);
        float x = ox + uv.x * size, y = oy + uv.y * size;
        if (x < x0 + 8 || x > x0 + w - 8 || y < y0 + 8 || y > y0 + h - 8) return;
        blip_letter_big(x, y, 10 * s, col, letter);
    };
    icon(SP.shack, rgba8(255, 111, 181), "L");
    icon(SP.garage, rgba8(183, 227, 90), "R");
    for (int i = 0; i < NUM_SHOPS; i++) icon(g_shopPos[i], rgba8(190, 110, 255), "C");
    if (g_m.state == MS_NONE && !story_done()) icon(mission_start_pos(story_step()), rgba8(255, 205, 70), MISSIONS[story_step()].hero == 0 ? "D" : "T");
    if (mission_active() && g_m.hasGoal) icon(g_m.goal, rgba8(255, 205, 70), "!");
}
