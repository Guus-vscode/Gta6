// =====================================================================
//  NEON PALMS - world.cpp
//  World data + procedural generation of the island "Isla Brava":
//  terrain heightmap, road network, city blocks with buildings,
//  beaches, mountain, swamp, airport, harbor, trees and props.
//  Also: static colliders + spatial queries used by physics/AI.
// =====================================================================

#define WORLD_HALF 2048.0f
#define WORLD_SIZE 4096.0f
#define HM_N 1024
#define HM_V 1025
#define HM_CELL 4.0f
#define GRID_S 128.0f
#define GRID_R 16          // grid index range -16..16
#define GRID_D 33
#define CH_N 16            // static chunks per side (256 m)
#define CH_SIZE 256.0f
#define CG_N 128           // collider grid cells per side (32 m)
#define CG_SIZE 32.0f

enum District {
    DIST_NONE, DIST_DOWNTOWN, DIST_BEACH, DIST_MIDTOWN, DIST_SUBURB, DIST_INDUSTRIAL,
    DIST_AIRPORT, DIST_MOUNTAIN, DIST_SWAMP, DIST_RURAL, DIST_WATER, DIST_COUNT
};
static const char* DISTRICT_NAMES[DIST_COUNT] = {
    "Isla Brava", "Downtown", "Coral Beach", "Midtown", "Palm Gardens", "Port Brava",
    "Brava International", "Monte Sol", "Mangrove Bayou", "The Wilds", "Open Sea"
};

struct RectF { float x0, z0, x1, z1; };
struct UrbanRect { RectF r; int d; };
static const UrbanRect URBAN_RECTS[] = {
    {{128, -640, 896, 384}, DIST_DOWNTOWN},
    {{896, -640, 1280, 1024}, DIST_BEACH},
    {{384, -1152, 1152, -640}, DIST_INDUSTRIAL},
    {{-384, -896, 384, -640}, DIST_MIDTOWN},
    {{-384, -640, 128, 512}, DIST_MIDTOWN},
    {{-128, 384, 896, 1152}, DIST_SUBURB},
    {{-896, -384, -384, 384}, DIST_SUBURB},
};
static const RectF AIRPORT_RECT = {-1480, 760, -120, 1070};
static const v3 DOWNTOWN_CENTER = {512, 0, -128};
static const v3 MOUNTAIN_CENTER = {-1000, 0, -850};
static const v3 SWAMP_CENTER = {-1380, 0, 180};

// ---------------------------------------------------------------------
//  Data structures
// ---------------------------------------------------------------------
enum RoadType { ROAD_STREET = 0, ROAD_AVENUE = 1, ROAD_RURAL = 2, ROAD_RUNWAY = 3, ROAD_APRON = 4 };

struct RoadNode {
    v3 p;
    int edge[8];
    int nEdge;
    bool grid;
    int gi, gj;
    float hx, hz;      // intersection patch half sizes
    bool light;        // traffic light
    float lightPhase;
    int district;
};
struct RoadEdge {
    int a, b;
    int p0, np;        // polyline points (inclusive of endpoints)
    float halfW, sideW;
    int lanes;         // per direction
    int type;
    float length;
    bool grid;
    int axis;          // grid: 0 = along x, 1 = along z
    int district;
    float speed;       // m/s speed limit
};

enum ColFlags { COLF_DISABLED = 1, COLF_DRIVABLE = 2, COLF_TREE = 4, COLF_PROP = 8, COLF_BUILDING = 16, COLF_RAMP = 32, COLF_SOFT = 64 };
enum ColType { COL_BOX = 0, COL_CYL = 1 };
struct Collider {
    v3 c;
    v3 he;      // box: half extents; cyl: (radius, half height, 0)
    m3 R;       // box rotation (local -> world)
    v3 bmin, bmax;
    u8 type;
    u8 flags;
    u16 surface;
    int prop;
};

enum PropType {
    PROP_LAMP, PROP_TRAFFIC, PROP_HYDRANT, PROP_BENCH, PROP_BIN, PROP_UMBRELLA, PROP_LOUNGER,
    PROP_PALM_SMALL, PROP_BUSH, PROP_CONE, PROP_CAFE, PROP_SHELTER, PROP_BUSSIGN, PROP_TYPE_COUNT
};
// props drawn with their own vertex colours (no tint)
static inline bool prop_untinted(int t) {
    return t == PROP_LAMP || t == PROP_TRAFFIC || t == PROP_PALM_SMALL || t == PROP_BUSH || t == PROP_CONE ||
           t == PROP_CAFE || t == PROP_SHELTER || t == PROP_BUSSIGN;
}
struct Prop {
    int type;
    v3 p;
    float yaw;
    int collider;
    int instIndex;    // index within its chunked set (sorted), -1 if none
    int state;        // 0 standing, 1 falling, 2 fallen
    float fallT;
    v3 fallAxis;
    float tint;       // color variant seed
    u32 color;
};

enum TreeType { TREE_PALM, TREE_BROAD, TREE_PINE, TREE_BUSH, TREE_MANGROVE, TREE_TYPE_COUNT };

struct SpawnPoint { v3 p; float yaw; int kind; };  // vehicle spawn spots
enum SpawnKind {
    SPAWN_PARKED_CAR, SPAWN_HELIPAD, SPAWN_PLANE, SPAWN_JET, SPAWN_BOAT, SPAWN_SPORTS,
    SPAWN_POLICE, SPAWN_BEACH_CAR, SPAWN_HELI_AIRPORT
};

struct StaticInst {   // instance before chunk sorting
    Inst in;
    int chunk;
    int propIndex;
};
enum StaticSetId {
    SS_BOX, SS_PRISM, SS_CYL, SS_SPHERE, SS_WEDGE,
    SS_TREE0,                       // + TreeType
    SS_PROP0 = SS_TREE0 + TREE_TYPE_COUNT,   // + PropType
    SS_AWNING_A = SS_PROP0 + PROP_TYPE_COUNT,  // shop awnings (two stripe colours)
    SS_AWNING_B,
    SS_COUNT
};

struct Ramp { v3 p; float yaw; float len, width, height; };
// street-facing ground floor of a building (for awnings and cafe terraces)
struct ShopFront { v3 p; v3 out; float width; int district; bool hotel; };
// bus stop on a grid street: s along a->b, side of the street (+1 = right of a->b)
struct BusStop { int edge; float s; int side; int shelter; v3 p; };
struct Helipad { v3 p; };
struct Landmark { v3 p; const char* name; };

struct World {
    float* h;          // HM_V * HM_V heights
    float* sdf;        // land signed distance (negative on land)
    u8* mat;           // 4 per vertex: sand grass rock urban
    u8* extra;         // 4 per vertex: ao dry forest mud
    u8* district;      // HM_N * HM_N cells
    Array<RoadNode> nodes;
    Array<RoadEdge> edges;
    Array<v3> pts;     // road polyline points (y = road height)
    Array<float> ptDist;
    int gridNode[GRID_D][GRID_D];
    // road segment grid for queries
    Array<int> segCellStart;   // CG_N*CG_N + 1
    Array<int> segList;        // packed (edge<<12 | seg)
    // colliders
    Array<Collider> cols;
    Array<int> colCellStart;
    Array<int> colList;
    Array<int> stamp;
    int stampId;
    // static instances by set
    Array<StaticInst> staticInst[SS_COUNT];
    Array<Prop> props;
    Array<SpawnPoint> spawns;
    Array<Ramp> ramps;
    Array<Helipad> helipads;
    Array<v3> lampLights;      // positions of street lamp heads (for glow sprites)
    Array<v3> runwayLights;
    Array<v4> neonLights;      // xyz + packed color index
    Array<Landmark> landmarks;
    Array<v3> pedPoints;       // spawn points on sidewalks/beach
    Array<ShopFront> shopFronts;
    Array<BusStop> busStops;
    v3 lighthouseTop;
    v3 ferrisCenter;
    v3 radioTowerTop;
    v3 playerStart;
    float playerStartYaw;
    u8* mapRGBA;               // map 1024 x 1024 (natural colors)
    u8* radarRGBA;             // stylised radar for the HUD minimap
};
static World W;

static inline int hm_index(int i, int j) { return j * HM_V + i; }
static inline float hm_x(int i) { return -WORLD_HALF + i * HM_CELL; }
static inline float hm_z(int j) { return -WORLD_HALF + j * HM_CELL; }

static inline bool rect_contains(const RectF& r, float x, float z, float m = 0) {
    return x >= r.x0 - m && x <= r.x1 + m && z >= r.z0 - m && z <= r.z1 + m;
}
static inline float rect_sdf(const RectF& r, float x, float z) {
    float cx = (r.x0 + r.x1) * 0.5f, cz = (r.z0 + r.z1) * 0.5f;
    float hx = (r.x1 - r.x0) * 0.5f, hz = (r.z1 - r.z0) * 0.5f;
    float dx = fabsf(x - cx) - hx, dz = fabsf(z - cz) - hz;
    float ox = maxf(dx, 0), oz = maxf(dz, 0);
    return sqrtf(ox * ox + oz * oz) + minf(maxf(dx, dz), 0.0f);
}

static int urban_district(float x, float z) {
    for (int i = 0; i < ARRAY_COUNT(URBAN_RECTS); i++)
        if (rect_contains(URBAN_RECTS[i].r, x, z)) return URBAN_RECTS[i].d;
    return DIST_NONE;
}
static float urban_mask(float x, float z, float blend = 70.0f) {
    float d = 1e9f;
    for (int i = 0; i < ARRAY_COUNT(URBAN_RECTS); i++) d = minf(d, rect_sdf(URBAN_RECTS[i].r, x, z));
    return 1.0f - smoothstepf(0.0f, blend, d);
}
static float airport_mask(float x, float z) {
    return 1.0f - smoothstepf(0.0f, 90.0f, rect_sdf(AIRPORT_RECT, x, z));
}

// ---------------------------------------------------------------------
//  Island shape
// ---------------------------------------------------------------------
static float land_sdf_raw(float x, float z) {
    float cx = -50, cz = -20, a = 1505, b = 1420;
    float nx = (x - cx) / a, nz = (z - cz) / b;
    float f = powf(nx * nx * nx * nx + nz * nz * nz * nz, 0.25f);
    float d = (f - 1.0f) * 1480.0f;
    float urb = urban_mask(x, z, 250.0f);
    float eastStraight = smoothstepf(850, 1250, x) * smoothstepf(-1000, -760, z) * (1.0f - smoothstepf(1100, 1300, z));
    float nw = (1.0f - eastStraight) * (1.0f - urb * 0.8f);
    d += fbm2(x / 520.0f, z / 520.0f, 4, 101) * 300.0f * nw;
    d += fbm2(x / 140.0f, z / 140.0f, 3, 202) * 45.0f * nw;
    // gentle undulation of the long beach
    d += sinf(z / 230.0f) * 18.0f * eastStraight;
    // harbor bay
    float db = sqrtf(sqr(x - 900) + sqr(z + 1250)) - 255.0f;
    d = maxf(d, -db);
    // reclaimed airport land
    RectF ar = {AIRPORT_RECT.x0 - 50, AIRPORT_RECT.z0 - 20, AIRPORT_RECT.x1 + 20, AIRPORT_RECT.z1 + 55};
    d = minf(d, rect_sdf(ar, x, z));
    // islets
    d = minf(d, sqrtf(sqr(x - 1760) + sqr(z - 1460)) - 105.0f + fbm2(x / 60, z / 60, 2, 7) * 18.0f);
    d = minf(d, sqrtf(sqr(x + 250) + sqr(z + 1760)) - 165.0f + fbm2(x / 80, z / 80, 2, 9) * 30.0f);
    return d;
}

static float natural_height(float x, float z, float d) {
    float h;
    float eastMask = smoothstepf(950.0f, 1250.0f, x) * smoothstepf(-1050.0f, -800.0f, z) * (1.0f - smoothstepf(1000.0f, 1250.0f, z));
    if (d > 0) {
        float slope = lerpf(0.055f, 0.018f, eastMask);
        h = -(0.35f + d * slope);
        h -= smoothstepf(0, 400, d) * 6.0f;
        h = maxf(h, -38.0f);
        h += fbm2(x / 90.0f, z / 90.0f, 3, 303) * 1.6f * smoothstepf(0, 60, d);
    } else {
        float s = -d;
        h = 0.35f + 3.3f * smoothstepf(0.0f, 170.0f, s);
        // rolling hills in the countryside
        float hill = fbm2(x / 650.0f, z / 650.0f, 4, 404) * 0.5f + 0.5f;
        h += hill * hill * 34.0f * smoothstepf(60.0f, 380.0f, s);
        // mountain
        float dm = sqrtf(sqr(x - MOUNTAIN_CENTER.x) + sqr(z - MOUNTAIN_CENTER.z));
        float m = smoothstepf(760.0f, 0.0f, dm);
        h += 238.0f * powf(m, 1.6f);
        h += (ridged2(x / 210.0f, z / 210.0f, 5, 505) - 0.3f) * 115.0f * m * smoothstepf(60.0f, 260.0f, dm);
        h += fbm2(x / 90.0f, z / 90.0f, 4, 515) * 14.0f * m;
        // summit plateau
        float plateau = smoothstepf(70.0f, 35.0f, dm);
        h = lerpf(h, 241.0f, plateau);
        // swamp
        float ds = sqrtf(sqr(x - SWAMP_CENTER.x) + sqr(z - SWAMP_CENTER.z));
        float sw = smoothstepf(390.0f, 220.0f, ds);
        if (sw > 0) {
            float n = fbm2(x / 70.0f, z / 70.0f, 4, 606);
            float swH = 0.35f + n * 3.2f;
            h = lerpf(h, swH, sw);
        }
    }
    return h;
}

static float urban_base_height(float x, float z) {
    return 3.7f + fbm2(x / 900.0f, z / 900.0f, 3, 707) * 1.8f + (x - 400.0f) * -0.0004f;
}

// ---------------------------------------------------------------------
//  Heightmap sampling
// ---------------------------------------------------------------------
static float terrain_height(float x, float z) {
    float fx = (x + WORLD_HALF) / HM_CELL, fz = (z + WORLD_HALF) / HM_CELL;
    if (fx < 0 || fz < 0 || fx >= HM_N || fz >= HM_N) return -40.0f;
    int i = (int)fx, j = (int)fz;
    float tx = fx - i, tz = fz - j;
    const float* H = W.h;
    float h00 = H[hm_index(i, j)], h10 = H[hm_index(i + 1, j)];
    float h01 = H[hm_index(i, j + 1)], h11 = H[hm_index(i + 1, j + 1)];
    // match the triangulation used for rendering (diagonal 00-11)
    if (tx > tz) return h00 + (h10 - h00) * tx + (h11 - h10) * tz;
    return h00 + (h11 - h01) * tx + (h01 - h00) * tz;
}
static v3 terrain_normal(float x, float z) {
    float e = 2.0f;
    float hl = terrain_height(x - e, z), hr = terrain_height(x + e, z);
    float hd = terrain_height(x, z - e), hu = terrain_height(x, z + e);
    return norm(V3(hl - hr, 2 * e, hd - hu));
}
static float land_sdf_at(float x, float z) {
    float fx = (x + WORLD_HALF) / HM_CELL, fz = (z + WORLD_HALF) / HM_CELL;
    if (fx < 0 || fz < 0 || fx >= HM_N || fz >= HM_N) return 500.0f;
    int i = (int)fx, j = (int)fz;
    float tx = fx - i, tz = fz - j;
    const float* S = W.sdf;
    return lerpf(lerpf(S[hm_index(i, j)], S[hm_index(i + 1, j)], tx), lerpf(S[hm_index(i, j + 1)], S[hm_index(i + 1, j + 1)], tx), tz);
}
static int district_at(float x, float z) {
    int i = (int)((x + WORLD_HALF) / HM_CELL), j = (int)((z + WORLD_HALF) / HM_CELL);
    if (i < 0 || j < 0 || i >= HM_N || j >= HM_N) return DIST_WATER;
    return W.district[j * HM_N + i];
}

// ---------------------------------------------------------------------
//  Road graph construction
// ---------------------------------------------------------------------
static int road_add_node(v3 p, bool grid, int gi, int gj) {
    for (int i = 0; i < W.nodes.count; i++)
        if (dist_xz(W.nodes[i].p, p) < 2.0f) return i;
    RoadNode n;
    memset(&n, 0, sizeof(n));
    n.p = p;
    n.grid = grid;
    n.gi = gi;
    n.gj = gj;
    n.district = urban_district(p.x, p.z);
    W.nodes.push(n);
    return W.nodes.count - 1;
}

static int road_add_edge(int a, int b, const v3* pts, int np, int lanes, int type, float halfW, float sideW, bool grid, int axis) {
    RoadEdge e;
    memset(&e, 0, sizeof(e));
    e.a = a;
    e.b = b;
    e.p0 = W.pts.count;
    e.np = np;
    e.lanes = lanes;
    e.type = type;
    e.halfW = halfW;
    e.sideW = sideW;
    e.grid = grid;
    e.axis = axis;
    float L = 0;
    for (int i = 0; i < np; i++) {
        if (i > 0) L += dist_xz(pts[i], pts[i - 1]);
        W.pts.push(pts[i]);
        W.ptDist.push(L);
    }
    e.length = L;
    v3 mid = pts[np / 2];
    e.district = urban_district(mid.x, mid.z);
    e.speed = type == ROAD_RURAL ? 24.0f : (type == ROAD_AVENUE ? 17.0f : 13.0f);
    W.edges.push(e);
    int id = W.edges.count - 1;
    RoadNode& na = W.nodes[a];
    RoadNode& nb = W.nodes[b];
    if (na.nEdge < 8) na.edge[na.nEdge++] = id;
    if (nb.nEdge < 8) nb.edge[nb.nEdge++] = id;
    return id;
}

static float district_sidewalk(int d) {
    switch (d) {
        case DIST_DOWNTOWN: return 4.5f;
        case DIST_BEACH: return 4.0f;
        case DIST_MIDTOWN: return 3.6f;
        case DIST_SUBURB: return 2.6f;
        case DIST_INDUSTRIAL: return 2.2f;
        default: return 0.0f;
    }
}

// Catmull-Rom spline through control points, sampled every `step` meters
static void spline_sample(const v3* cp, int n, float step, Array<v3>* out) {
    out->clear();
    for (int i = 0; i < n - 1; i++) {
        v3 p0 = cp[i > 0 ? i - 1 : 0], p1 = cp[i], p2 = cp[i + 1], p3 = cp[i + 2 < n ? i + 2 : n - 1];
        float segLen = dist_xz(p1, p2);
        int k = maxi(1, (int)(segLen / step));
        for (int s = 0; s < k; s++) {
            float t = (float)s / k, t2 = t * t, t3 = t2 * t;
            v3 p = (p1 * 2.0f + (p2 - p0) * t + (p0 * 2.0f - p1 * 5.0f + p2 * 4.0f - p3) * t2 + (p1 * 3.0f - p0 - p2 * 3.0f + p3) * t3) * 0.5f;
            out->push(p);
        }
    }
    out->push(cp[n - 1]);
}

static void build_rural_road(const v3* cp, int ncp, int lanes, int type, float halfW, float minH) {
    Array<v3> pts;
    spline_sample(cp, ncp, 7.0f, &pts);
    int na = road_add_node(V3(cp[0].x, 0, cp[0].z), false, 0, 0);
    int nb = road_add_node(V3(cp[ncp - 1].x, 0, cp[ncp - 1].z), false, 0, 0);
    // height profile: terrain, smoothed, endpoints pinned to node heights
    int n = pts.count;
    Array<float> hs, hs2;
    hs.reserve(n);
    hs2.reserve(n);
    for (int i = 0; i < n; i++) hs.push(maxf(terrain_height(pts[i].x, pts[i].z), minH));
    for (int pass = 0; pass < 3; pass++) {
        hs2.clear();
        for (int i = 0; i < n; i++) {
            float s = 0, w = 0;
            for (int k = -6; k <= 6; k++) {
                int ii = clampi(i + k, 0, n - 1);
                float ww = 1.0f - fabsf((float)k) / 7.0f;
                s += hs[ii] * ww;
                w += ww;
            }
            hs2.push(s / w);
        }
        for (int i = 0; i < n; i++) hs[i] = maxf(hs2[i], minH);
    }
    bool fixedA = W.nodes[na].grid || W.nodes[na].nEdge > 0;
    bool fixedB = W.nodes[nb].grid || W.nodes[nb].nEdge > 0;
    float ha = fixedA ? W.nodes[na].p.y : hs[0];
    float hb = fixedB ? W.nodes[nb].p.y : hs[n - 1];
    for (int i = 0; i < n; i++) {
        float t = (float)i / (n - 1);
        float wa = smoothstepf(0.12f, 0.0f, t), wb = smoothstepf(0.88f, 1.0f, t);
        hs[i] = lerpf(lerpf(hs[i], ha, wa), hb, wb);
        pts[i].y = hs[i];
    }
    if (!fixedA) W.nodes[na].p.y = hs[0];
    if (!fixedB) W.nodes[nb].p.y = hs[n - 1];
    pts[0] = W.nodes[na].p;
    pts[n - 1] = W.nodes[nb].p;
    road_add_edge(na, nb, pts.data, n, lanes, type, halfW, 0.0f, false, 0);
    pts.free_mem();
    hs.free_mem();
    hs2.free_mem();
}

static void build_road_network() {
    for (int i = 0; i < GRID_D; i++)
        for (int j = 0; j < GRID_D; j++) W.gridNode[i][j] = -1;
    // grid nodes
    for (int gi = -GRID_R; gi <= GRID_R; gi++)
        for (int gj = -GRID_R; gj <= GRID_R; gj++) {
            float x = gi * GRID_S, z = gj * GRID_S;
            if (urban_district(x, z) == DIST_NONE) continue;
            if (land_sdf_at(x, z) > -28.0f) continue;
            // average terrain around the node
            float hsum = 0;
            int hc = 0;
            for (int a = -2; a <= 2; a++)
                for (int b = -2; b <= 2; b++) { hsum += terrain_height(x + a * 6.0f, z + b * 6.0f); hc++; }
            int id = road_add_node(V3(x, hsum / hc, z), true, gi, gj);
            W.gridNode[gi + GRID_R][gj + GRID_R] = id;
        }
    // grid edges
    for (int gi = -GRID_R; gi <= GRID_R; gi++)
        for (int gj = -GRID_R; gj <= GRID_R; gj++) {
            int a = W.gridNode[gi + GRID_R][gj + GRID_R];
            if (a < 0) continue;
            for (int axis = 0; axis < 2; axis++) {
                int ni = gi + (axis == 0 ? 1 : 0), nj = gj + (axis == 1 ? 1 : 0);
                if (ni > GRID_R || nj > GRID_R) continue;
                int b = W.gridNode[ni + GRID_R][nj + GRID_R];
                if (b < 0) continue;
                v3 pa = W.nodes[a].p, pb = W.nodes[b].p;
                v3 mid = (pa + pb) * 0.5f;
                int d = urban_district(mid.x, mid.z);
                if (d == DIST_NONE) continue;
                bool wet = false;
                for (int s = 1; s < 8; s++) {
                    v3 q = lerp(pa, pb, s / 8.0f);
                    if (land_sdf_at(q.x, q.z) > -18.0f) wet = true;
                }
                if (wet) continue;
                // lanes: avenues on some grid lines
                int line = axis == 0 ? gj : gi;
                int lanes = 1;
                int type = ROAD_STREET;
                int dA = urban_district(pa.x, pa.z), dB = urban_district(pb.x, pb.z);
                bool downtown = d == DIST_DOWNTOWN || dA == DIST_DOWNTOWN || dB == DIST_DOWNTOWN;
                if (downtown && (line % 2 == 0)) lanes = 2;
                if (d == DIST_MIDTOWN && (((line % 3) + 3) % 3 == 0)) lanes = 2;
                if (axis == 1 && gi == 10) lanes = 2;  // beach boulevard x = 1280
                if (axis == 0 && gj == 0 && d != DIST_SUBURB) lanes = 2;
                if (lanes == 2) type = ROAD_AVENUE;
                float halfW = lanes * 3.4f + 0.6f;
                if (d == DIST_INDUSTRIAL) halfW += 0.8f;
                float sideW = maxf(district_sidewalk(d), maxf(district_sidewalk(dA), district_sidewalk(dB)) * 0.0f + district_sidewalk(d));
                v3 pts[2] = {pa, pb};
                road_add_edge(a, b, pts, 2, lanes, type, halfW, sideW, true, axis);
            }
        }
    // remove isolated grid nodes (keep indices stable: just mark)
    // intersection patch sizes and traffic lights
    for (int i = 0; i < W.nodes.count; i++) {
        RoadNode& n = W.nodes[i];
        if (!n.grid) continue;
        n.hx = 0;
        n.hz = 0;
        int lanesMax = 0;
        for (int k = 0; k < n.nEdge; k++) {
            RoadEdge& e = W.edges[n.edge[k]];
            if (e.axis == 1) n.hx = maxf(n.hx, e.halfW);
            else n.hz = maxf(n.hz, e.halfW);
            lanesMax = maxi(lanesMax, e.lanes);
        }
        bool hasX = n.hz > 0, hasZ = n.hx > 0;
        if (!hasX) n.hz = n.hx;
        if (!hasZ) n.hx = n.hz;
        int d = n.district;
        n.light = n.nEdge >= 3 && hasX && hasZ && (d == DIST_DOWNTOWN || d == DIST_MIDTOWN || d == DIST_BEACH) && (lanesMax >= 2 || (hash2i(n.gi, n.gj) & 3) == 0);
        n.lightPhase = hash_float(hash2i(n.gi * 7, n.gj * 13)) * 26.0f;
    }

    // ---- rural roads ----
    {
        // mountain spiral to the summit of Monte Sol
        Array<v3> cp;
        cp.push(V3(-384, 0, -768));
        cp.push(V3(-392, 0, -860));
        float r0 = 600, r1 = 95, th0 = -0.12f, th1 = 2.62f * PI;
        int steps = 60;
        for (int i = 0; i <= steps; i++) {
            float t = (float)i / steps;
            float th = th0 + (th1 - th0) * t;
            float r = lerpf(r0, r1, t);
            cp.push(V3(MOUNTAIN_CENTER.x + cosf(th) * r, 0, MOUNTAIN_CENTER.z + sinf(th) * r));
        }
        cp.push(V3(MOUNTAIN_CENTER.x + 20, 0, MOUNTAIN_CENTER.z + 30));
        build_rural_road(cp.data, cp.count, 1, ROAD_RURAL, 4.2f, 2.0f);
        cp.free_mem();
    }
    {
        const v3 west[] = {{-896, 0, 0}, {-1060, 0, 40}, {-1250, 0, 130}, {-1390, 0, 290}, {-1420, 0, 470}, {-1340, 0, 610}, {-1160, 0, 700}, {-900, 0, 716}};
        build_rural_road(west, ARRAY_COUNT(west), 2, ROAD_RURAL, 7.6f, 1.6f);
        const v3 south[] = {{-900, 0, 716}, {-640, 0, 712}, {-380, 0, 690}, {-240, 0, 655}, {-128, 0, 640}};
        build_rural_road(south, ARRAY_COUNT(south), 2, ROAD_RURAL, 7.6f, 1.6f);
        const v3 apron[] = {{-900, 0, 716}, {-900, 0, 760}, {-900, 0, 800}};
        build_rural_road(apron, ARRAY_COUNT(apron), 1, ROAD_RURAL, 4.5f, 1.6f);
        const v3 north[] = {{0, 0, -896}, {-40, 0, -1040}, {-160, 0, -1180}, {-330, 0, -1260}, {-450, 0, -1290}};
        build_rural_road(north, ARRAY_COUNT(north), 1, ROAD_RURAL, 4.2f, 1.6f);
    }
    // airport runway + taxiway (not part of traffic network)
    {
        float y = 5.0f;
        v3 rw[2] = {V3(-1400, y, 955), V3(-220, y, 955)};
        int a = road_add_node(rw[0], false, 0, 0), b = road_add_node(rw[1], false, 0, 0);
        int e = road_add_edge(a, b, rw, 2, 1, ROAD_RUNWAY, 22.5f, 0.0f, false, 0);
        W.edges[e].speed = 0;
        v3 tw[2] = {V3(-1380, y, 880), V3(-260, y, 880)};
        a = road_add_node(tw[0], false, 0, 0);
        b = road_add_node(tw[1], false, 0, 0);
        e = road_add_edge(a, b, tw, 2, 1, ROAD_APRON, 9.0f, 0.0f, false, 0);
        W.edges[e].speed = 0;
        for (int k = 0; k < 3; k++) {
            float x = -1380 + k * 560.0f;
            v3 c[2] = {V3(x, y, 880), V3(x, y, 945)};
            a = road_add_node(c[0], false, 0, 0);
            b = road_add_node(c[1], false, 0, 0);
            e = road_add_edge(a, b, c, 2, 1, ROAD_APRON, 9.0f, 0.0f, false, 0);
            W.edges[e].speed = 0;
        }
        // apron in front of the terminal
        v3 ap[2] = {V3(-1000, y, 830), V3(-600, y, 830)};
        a = road_add_node(ap[0], false, 0, 0);
        b = road_add_node(ap[1], false, 0, 0);
        e = road_add_edge(a, b, ap, 2, 1, ROAD_APRON, 34.0f, 0.0f, false, 0);
        W.edges[e].speed = 0;
        v3 ap2[2] = {V3(-800, y, 860), V3(-800, y, 880)};
        a = road_add_node(ap2[0], false, 0, 0);
        b = road_add_node(ap2[1], false, 0, 0);
        e = road_add_edge(a, b, ap2, 2, 1, ROAD_APRON, 20.0f, 0.0f, false, 0);
        W.edges[e].speed = 0;
    }
}

// closest point on a segment in xz; returns t
static inline float seg_closest_t(v3 a, v3 b, float x, float z) {
    float dx = b.x - a.x, dz = b.z - a.z;
    float l2 = dx * dx + dz * dz;
    if (l2 < 1e-6f) return 0;
    return clampf(((x - a.x) * dx + (z - a.z) * dz) / l2, 0.0f, 1.0f);
}

static void carve_roads() {
    int NV = HM_V * HM_V;
    float* wBest = (float*)calloc(NV, sizeof(float));
    float* target = (float*)calloc(NV, sizeof(float));
    for (int ei = 0; ei < W.edges.count; ei++) {
        RoadEdge& e = W.edges[ei];
        float inner = e.halfW + e.sideW + 1.5f;
        float outer = inner + (e.grid ? 5.0f : 18.0f);
        for (int s = 0; s < e.np - 1; s++) {
            v3 a = W.pts[e.p0 + s], b = W.pts[e.p0 + s + 1];
            float x0 = minf(a.x, b.x) - outer, x1 = maxf(a.x, b.x) + outer;
            float z0 = minf(a.z, b.z) - outer, z1 = maxf(a.z, b.z) + outer;
            int i0 = clampi((int)((x0 + WORLD_HALF) / HM_CELL), 0, HM_N), i1 = clampi((int)((x1 + WORLD_HALF) / HM_CELL) + 1, 0, HM_N);
            int j0 = clampi((int)((z0 + WORLD_HALF) / HM_CELL), 0, HM_N), j1 = clampi((int)((z1 + WORLD_HALF) / HM_CELL) + 1, 0, HM_N);
            for (int j = j0; j <= j1; j++)
                for (int i = i0; i <= i1; i++) {
                    float x = hm_x(i), z = hm_z(j);
                    float t = seg_closest_t(a, b, x, z);
                    float px = a.x + (b.x - a.x) * t, pz = a.z + (b.z - a.z) * t;
                    float d = sqrtf(sqr(x - px) + sqr(z - pz));
                    if (d > outer) continue;
                    float w = d < inner ? 1.0f : smoothstepf(outer, inner, d);
                    float hr = a.y + (b.y - a.y) * t;
                    int k = hm_index(i, j);
                    if (w > wBest[k] + 1e-4f || (fabsf(w - wBest[k]) < 1e-4f && hr > target[k])) {
                        wBest[k] = w;
                        target[k] = hr;
                    }
                }
        }
    }
    // grid intersections: flat patches
    for (int ni = 0; ni < W.nodes.count; ni++) {
        RoadNode& n = W.nodes[ni];
        if (n.nEdge == 0) continue;
        float r = maxf(n.hx, n.hz) + 6.0f;
        int i0 = clampi((int)((n.p.x - r + WORLD_HALF) / HM_CELL), 0, HM_N), i1 = clampi((int)((n.p.x + r + WORLD_HALF) / HM_CELL) + 1, 0, HM_N);
        int j0 = clampi((int)((n.p.z - r + WORLD_HALF) / HM_CELL), 0, HM_N), j1 = clampi((int)((n.p.z + r + WORLD_HALF) / HM_CELL) + 1, 0, HM_N);
        for (int j = j0; j <= j1; j++)
            for (int i = i0; i <= i1; i++) {
                float d = sqrtf(sqr(hm_x(i) - n.p.x) + sqr(hm_z(j) - n.p.z));
                float w = smoothstepf(r, r - 5.0f, d);
                int k = hm_index(i, j);
                if (w >= wBest[k]) { wBest[k] = w; target[k] = n.p.y; }
            }
    }
    for (int k = 0; k < NV; k++)
        if (wBest[k] > 0) W.h[k] = lerpf(W.h[k], target[k], wBest[k]);
    free(wBest);
    free(target);
}

// ---------------------------------------------------------------------
//  Road queries
// ---------------------------------------------------------------------
static void build_road_grid() {
    Array<int>* cells = (Array<int>*)calloc(CG_N * CG_N, sizeof(Array<int>));
    for (int ei = 0; ei < W.edges.count; ei++) {
        RoadEdge& e = W.edges[ei];
        float r = e.halfW + e.sideW + 2.0f;
        for (int s = 0; s < e.np - 1; s++) {
            v3 a = W.pts[e.p0 + s], b = W.pts[e.p0 + s + 1];
            int c0 = clampi((int)((minf(a.x, b.x) - r + WORLD_HALF) / CG_SIZE), 0, CG_N - 1);
            int c1 = clampi((int)((maxf(a.x, b.x) + r + WORLD_HALF) / CG_SIZE), 0, CG_N - 1);
            int r0 = clampi((int)((minf(a.z, b.z) - r + WORLD_HALF) / CG_SIZE), 0, CG_N - 1);
            int r1 = clampi((int)((maxf(a.z, b.z) + r + WORLD_HALF) / CG_SIZE), 0, CG_N - 1);
            for (int rr = r0; rr <= r1; rr++)
                for (int cc = c0; cc <= c1; cc++) cells[rr * CG_N + cc].push((ei << 12) | s);
        }
    }
    W.segCellStart.clear();
    W.segList.clear();
    for (int c = 0; c < CG_N * CG_N; c++) {
        W.segCellStart.push(W.segList.count);
        for (int k = 0; k < cells[c].count; k++) W.segList.push(cells[c][k]);
        cells[c].free_mem();
    }
    W.segCellStart.push(W.segList.count);
    free(cells);
}

struct RoadHit {
    int edge;
    int seg;
    float t;        // param along segment
    float s;        // distance along edge
    float lateral;  // signed lateral offset (positive = right of a->b)
    float dist;     // abs lateral distance
    float height;   // road height at closest point
    v3 dir;         // edge direction at that point
};

static bool road_nearest(float x, float z, float maxDist, RoadHit* out) {
    int c = (int)((x + WORLD_HALF) / CG_SIZE), r = (int)((z + WORLD_HALF) / CG_SIZE);
    if (c < 0 || r < 0 || c >= CG_N || r >= CG_N) return false;
    int cell = r * CG_N + c;
    float best = maxDist;
    bool found = false;
    for (int k = W.segCellStart[cell]; k < W.segCellStart[cell + 1]; k++) {
        int packed = W.segList[k];
        int ei = packed >> 12, s = packed & 4095;
        const RoadEdge& e = W.edges[ei];
        v3 a = W.pts[e.p0 + s], b = W.pts[e.p0 + s + 1];
        float t = seg_closest_t(a, b, x, z);
        float px = a.x + (b.x - a.x) * t, pz = a.z + (b.z - a.z) * t;
        float d = sqrtf(sqr(x - px) + sqr(z - pz));
        if (d < best) {
            best = d;
            found = true;
            v3 dir = norm(V3(b.x - a.x, 0, b.z - a.z));
            v3 right = V3(-dir.z, 0, dir.x);
            out->edge = ei;
            out->seg = s;
            out->t = t;
            out->s = W.ptDist[e.p0 + s] + (W.ptDist[e.p0 + s + 1] - W.ptDist[e.p0 + s]) * t;
            out->lateral = (x - px) * right.x + (z - pz) * right.z;
            out->dist = d;
            out->height = a.y + (b.y - a.y) * t;
            out->dir = dir;
        }
    }
    return found;
}

// is this point on a raised sidewalk? returns the sidewalk top height
static bool sidewalk_at(float x, float z, float* topY) {
    int c = (int)((x + WORLD_HALF) / CG_SIZE), r = (int)((z + WORLD_HALF) / CG_SIZE);
    if (c < 0 || r < 0 || c >= CG_N || r >= CG_N) return false;
    int cell = r * CG_N + c;
    bool inCorridor = false, onAsphalt = false;
    float h = 0;
    for (int k = W.segCellStart[cell]; k < W.segCellStart[cell + 1]; k++) {
        int packed = W.segList[k];
        int ei = packed >> 12, s = packed & 4095;
        const RoadEdge& e = W.edges[ei];
        v3 a = W.pts[e.p0 + s], b = W.pts[e.p0 + s + 1];
        // extend grid edges to node centers (they already are)
        float t = seg_closest_t(a, b, x, z);
        float px = a.x + (b.x - a.x) * t, pz = a.z + (b.z - a.z) * t;
        float d = sqrtf(sqr(x - px) + sqr(z - pz));
        if (d < e.halfW) { onAsphalt = true; break; }
        if (e.sideW > 0 && d < e.halfW + e.sideW) { inCorridor = true; h = a.y + (b.y - a.y) * t; }
    }
    if (onAsphalt || !inCorridor) return false;
    // inside an intersection patch?
    *topY = h + 0.15f;
    return true;
}

// ---------------------------------------------------------------------
//  Colliders
// ---------------------------------------------------------------------
static int add_box_collider(v3 c, v3 he, quat q, int flags, int prop = -1) {
    Collider col;
    memset(&col, 0, sizeof(col));
    col.type = COL_BOX;
    col.c = c;
    col.he = he;
    col.R = m3_from_quat(q);
    col.flags = (u8)flags;
    col.prop = prop;
    v3 ext = V3(0, 0, 0);
    for (int i = 0; i < 3; i++) {
        ext.x += fabsf(col.R.m[0][i]) * (&he.x)[i];
        ext.y += fabsf(col.R.m[1][i]) * (&he.x)[i];
        ext.z += fabsf(col.R.m[2][i]) * (&he.x)[i];
    }
    col.bmin = c - ext;
    col.bmax = c + ext;
    W.cols.push(col);
    return W.cols.count - 1;
}
static int add_cyl_collider(v3 base, float r, float h, int flags, int prop = -1) {
    Collider col;
    memset(&col, 0, sizeof(col));
    col.type = COL_CYL;
    col.c = base + V3(0, h * 0.5f, 0);
    col.he = V3(r, h * 0.5f, 0);
    col.R = m3_identity();
    col.flags = (u8)flags;
    col.prop = prop;
    col.bmin = col.c - V3(r, h * 0.5f, r);
    col.bmax = col.c + V3(r, h * 0.5f, r);
    W.cols.push(col);
    return W.cols.count - 1;
}

static void build_collider_grid() {
    Array<int>* cells = (Array<int>*)calloc(CG_N * CG_N, sizeof(Array<int>));
    for (int i = 0; i < W.cols.count; i++) {
        Collider& c = W.cols[i];
        int c0 = clampi((int)((c.bmin.x + WORLD_HALF) / CG_SIZE), 0, CG_N - 1), c1 = clampi((int)((c.bmax.x + WORLD_HALF) / CG_SIZE), 0, CG_N - 1);
        int r0 = clampi((int)((c.bmin.z + WORLD_HALF) / CG_SIZE), 0, CG_N - 1), r1 = clampi((int)((c.bmax.z + WORLD_HALF) / CG_SIZE), 0, CG_N - 1);
        for (int r = r0; r <= r1; r++)
            for (int cc = c0; cc <= c1; cc++) cells[r * CG_N + cc].push(i);
    }
    W.colCellStart.clear();
    W.colList.clear();
    for (int c = 0; c < CG_N * CG_N; c++) {
        W.colCellStart.push(W.colList.count);
        for (int k = 0; k < cells[c].count; k++) W.colList.push(cells[c][k]);
        cells[c].free_mem();
    }
    W.colCellStart.push(W.colList.count);
    free(cells);
    W.stamp.clear();
    for (int i = 0; i < W.cols.count; i++) W.stamp.push(0);
    W.stampId = 0;
}

// gather colliders overlapping an AABB (xz cells), deduplicated
static int world_query(v3 mn, v3 mx, int* out, int maxOut) {
    W.stampId++;
    if (W.stampId == 0x7fffffff) {
        for (int i = 0; i < W.stamp.count; i++) W.stamp[i] = 0;
        W.stampId = 1;
    }
    int c0 = clampi((int)((mn.x + WORLD_HALF) / CG_SIZE), 0, CG_N - 1), c1 = clampi((int)((mx.x + WORLD_HALF) / CG_SIZE), 0, CG_N - 1);
    int r0 = clampi((int)((mn.z + WORLD_HALF) / CG_SIZE), 0, CG_N - 1), r1 = clampi((int)((mx.z + WORLD_HALF) / CG_SIZE), 0, CG_N - 1);
    int n = 0;
    for (int r = r0; r <= r1; r++)
        for (int c = c0; c <= c1; c++) {
            int cell = r * CG_N + c;
            for (int k = W.colCellStart[cell]; k < W.colCellStart[cell + 1]; k++) {
                int id = W.colList[k];
                if (W.stamp[id] == W.stampId) continue;
                W.stamp[id] = W.stampId;
                const Collider& col = W.cols[id];
                if (col.flags & COLF_DISABLED) continue;
                if (col.bmax.x < mn.x || col.bmin.x > mx.x || col.bmax.y < mn.y || col.bmin.y > mx.y || col.bmax.z < mn.z || col.bmin.z > mx.z) continue;
                if (n < maxOut) out[n++] = id;
            }
        }
    return n;
}

// sphere vs collider: returns penetration depth and contact normal (pointing out of collider)
static bool collide_sphere(const Collider& c, v3 p, float r, v3* nOut, float* depth) {
    if (c.type == COL_CYL) {
        float dy = p.y - c.c.y;
        if (fabsf(dy) > c.he.y + r) return false;
        float dx = p.x - c.c.x, dz = p.z - c.c.z;
        float dxz = sqrtf(dx * dx + dz * dz);
        float pen = c.he.x + r - dxz;
        if (pen <= 0) return false;
        // top cap?
        float penTop = c.he.y + r - dy;
        if (dy > c.he.y - 0.2f && penTop < pen) {
            *nOut = V3(0, 1, 0);
            *depth = penTop;
            return true;
        }
        *nOut = dxz > 1e-4f ? V3(dx / dxz, 0, dz / dxz) : V3(1, 0, 0);
        *depth = pen;
        return true;
    }
    v3 lp = m3_mul_t(c.R, p - c.c);
    v3 q = vclamp(lp, -c.he, c.he);
    v3 d = lp - q;
    float d2 = len2(d);
    if (d2 > r * r) return false;
    if (d2 > 1e-10f) {
        float dl = sqrtf(d2);
        *nOut = m3_mul(c.R, d / dl);
        *depth = r - dl;
        return true;
    }
    // center inside: push out along the axis of least penetration
    v3 pen = V3(c.he.x - fabsf(lp.x), c.he.y - fabsf(lp.y), c.he.z - fabsf(lp.z));
    v3 n;
    float dd;
    if (pen.x < pen.y && pen.x < pen.z) { n = V3(signf(lp.x), 0, 0); dd = pen.x; }
    else if (pen.y < pen.z) { n = V3(0, signf(lp.y), 0); dd = pen.y; }
    else { n = V3(0, 0, signf(lp.z)); dd = pen.z; }
    *nOut = m3_mul(c.R, n);
    *depth = dd + r;
    return true;
}

// ray vs collider (slab test in local space). returns t and normal
static bool ray_collider(const Collider& c, v3 o, v3 d, float maxT, float* tOut, v3* nOut) {
    if (c.type == COL_CYL) {
        // infinite cylinder in xz, clipped by y
        float ox = o.x - c.c.x, oz = o.z - c.c.z;
        float a = d.x * d.x + d.z * d.z;
        float tBest = maxT;
        bool hit = false;
        if (a > 1e-8f) {
            float b = ox * d.x + oz * d.z;
            float cc = ox * ox + oz * oz - c.he.x * c.he.x;
            float disc = b * b - a * cc;
            if (disc >= 0) {
                float t = (-b - sqrtf(disc)) / a;
                if (t >= 0 && t < tBest) {
                    float y = o.y + d.y * t;
                    if (fabsf(y - c.c.y) <= c.he.y) {
                        tBest = t;
                        *nOut = norm(V3(ox + d.x * t, 0, oz + d.z * t));
                        hit = true;
                    }
                }
            }
        }
        // top cap
        if (fabsf(d.y) > 1e-6f) {
            float t = (c.c.y + c.he.y - o.y) / d.y;
            if (t >= 0 && t < tBest) {
                float x = ox + d.x * t, z = oz + d.z * t;
                if (x * x + z * z <= c.he.x * c.he.x) {
                    tBest = t;
                    *nOut = V3(0, 1, 0);
                    hit = true;
                }
            }
        }
        if (hit) *tOut = tBest;
        return hit;
    }
    v3 lo = m3_mul_t(c.R, o - c.c), ld = m3_mul_t(c.R, d);
    float tmin = 0, tmax = maxT;
    int axis = -1;
    float sgn = 0;
    for (int i = 0; i < 3; i++) {
        float oi = (&lo.x)[i], di = (&ld.x)[i], h = (&c.he.x)[i];
        if (fabsf(di) < 1e-8f) {
            if (oi < -h || oi > h) return false;
            continue;
        }
        float inv = 1.0f / di;
        float t1 = (-h - oi) * inv, t2 = (h - oi) * inv;
        float s = -1;
        if (t1 > t2) { float tmp = t1; t1 = t2; t2 = tmp; s = 1; }
        if (t1 > tmin) { tmin = t1; axis = i; sgn = s; }
        if (t2 < tmax) tmax = t2;
        if (tmin > tmax) return false;
    }
    if (axis < 0) return false;  // origin inside
    v3 ln = V3(0, 0, 0);
    (&ln.x)[axis] = sgn;
    *tOut = tmin;
    *nOut = m3_mul(c.R, ln);
    return true;
}

struct RayHit {
    float t;
    v3 p;
    v3 n;
    int collider;   // -1 = terrain
};

static bool terrain_raycast(v3 o, v3 d, float maxT, float* tOut) {
    float t = 0;
    float prevT = 0;
    float prevH = o.y - terrain_height(o.x, o.z);
    if (prevH < 0) { *tOut = 0; return true; }
    while (t < maxT) {
        float step = clampf(prevH * 0.6f, 0.5f, 25.0f);
        t = minf(t + step, maxT);
        v3 p = o + d * t;
        float hh = p.y - terrain_height(p.x, p.z);
        if (hh < 0) {
            // bisection
            float a = prevT, b = t;
            for (int i = 0; i < 10; i++) {
                float m = (a + b) * 0.5f;
                v3 q = o + d * m;
                if (q.y - terrain_height(q.x, q.z) < 0) b = m; else a = m;
            }
            *tOut = b;
            return true;
        }
        prevT = t;
        prevH = hh;
        if (t >= maxT) break;
    }
    return false;
}

// raycast against terrain and static colliders. mask: flags that must NOT be set to count (e.g. skip props)
static bool world_raycast(v3 o, v3 d, float maxT, RayHit* hit, int skipFlags = 0) {
    bool any = false;
    float best = maxT;
    float tt;
    if (terrain_raycast(o, d, maxT, &tt)) {
        best = tt;
        any = true;
        hit->t = tt;
        hit->p = o + d * tt;
        hit->n = terrain_normal(hit->p.x, hit->p.z);
        hit->collider = -1;
    }
    // walk collider cells along the ray (sample segments)
    v3 e = o + d * best;
    float segLen = CG_SIZE;
    int nseg = (int)(best / segLen) + 1;
    static int ids[512];
    for (int s = 0; s < nseg; s++) {
        v3 a = o + d * (s * segLen), b = o + d * minf((s + 1) * segLen, best);
        int n = world_query(vmin(a, b) - V3(1, 1, 1), vmax(a, b) + V3(1, 1, 1), ids, 512);
        for (int k = 0; k < n; k++) {
            const Collider& c = W.cols[ids[k]];
            if (c.flags & skipFlags) continue;
            v3 nn;
            if (ray_collider(c, o, d, best, &tt, &nn) && tt < best) {
                best = tt;
                any = true;
                hit->t = tt;
                hit->p = o + d * tt;
                hit->n = nn;
                hit->collider = ids[k];
            }
        }
        if (any && hit->t < (s + 1) * segLen) break;
    }
    (void)e;
    return any;
}

// highest walkable/drivable surface under point p (within maxDrop below and up to stepUp above)
static float world_ground(v3 p, float stepUp, int* colliderOut = 0, v3* normalOut = 0) {
    float h = terrain_height(p.x, p.z);
    float sw;
    if (sidewalk_at(p.x, p.z, &sw) && sw > h) h = sw;
    if (colliderOut) *colliderOut = -1;
    if (normalOut) *normalOut = terrain_normal(p.x, p.z);
    static int ids[128];
    int n = world_query(p - V3(0.3f, 400.0f, 0.3f), p + V3(0.3f, stepUp, 0.3f), ids, 128);
    for (int k = 0; k < n; k++) {
        const Collider& c = W.cols[ids[k]];
        if (!(c.flags & COLF_DRIVABLE)) continue;
        float t;
        v3 nn;
        v3 o = V3(p.x, p.y + stepUp, p.z);
        if (ray_collider(c, o, V3(0, -1, 0), 400.0f, &t, &nn)) {
            float y = o.y - t;
            if (y > h && nn.y > 0.3f) {
                h = y;
                if (colliderOut) *colliderOut = ids[k];
                if (normalOut) *normalOut = nn;
            }
        }
    }
    return h;
}

// ---------------------------------------------------------------------
//  Static instances / props helpers
// ---------------------------------------------------------------------
static inline int chunk_of(float x, float z) {
    int cx = clampi((int)((x + WORLD_HALF) / CH_SIZE), 0, CH_N - 1);
    int cz = clampi((int)((z + WORLD_HALF) / CH_SIZE), 0, CH_N - 1);
    return cz * CH_N + cx;
}
static void add_static(int set, v3 p, quat q, v3 s, u32 color, int mat, int style = 0, float seed = 0, float extra = 0, int propIndex = -1) {
    StaticInst si;
    v3 c = hex3(color);
    // hex3 expects 0xRRGGBB; color passed as 0xRRGGBB
    si.in = inst_make(p, q, s, V4(c, 1.0f), V4((float)mat, (float)style, seed, extra));
    si.chunk = chunk_of(p.x, p.z);
    si.propIndex = propIndex;
    W.staticInst[set].push(si);
}
// building box: base center p (y = ground), size
static void add_building_box(v3 p, v3 size, u32 color, int style, float seed, bool collide = true) {
    add_static(SS_BOX, p, qidentity(), size, color, MAT_FACADE, style, seed);
    if (collide) add_box_collider(p + V3(0, size.y * 0.5f, 0), size * 0.5f, qidentity(), COLF_BUILDING | COLF_DRIVABLE);
}
static void add_plain_box(v3 p, v3 size, u32 color, int mat, bool collide, float yaw = 0, int flags = COLF_DRIVABLE) {
    quat q = qyaw(yaw);
    add_static(SS_BOX, p, q, size, color, mat, 0, 0);
    if (collide) add_box_collider(p + V3(0, size.y * 0.5f, 0), size * 0.5f, q, flags);
}

static int add_prop(int type, v3 p, float yaw, u32 color) {
    Prop pr;
    memset(&pr, 0, sizeof(pr));
    pr.type = type;
    pr.p = p;
    pr.yaw = yaw;
    pr.color = color;
    pr.instIndex = -1;
    int idx = W.props.count;
    float r = 0.15f, h = 3.0f;
    switch (type) {
        case PROP_LAMP: r = 0.16f; h = 7.5f; break;
        case PROP_TRAFFIC: r = 0.18f; h = 5.5f; break;
        case PROP_HYDRANT: r = 0.22f; h = 0.8f; break;
        case PROP_BENCH: r = 0.6f; h = 0.9f; break;
        case PROP_BIN: r = 0.3f; h = 1.0f; break;
        case PROP_UMBRELLA: r = 0.12f; h = 2.4f; break;
        case PROP_LOUNGER: r = 0.6f; h = 0.5f; break;
        case PROP_PALM_SMALL: r = 0.2f; h = 4.0f; break;
        case PROP_BUSH: r = 0.0f; h = 0.0f; break;
        case PROP_CONE: r = 0.2f; h = 0.7f; break;
        case PROP_CAFE: r = 0.42f; h = 0.8f; break;
        case PROP_SHELTER: r = 0.0f; h = 0.0f; break;
        case PROP_BUSSIGN: r = 0.1f; h = 2.8f; break;
    }
    pr.collider = r > 0 ? add_cyl_collider(p, r, h, COLF_PROP, idx) : -1;
    if (type == PROP_SHELTER) {
        // solid glass walls (not knocked over): back and both sides
        quat q = qyaw(yaw);
        add_box_collider(p + qrot(q, V3(0, 1.3f, 0.62f)), V3(1.85f, 1.1f, 0.06f), q, 0);
        add_box_collider(p + qrot(q, V3(-1.8f, 1.3f, 0.04f)), V3(0.06f, 1.1f, 0.6f), q, 0);
        add_box_collider(p + qrot(q, V3(1.8f, 1.3f, 0.04f)), V3(0.08f, 1.1f, 0.6f), q, 0);
    }
    W.props.push(pr);
    v3 c = hex3(color);
    if (prop_untinted(type)) c = V3(1, 1, 1);
    StaticInst si;
    si.in = inst_make(p, qyaw(yaw), V3(1, 1, 1), V4(c, 1), V4(0, 0, hash_float(hash_u32((u32)idx)), 0));
    si.chunk = chunk_of(p.x, p.z);
    si.propIndex = idx;
    W.staticInst[SS_PROP0 + type].push(si);
    return idx;
}

static void add_tree(int type, v3 p, float scale, float yaw, u32 color) {
    StaticInst si;
    v3 c = hex3(color);
    float sy = scale * (0.85f + 0.3f * hash_float(hash2i((int)(p.x * 10), (int)(p.z * 10))));
    si.in = inst_make(p, qyaw(yaw), V3(scale, sy, scale), V4(c, 1), V4(0, 0, hash_float(hash2i((int)p.x, (int)p.z)), 0));
    si.chunk = chunk_of(p.x, p.z);
    si.propIndex = -1;
    W.staticInst[SS_TREE0 + type].push(si);
    if (type == TREE_PALM) add_cyl_collider(p, 0.28f * scale, 8.0f * sy, COLF_TREE);
    else if (type == TREE_BROAD || type == TREE_MANGROVE) add_cyl_collider(p, 0.4f * scale, 5.0f * sy, COLF_TREE);
    else if (type == TREE_PINE) add_cyl_collider(p, 0.35f * scale, 6.0f * sy, COLF_TREE);
}

static const u32 PASTELS[] = {0xF4A6B8, 0x9FE3C9, 0xFFC99A, 0x9CD3F0, 0xF7E58F, 0xF2F0EA, 0xC9B6EA, 0xF7C6D9, 0xB5EAD7, 0xFFDAC1};
static const u32 OFFICE_COLS[] = {0xD8C9A8, 0xA9A9A9, 0xEFE6CF, 0xC2B59B, 0x8E8E8E, 0xB9CFD8, 0xE0D7C6};
static const u32 GLASS_COLS[] = {0x5AA9B8, 0x6C8EBF, 0x7FB59A, 0xA0B4C8, 0x4F7F9F, 0x89C4C9};
static const u32 BRICK_COLS[] = {0x9C5B44, 0xB86F52, 0xD8C9A8, 0xE0A387, 0xEFE6CF, 0xB9CFD8, 0xC7B9A0};
static const u32 HOUSE_COLS[] = {0xF2F0EA, 0xF6E7C8, 0xE8D3B9, 0xF4C7B8, 0xCFE3E0, 0xF7E58F, 0xE5E5E5, 0xD4E6B5};
static const u32 ROOF_COLS[] = {0xB5523B, 0x8A4B3A, 0x6E6E6E, 0xA0613F, 0x4F5B66, 0xC27045};
static const u32 CONTAINER_COLS[] = {0xB03A2E, 0x2E5EAA, 0x2F8F4F, 0xE07B24, 0xD9B51E, 0x7A7A7A, 0x1F6F7F, 0x8E3B8E};
static const u32 NEON_COLS[] = {0xFF2E88, 0x22E5FF, 0xB04DFF, 0xFFDD33, 0x3DFF7A};

static float block_height(float x, float z) {
    // bilinear interpolation of surrounding grid node heights
    float gx = x / GRID_S, gz = z / GRID_S;
    int i0 = (int)floorf(gx), j0 = (int)floorf(gz);
    float tx = gx - i0, tz = gz - j0;
    float hs[4];
    int ok = 0;
    float fallback = terrain_height(x, z);
    for (int k = 0; k < 4; k++) {
        int i = i0 + (k & 1), j = j0 + (k >> 1);
        if (i < -GRID_R || i > GRID_R || j < -GRID_R || j > GRID_R) { hs[k] = fallback; continue; }
        int n = W.gridNode[i + GRID_R][j + GRID_R];
        if (n >= 0 && W.nodes[n].nEdge > 0) { hs[k] = W.nodes[n].p.y; ok++; }
        else hs[k] = fallback;
    }
    if (ok == 0) return fallback;
    return lerpf(lerpf(hs[0], hs[1], tx), lerpf(hs[2], hs[3], tx), tz);
}

// grid edge lookup: axis 0 = edge from (gi,gj) to (gi+1,gj)
static int grid_edge(int gi, int gj, int axis) {
    if (gi < -GRID_R || gi > GRID_R || gj < -GRID_R || gj > GRID_R) return -1;
    int a = W.gridNode[gi + GRID_R][gj + GRID_R];
    if (a < 0) return -1;
    const RoadNode& n = W.nodes[a];
    for (int k = 0; k < n.nEdge; k++) {
        const RoadEdge& e = W.edges[n.edge[k]];
        if (!e.grid || e.axis != axis) continue;
        int other = e.a == a ? e.b : e.a;
        const RoadNode& o = W.nodes[other];
        if (axis == 0 && o.gi == gi + 1 && o.gj == gj) return n.edge[k];
        if (axis == 1 && o.gj == gj + 1 && o.gi == gi) return n.edge[k];
    }
    return -1;
}

static bool footprint_on_land(float x0, float z0, float x1, float z1, float margin) {
    for (int k = 0; k < 9; k++) {
        float x = lerpf(x0, x1, (k % 3) * 0.5f), z = lerpf(z0, z1, (k / 3) * 0.5f);
        if (land_sdf_at(x, z) > -margin) return false;
    }
    return true;
}

// flatten terrain under a rectangle to height y (with soft border)
static void flatten_rect(float x0, float z0, float x1, float z1, float y, float border) {
    int i0 = clampi((int)((x0 - border + WORLD_HALF) / HM_CELL), 0, HM_N), i1 = clampi((int)((x1 + border + WORLD_HALF) / HM_CELL) + 1, 0, HM_N);
    int j0 = clampi((int)((z0 - border + WORLD_HALF) / HM_CELL), 0, HM_N), j1 = clampi((int)((z1 + border + WORLD_HALF) / HM_CELL) + 1, 0, HM_N);
    RectF r = {x0, z0, x1, z1};
    for (int j = j0; j <= j1; j++)
        for (int i = i0; i <= i1; i++) {
            float d = rect_sdf(r, hm_x(i), hm_z(j));
            float w = border > 0 ? smoothstepf(border, 0.0f, d) : (d <= 0 ? 1.0f : 0.0f);
            int k = hm_index(i, j);
            W.h[k] = lerpf(W.h[k], y, w);
        }
}

static void add_ac_units(Rng* rng, float x0, float z0, float x1, float z1, float y) {
    int n = rng_int(rng, 4);
    for (int i = 0; i < n; i++) {
        float w = rng_range(rng, 1.5f, 3.5f), d = rng_range(rng, 1.5f, 3.0f), h = rng_range(rng, 1.0f, 2.2f);
        float x = rng_range(rng, x0 + w, x1 - w), z = rng_range(rng, z0 + d, z1 - d);
        if (x1 - x0 < 2 * w + 1 || z1 - z0 < 2 * d + 1) continue;
        add_plain_box(V3(x, y, z), V3(w, h, d), 0x9A9EA3, MAT_METAL, false);
    }
    if (rng_chance(rng, 0.35f) && x1 - x0 > 8 && z1 - z0 > 8) {
        float x = rng_range(rng, x0 + 3, x1 - 3), z = rng_range(rng, z0 + 3, z1 - 3);
        add_static(SS_CYL, V3(x, y, z), qidentity(), V3(1.8f, 3.2f, 1.8f), 0x8B6B4A, MAT_WOOD);
        add_static(SS_PRISM, V3(x, y + 3.2f, z), qidentity(), V3(3.6f, 1.2f, 3.6f), 0x5A4A3A, MAT_WOOD);
    }
}

static void add_neon_strip(v3 a, v3 b, float thick, u32 color) {
    v3 mid = (a + b) * 0.5f;
    v3 d = b - a;
    float L = len(d);
    if (L < 0.1f) return;
    float yaw = atan2f(-d.x, -d.z);
    bool vertical = fabsf(d.y) > 0.9f * L;
    v3 size = vertical ? V3(thick, L, thick) : V3(thick, thick, L);
    v3 base = vertical ? V3(mid.x, minf(a.y, b.y), mid.z) : V3(mid.x, mid.y - thick * 0.5f, mid.z);
    add_static(SS_BOX, base, vertical ? qidentity() : qyaw(yaw), size, color, MAT_NEON, 0, hash_float(hash2i((int)a.x, (int)a.z)));
    W.neonLights.push(V4(mid.x, mid.y, mid.z, (float)color));
}

// ---------------------------------------------------------------------
//  District generators
// ---------------------------------------------------------------------
static void gen_tower(Rng* rng, float x0, float z0, float x1, float z1, float y, float H, bool glass) {
    float sx = x1 - x0, sz = z1 - z0;
    float cx = (x0 + x1) * 0.5f, cz = (z0 + z1) * 0.5f;
    u32 col = glass ? GLASS_COLS[rng_int(rng, ARRAY_COUNT(GLASS_COLS))] : OFFICE_COLS[rng_int(rng, ARRAY_COUNT(OFFICE_COLS))];
    int style = glass ? 1 : 0;
    float seed = rng_f(rng);
    if (H > 85 && rng_chance(rng, 0.75f)) {
        float h1 = H * rng_range(rng, 0.5f, 0.7f), h2 = H * rng_range(rng, 0.8f, 0.9f);
        float f2 = rng_range(rng, 0.65f, 0.85f), f3 = f2 * rng_range(rng, 0.6f, 0.85f);
        add_building_box(V3(cx, y, cz), V3(sx, h1, sz), col, style, seed);
        add_building_box(V3(cx, y + h1, cz), V3(sx * f2, h2 - h1, sz * f2), col, style, seed + 0.1f);
        add_building_box(V3(cx, y + h2, cz), V3(sx * f3, H - h2, sz * f3), col, style, seed + 0.2f);
        float top = y + H;
        if (rng_chance(rng, 0.5f)) {
            float sh = rng_range(rng, 10, 35);
            add_static(SS_CYL, V3(cx, top, cz), qidentity(), V3(0.5f, sh, 0.5f), 0xC0C0C0, MAT_METAL);
            add_static(SS_SPHERE, V3(cx, top + sh, cz), qidentity(), V3(0.5f, 0.5f, 0.5f), 0xFF2020, MAT_EMISSIVE, 0, 0, 2.0f);
        } else if (sx * f3 > 18 && sz * f3 > 18) {
            // helipad
            float hs = minf(sx * f3, sz * f3) * 0.8f;
            add_plain_box(V3(cx, top, cz), V3(hs, 0.25f, hs), 0x3A3D42, MAT_CONCRETE, false);
            add_static(SS_CYL, V3(cx, top + 0.25f, cz), qidentity(), V3(hs * 0.38f, 0.04f, hs * 0.38f), 0xE8C020, MAT_PLAIN);
            add_static(SS_CYL, V3(cx, top + 0.27f, cz), qidentity(), V3(hs * 0.33f, 0.04f, hs * 0.33f), 0x3A3D42, MAT_CONCRETE);
            add_plain_box(V3(cx - hs * 0.12f, top + 0.3f, cz), V3(hs * 0.05f, 0.02f, hs * 0.3f), 0xF0F0F0, MAT_PLAIN, false);
            add_plain_box(V3(cx + hs * 0.12f, top + 0.3f, cz), V3(hs * 0.05f, 0.02f, hs * 0.3f), 0xF0F0F0, MAT_PLAIN, false);
            add_plain_box(V3(cx, top + 0.3f, cz), V3(hs * 0.24f, 0.02f, hs * 0.05f), 0xF0F0F0, MAT_PLAIN, false);
            for (int k = 0; k < 4; k++) {
                float a = k * PI * 0.5f + PI * 0.25f;
                add_static(SS_SPHERE, V3(cx + cosf(a) * hs * 0.45f, top + 0.4f, cz + sinf(a) * hs * 0.45f), qidentity(), V3(0.25f, 0.25f, 0.25f), 0x30FF60, MAT_LIGHT);
            }
            Helipad hp;
            hp.p = V3(cx, top + 0.25f, cz);
            W.helipads.push(hp);
        } else {
            add_ac_units(rng, cx - sx * f3 * 0.5f, cz - sz * f3 * 0.5f, cx + sx * f3 * 0.5f, cz + sz * f3 * 0.5f, top);
        }
    } else {
        add_building_box(V3(cx, y, cz), V3(sx, H, sz), col, style, seed);
        add_ac_units(rng, x0, z0, x1, z1, y + H);
    }
}

static void gen_park(Rng* rng, float x0, float z0, float x1, float z1, float y) {
    // paths cross
    float cx = (x0 + x1) * 0.5f, cz = (z0 + z1) * 0.5f;
    add_plain_box(V3(cx, y - 0.1f, cz), V3(x1 - x0, 0.14f, 3.5f), 0xC9B99A, MAT_CONCRETE, false);
    add_plain_box(V3(cx, y - 0.1f, cz), V3(3.5f, 0.14f, z1 - z0), 0xC9B99A, MAT_CONCRETE, false);
    // fountain
    add_static(SS_CYL, V3(cx, y, cz), qidentity(), V3(5.0f, 0.7f, 5.0f), 0xD8D2C4, MAT_CONCRETE);
    add_static(SS_CYL, V3(cx, y + 0.1f, cz), qidentity(), V3(4.5f, 0.62f, 4.5f), 0x3080A0, MAT_POOL);
    add_static(SS_CYL, V3(cx, y, cz), qidentity(), V3(0.6f, 2.5f, 0.6f), 0xD8D2C4, MAT_CONCRETE);
    add_cyl_collider(V3(cx, y, cz), 5.0f, 0.7f, COLF_DRIVABLE);
    int n = 10 + rng_int(rng, 12);
    for (int i = 0; i < n; i++) {
        float x = rng_range(rng, x0 + 3, x1 - 3), z = rng_range(rng, z0 + 3, z1 - 3);
        if (fabsf(x - cx) < 4 || fabsf(z - cz) < 4) continue;
        if (rng_chance(rng, 0.4f)) add_tree(TREE_PALM, V3(x, y, z), rng_range(rng, 0.8f, 1.2f), rng_range(rng, 0, TAU), 0xFFFFFF);
        else add_tree(TREE_BROAD, V3(x, y, z), rng_range(rng, 0.8f, 1.3f), rng_range(rng, 0, TAU), 0xFFFFFF);
    }
    for (int i = 0; i < 4; i++) {
        float a = i * PI * 0.5f;
        add_prop(PROP_BENCH, V3(cx + cosf(a) * 9.0f, y, cz + sinf(a) * 9.0f), a + PI * 0.5f, 0x6B4A2F);
    }
    W.pedPoints.push(V3(cx + 6, y, cz + 6));
    W.pedPoints.push(V3(cx - 6, y, cz - 6));
}

static void gen_downtown_block(Rng* rng, float x0, float z0, float x1, float z1, float y) {
    float d = dist_xz(V3((x0 + x1) * 0.5f, 0, (z0 + z1) * 0.5f), DOWNTOWN_CENTER);
    float f = expf(-sqr(d / 430.0f));
    if (rng_chance(rng, 0.09f)) { gen_park(rng, x0, z0, x1, z1, y); return; }
    float r = rng_f(rng);
    float gap = 6.0f;
    float w = x1 - x0, dz = z1 - z0;
    struct L { float x0, z0, x1, z1; } lots[4];
    int nl = 0;
    if (r < 0.32f) { lots[nl++] = {x0, z0, x1, z1}; }
    else if (r < 0.68f) {
        if (w > dz) { float m = (x0 + x1) * 0.5f; lots[nl++] = {x0, z0, m - gap * 0.5f, z1}; lots[nl++] = {m + gap * 0.5f, z0, x1, z1}; }
        else { float m = (z0 + z1) * 0.5f; lots[nl++] = {x0, z0, x1, m - gap * 0.5f}; lots[nl++] = {x0, m + gap * 0.5f, x1, z1}; }
    } else {
        float mx = (x0 + x1) * 0.5f, mz = (z0 + z1) * 0.5f;
        lots[nl++] = {x0, z0, mx - gap * 0.5f, mz - gap * 0.5f};
        lots[nl++] = {mx + gap * 0.5f, z0, x1, mz - gap * 0.5f};
        lots[nl++] = {x0, mz + gap * 0.5f, mx - gap * 0.5f, z1};
        lots[nl++] = {mx + gap * 0.5f, mz + gap * 0.5f, x1, z1};
    }
    for (int i = 0; i < nl; i++) {
        float m = rng_range(rng, 1.0f, 5.0f);
        float lx0 = lots[i].x0 + m, lz0 = lots[i].z0 + m, lx1 = lots[i].x1 - m, lz1 = lots[i].z1 - m;
        float H = 26.0f + 205.0f * f * rng_range(rng, 0.45f, 1.15f) + rng_range(rng, 0, 25);
        if (nl == 4) H *= 0.75f;
        gen_tower(rng, lx0, lz0, lx1, lz1, y, H, rng_chance(rng, 0.5f));
        W.pedPoints.push(V3(lots[i].x0 - 1, y, lots[i].z0 - 1));
    }
}

static void gen_midtown_block(Rng* rng, float x0, float z0, float x1, float z1, float y) {
    if (rng_chance(rng, 0.08f)) { gen_park(rng, x0, z0, x1, z1, y); return; }
    // perimeter buildings along all four sides
    for (int side = 0; side < 4; side++) {
        bool alongX = side < 2;
        float a0 = alongX ? x0 : z0, a1 = alongX ? x1 : z1;
        float pos = a0;
        while (pos < a1 - 10) {
            float front = rng_range(rng, 16, 30);
            if (pos + front > a1) front = a1 - pos;
            if (front < 10) break;
            float depth = rng_range(rng, 14, 24);
            float H = rng_range(rng, 9, 36);
            if (rng_chance(rng, 0.12f)) H = rng_range(rng, 40, 75);
            u32 col = BRICK_COLS[rng_int(rng, ARRAY_COUNT(BRICK_COLS))];
            int style = rng_chance(rng, 0.5f) ? 3 : 0;
            float bx0, bz0, bx1, bz1;
            float inset = 0.6f;
            if (alongX) {
                bx0 = pos + inset; bx1 = pos + front - inset;
                if (side == 0) { bz0 = z0; bz1 = z0 + depth; } else { bz0 = z1 - depth; bz1 = z1; }
            } else {
                bz0 = pos + inset; bz1 = pos + front - inset;
                if (side == 2) { bx0 = x0; bx1 = x0 + depth; } else { bx0 = x1 - depth; bx1 = x1; }
                // avoid corners already taken by the x sides
                if (bz0 < z0 + 24 || bz1 > z1 - 24) { pos += front; continue; }
            }
            add_building_box(V3((bx0 + bx1) * 0.5f, y, (bz0 + bz1) * 0.5f), V3(bx1 - bx0, H, bz1 - bz0), col, style, rng_f(rng));
            add_ac_units(rng, bx0, bz0, bx1, bz1, y + H);
            {
                ShopFront sf;
                sf.district = DIST_MIDTOWN;
                sf.hotel = false;
                if (side == 0) { sf.p = V3((bx0 + bx1) * 0.5f, y, bz0); sf.out = V3(0, 0, -1); sf.width = bx1 - bx0; }
                else if (side == 1) { sf.p = V3((bx0 + bx1) * 0.5f, y, bz1); sf.out = V3(0, 0, 1); sf.width = bx1 - bx0; }
                else if (side == 2) { sf.p = V3(bx0, y, (bz0 + bz1) * 0.5f); sf.out = V3(-1, 0, 0); sf.width = bz1 - bz0; }
                else { sf.p = V3(bx1, y, (bz0 + bz1) * 0.5f); sf.out = V3(1, 0, 0); sf.width = bz1 - bz0; }
                W.shopFronts.push(sf);
            }
            if (rng_chance(rng, 0.08f)) {
                // rooftop neon sign
                u32 nc = NEON_COLS[rng_int(rng, ARRAY_COUNT(NEON_COLS))];
                float cx = (bx0 + bx1) * 0.5f, cz = (bz0 + bz1) * 0.5f;
                add_neon_strip(V3(cx - 4, y + H + 2.5f, cz), V3(cx + 4, y + H + 2.5f, cz), 0.6f, nc);
            }
            pos += front;
        }
    }
    // courtyard: trees / parking
    float cx = (x0 + x1) * 0.5f, cz = (z0 + z1) * 0.5f;
    for (int i = 0; i < 4; i++) {
        float x = cx + rng_range(rng, -18, 18), z = cz + rng_range(rng, -18, 18);
        add_tree(rng_chance(rng, 0.5f) ? TREE_BROAD : TREE_PALM, V3(x, y, z), rng_range(rng, 0.7f, 1.0f), rng_range(rng, 0, TAU), 0xFFFFFF);
    }
}

static void gen_hotel(Rng* rng, float x0, float z0, float x1, float z1, float y, bool facesEast) {
    float H = rng_range(rng, 16, 46);
    u32 col = PASTELS[rng_int(rng, ARRAY_COUNT(PASTELS))];
    float cx = (x0 + x1) * 0.5f, cz = (z0 + z1) * 0.5f;
    add_building_box(V3(cx, y, cz), V3(x1 - x0, H, z1 - z0), col, 2, rng_f(rng));
    // stepped top
    if (rng_chance(rng, 0.6f)) {
        float s = rng_range(rng, 0.5f, 0.75f);
        float h2 = rng_range(rng, 4, 9);
        add_building_box(V3(cx, y + H, cz), V3((x1 - x0) * s, h2, (z1 - z0) * s), col, 2, rng_f(rng));
        H += h2;
    }
    // neon trims
    u32 nc = NEON_COLS[rng_int(rng, ARRAY_COUNT(NEON_COLS))];
    float fx = facesEast ? x1 + 0.15f : x0 - 0.15f;
    add_neon_strip(V3(fx, y + H - 0.5f, z0 + 1), V3(fx, y + H - 0.5f, z1 - 1), 0.35f, nc);
    if (rng_chance(rng, 0.7f)) add_neon_strip(V3(fx, y + 4, cz), V3(fx, y + H - 1.5f, cz), 0.45f, NEON_COLS[rng_int(rng, ARRAY_COUNT(NEON_COLS))]);
    add_neon_strip(V3(fx, y + 3.8f, z0 + 1), V3(fx, y + 3.8f, z1 - 1), 0.3f, nc);
    // rooftop pool
    if (rng_chance(rng, 0.4f) && x1 - x0 > 16 && z1 - z0 > 14) {
        add_plain_box(V3(cx, y + H, cz), V3((x1 - x0) * 0.4f, 0.35f, (z1 - z0) * 0.35f), 0x3090B0, MAT_POOL, false);
    }
    W.pedPoints.push(V3(facesEast ? x1 + 2 : x0 - 2, y, cz));
    ShopFront sf;
    sf.district = DIST_BEACH;
    sf.hotel = true;
    sf.p = V3(facesEast ? x1 : x0, y, cz);
    sf.out = V3(facesEast ? 1.0f : -1.0f, 0, 0);
    sf.width = z1 - z0;
    W.shopFronts.push(sf);
}

static void gen_beach_block(Rng* rng, float x0, float z0, float x1, float z1, float y, bool boulevard) {
    if (boulevard) {
        float pos = z0;
        while (pos < z1 - 14) {
            float front = rng_range(rng, 22, 34);
            if (pos + front > z1) front = z1 - pos;
            if (front < 14) break;
            float depth = rng_range(rng, 20, 34);
            gen_hotel(rng, x1 - depth, pos + 1, x1, pos + front - 1, y, true);
            pos += front + rng_range(rng, 2, 6);
        }
        // parking / pool area behind hotels
        float px1 = x1 - 38;
        if (px1 - x0 > 20) {
            float cx = (x0 + px1) * 0.5f, cz = (z0 + z1) * 0.5f;
            if (rng_chance(rng, 0.5f)) {
                add_plain_box(V3(cx, y - 0.05f, cz), V3(px1 - x0 - 6, 0.2f, 14), 0xEDE6D6, MAT_CONCRETE, false);
                add_plain_box(V3(cx, y, cz), V3(px1 - x0 - 12, 0.25f, 8), 0x3090B0, MAT_POOL, false);
                for (int i = 0; i < 6; i++) add_prop(PROP_LOUNGER, V3(cx + rng_range(rng, -12, 12), y, cz + (i % 2 ? 6.0f : -6.0f)), 0, PASTELS[rng_int(rng, 10)]);
            } else {
                for (int i = 0; i < 6; i++) {
                    SpawnPoint sp;
                    sp.p = V3(x0 + 8 + i * 5.0f, y, cz);
                    sp.yaw = 0;
                    sp.kind = SPAWN_PARKED_CAR;
                    if (sp.p.x < px1 - 3 && rng_chance(rng, 0.6f)) W.spawns.push(sp);
                }
            }
            for (int i = 0; i < 5; i++)
                add_tree(TREE_PALM, V3(rng_range(rng, x0 + 3, px1 - 3), y, rng_range(rng, z0 + 3, z1 - 3)), rng_range(rng, 0.9f, 1.3f), rng_range(rng, 0, TAU), 0xFFFFFF);
        }
    } else {
        // pastel apartments
        float pos = x0;
        while (pos < x1 - 12) {
            float front = rng_range(rng, 18, 30);
            if (pos + front > x1) front = x1 - pos;
            if (front < 12) break;
            for (int side = 0; side < 2; side++) {
                float depth = rng_range(rng, 14, 22);
                float H = rng_range(rng, 9, 28);
                float bz0 = side == 0 ? z0 : z1 - depth, bz1 = side == 0 ? z0 + depth : z1;
                add_building_box(V3(pos + front * 0.5f, y, (bz0 + bz1) * 0.5f), V3(front - 1.2f, H, depth), PASTELS[rng_int(rng, ARRAY_COUNT(PASTELS))], rng_chance(rng, 0.5f) ? 2 : 3, rng_f(rng));
                {
                    ShopFront sf;
                    sf.district = DIST_BEACH;
                    sf.hotel = false;
                    sf.p = V3(pos + front * 0.5f, y, side == 0 ? bz0 : bz1);
                    sf.out = V3(0, 0, side == 0 ? -1.0f : 1.0f);
                    sf.width = front - 1.2f;
                    W.shopFronts.push(sf);
                }
                if (rng_chance(rng, 0.15f)) {
                    float fz = side == 0 ? bz0 - 0.15f : bz1 + 0.15f;
                    add_neon_strip(V3(pos + 2, y + H - 1, fz), V3(pos + front - 2, y + H - 1, fz), 0.3f, NEON_COLS[rng_int(rng, ARRAY_COUNT(NEON_COLS))]);
                }
            }
            pos += front;
        }
        float cx = (x0 + x1) * 0.5f, cz = (z0 + z1) * 0.5f;
        for (int i = 0; i < 5; i++)
            add_tree(TREE_PALM, V3(cx + rng_range(rng, -30, 30), y, cz + rng_range(rng, -12, 12)), rng_range(rng, 0.8f, 1.2f), rng_range(rng, 0, TAU), 0xFFFFFF);
    }
}

static void gen_house(Rng* rng, float lx0, float lz0, float lx1, float lz1, float y, int facing) {
    // facing: 0 = street at -z, 1 = +z, 2 = -x, 3 = +x
    float lw = lx1 - lx0, ld = lz1 - lz0;
    bool alongX = facing < 2;
    float hw = minf((alongX ? lw : ld) - 6.0f, rng_range(rng, 10, 15));
    float hd = minf((alongX ? ld : lw) * 0.45f, rng_range(rng, 8, 12));
    if (hw < 6 || hd < 6) return;
    float setback = rng_range(rng, 5, 8);
    float cx, cz, sx, sz;
    if (alongX) {
        sx = hw; sz = hd;
        cx = (lx0 + lx1) * 0.5f + rng_range(rng, -1.5f, 1.5f);
        cz = facing == 0 ? lz0 + setback + hd * 0.5f : lz1 - setback - hd * 0.5f;
    } else {
        sx = hd; sz = hw;
        cz = (lz0 + lz1) * 0.5f + rng_range(rng, -1.5f, 1.5f);
        cx = facing == 2 ? lx0 + setback + hd * 0.5f : lx1 - setback - hd * 0.5f;
    }
    float floors = rng_chance(rng, 0.45f) ? 2.0f : 1.0f;
    float H = floors * 3.3f;
    u32 col = HOUSE_COLS[rng_int(rng, ARRAY_COUNT(HOUSE_COLS))];
    add_building_box(V3(cx, y, cz), V3(sx, H, sz), col, 4, rng_f(rng));
    // pitched roof along the longer axis
    u32 rc = ROOF_COLS[rng_int(rng, ARRAY_COUNT(ROOF_COLS))];
    float rh = rng_range(rng, 1.8f, 2.8f);
    quat rq = sx >= sz ? qidentity() : qyaw(PI * 0.5f);
    v3 rs = sx >= sz ? V3(sx + 0.8f, rh, sz + 0.8f) : V3(sz + 0.8f, rh, sx + 0.8f);
    add_static(SS_PRISM, V3(cx, y + H, cz), rq, rs, rc, MAT_ROOF);
    // garage + driveway
    if (rng_chance(rng, 0.55f)) {
        float gx = cx, gz = cz;
        float gw = 6.0f, gd = 7.0f;
        if (alongX) gx = cx + (sx * 0.5f + gw * 0.5f + 0.2f) * (rng_chance(rng, 0.5f) ? 1 : -1);
        else gz = cz + (sz * 0.5f + gw * 0.5f + 0.2f) * (rng_chance(rng, 0.5f) ? 1 : -1);
        if (rect_contains(RectF{lx0 + 1, lz0 + 1, lx1 - 1, lz1 - 1}, gx, gz)) {
            add_building_box(V3(gx, y, gz), alongX ? V3(gw, 3.0f, gd) : V3(gd, 3.0f, gw), col, 6, 0);
            // driveway toward the street + maybe a parked car
            float dx = gx, dz = gz;
            float yaw = 0;
            if (facing == 0) { dz = lz0 + setback * 0.5f; yaw = 0; }
            else if (facing == 1) { dz = lz1 - setback * 0.5f; yaw = PI; }
            else if (facing == 2) { dx = lx0 + setback * 0.5f; yaw = PI * 0.5f; }
            else { dx = lx1 - setback * 0.5f; yaw = -PI * 0.5f; }
            add_plain_box(V3(dx, y - 0.08f, dz), alongX ? V3(5.0f, 0.12f, setback + 1) : V3(setback + 1, 0.12f, 5.0f), 0xBDB6A8, MAT_CONCRETE, false);
            if (rng_chance(rng, 0.35f)) {
                SpawnPoint sp;
                sp.p = V3(dx, y + 0.1f, dz);
                sp.yaw = yaw;
                sp.kind = SPAWN_PARKED_CAR;
                W.spawns.push(sp);
            }
        }
    }
    // backyard pool
    if (rng_chance(rng, 0.4f)) {
        float px = cx, pz = cz;
        if (facing == 0) pz = cz + hd * 0.5f + 5.5f;
        else if (facing == 1) pz = cz - hd * 0.5f - 5.5f;
        else if (facing == 2) px = cx + hd * 0.5f + 5.5f;
        else px = cx - hd * 0.5f - 5.5f;
        if (rect_contains(RectF{lx0 + 3, lz0 + 3, lx1 - 3, lz1 - 3}, px, pz)) {
            add_plain_box(V3(px, y - 0.05f, pz), V3(8.5f, 0.2f, 5.5f), 0xEDE6D6, MAT_CONCRETE, false);
            add_plain_box(V3(px, y, pz), V3(7.0f, 0.22f, 4.0f), 0x3090B0, MAT_POOL, false);
        }
    }
    // yard trees
    int nt = rng_int(rng, 3);
    for (int i = 0; i < nt; i++) {
        float tx = rng_range(rng, lx0 + 2, lx1 - 2), tz = rng_range(rng, lz0 + 2, lz1 - 2);
        if (fabsf(tx - cx) < sx * 0.5f + 2 && fabsf(tz - cz) < sz * 0.5f + 2) continue;
        if (rng_chance(rng, 0.6f)) add_tree(TREE_PALM, V3(tx, y, tz), rng_range(rng, 0.7f, 1.1f), rng_range(rng, 0, TAU), 0xFFFFFF);
        else add_prop(PROP_BUSH, V3(tx, y, tz), rng_range(rng, 0, TAU), 0x3E6B2A);
    }
}

static void gen_suburb_block(Rng* rng, float x0, float z0, float x1, float z1, float y) {
    if (rng_chance(rng, 0.06f)) { gen_park(rng, x0, z0, x1, z1, y); return; }
    float w = x1 - x0, d = z1 - z0;
    float halfD = d * 0.5f;
    // houses along -z and +z sides
    float lotW = rng_range(rng, 22, 27);
    int n = maxi(1, (int)(w / lotW));
    lotW = w / n;
    for (int i = 0; i < n; i++) {
        float lx0 = x0 + i * lotW, lx1 = lx0 + lotW;
        gen_house(rng, lx0, z0, lx1, z0 + halfD, y, 0);
        gen_house(rng, lx0, z0 + halfD, lx1, z1, y, 1);
    }
    (void)halfD;
}

static void gen_industrial_block(Rng* rng, float x0, float z0, float x1, float z1, float y) {
    float w = x1 - x0, d = z1 - z0;
    float r = rng_f(rng);
    if (r < 0.55f) {
        // warehouses
        int n = 1 + rng_int(rng, 2);
        for (int i = 0; i < n; i++) {
            float sx = w / n - 8, sz = d * rng_range(rng, 0.5f, 0.8f);
            float cx = x0 + (i + 0.5f) * (w / n), cz = z0 + d * 0.5f;
            static const u32 WH_COLS[] = {0x8A9099, 0x6F7F8F, 0xA0715A, 0xB8A98C, 0x7A8C7A};
            u32 col = WH_COLS[rng_int(rng, 5)];
            float H = rng_range(rng, 8, 16);
            add_building_box(V3(cx, y, cz), V3(sx, H, sz), col, 5, rng_f(rng));
            add_ac_units(rng, cx - sx * 0.5f, cz - sz * 0.5f, cx + sx * 0.5f, cz + sz * 0.5f, y + H);
        }
    } else {
        // container yard
        for (float cz = z0 + 6; cz < z1 - 6; cz += 7.0f) {
            for (float cx = x0 + 10; cx < x1 - 10; cx += 14.0f) {
                if (rng_chance(rng, 0.25f)) continue;
                int stack = 1 + rng_int(rng, 3);
                for (int s = 0; s < stack; s++) {
                    u32 col = CONTAINER_COLS[rng_int(rng, ARRAY_COUNT(CONTAINER_COLS))];
                    v3 p = V3(cx, y + s * 2.6f, cz);
                    add_static(SS_BOX, p, qidentity(), V3(12.2f, 2.6f, 2.45f), col, MAT_FACADE, 5, rng_f(rng));
                }
                add_box_collider(V3(cx, y + stack * 1.3f, cz), V3(6.1f, stack * 1.3f, 1.23f), qidentity(), COLF_BUILDING | COLF_DRIVABLE);
            }
        }
    }
}

// ---------------------------------------------------------------------
//  Special places
// ---------------------------------------------------------------------
static void gen_lighthouse() {
    float x = 1760, z = 1460;
    float y = terrain_height(x, z);
    flatten_rect(x - 8, z - 8, x + 8, z + 8, y, 6);
    y = terrain_height(x, z);
    for (int i = 0; i < 6; i++) {
        float r = 3.4f - i * 0.25f;
        add_static(SS_CYL, V3(x, y + i * 5.0f, z), qidentity(), V3(r, 5.0f, r), (i % 2) ? 0xD03030 : 0xF4F4F4, MAT_PLAIN);
    }
    add_static(SS_CYL, V3(x, y + 30, z), qidentity(), V3(2.4f, 3.0f, 2.4f), 0xFFF2C0, MAT_EMISSIVE, 0, 0, 3.0f);
    add_static(SS_CYL, V3(x, y + 33, z), qidentity(), V3(2.8f, 0.6f, 2.8f), 0x303030, MAT_METAL);
    add_cyl_collider(V3(x, y, z), 3.4f, 34.0f, COLF_BUILDING | COLF_DRIVABLE);
    W.lighthouseTop = V3(x, y + 31.5f, z);
    Landmark lm = {V3(x, y, z), "Lighthouse"};
    W.landmarks.push(lm);
}

static void gen_pier() {
    // pleasure pier with ferris wheel at Coral Beach
    float z = 260.0f;
    float xs = 1300.0f, xe = 1800.0f;
    float deckY = 3.6f;
    // find shore start
    float xStart = xs;
    for (float x = 1280; x < 1700; x += 4) {
        if (terrain_height(x, z) < deckY - 1.0f) { xStart = x - 12; break; }
    }
    float L = xe - xStart;
    float cx = (xStart + xe) * 0.5f;
    add_static(SS_BOX, V3(cx, deckY - 0.5f, z), qidentity(), V3(L, 0.5f, 16.0f), 0x9C7A56, MAT_WOOD);
    add_box_collider(V3(cx, deckY - 0.25f, z), V3(L * 0.5f, 0.25f, 8.0f), qidentity(), COLF_DRIVABLE | COLF_BUILDING);
    for (float x = xStart + 6; x < xe; x += 12) {
        for (int s = -1; s <= 1; s += 2) {
            float py = terrain_height(x, z + s * 7.2f);
            add_static(SS_CYL, V3(x, py - 1, z + s * 7.2f), qidentity(), V3(0.35f, deckY - py + 0.5f, 0.35f), 0x6B5238, MAT_WOOD);
        }
        // railings + lamps
        add_static(SS_BOX, V3(x, deckY, z - 7.8f), qidentity(), V3(12.0f, 1.0f, 0.12f), 0xEDEDED, MAT_PLAIN);
        add_static(SS_BOX, V3(x, deckY, z + 7.8f), qidentity(), V3(12.0f, 1.0f, 0.12f), 0xEDEDED, MAT_PLAIN);
        if (((int)x / 12) % 3 == 0) {
            add_prop(PROP_LAMP, V3(x, deckY, z - 7.2f), PI * 0.5f, 0x2A2A2A);
        }
    }
    add_box_collider(V3(cx, deckY + 0.5f, z - 7.8f), V3(L * 0.5f, 0.5f, 0.1f), qidentity(), 0);
    add_box_collider(V3(cx, deckY + 0.5f, z + 7.8f), V3(L * 0.5f, 0.5f, 0.1f), qidentity(), 0);
    // shops
    for (int i = 0; i < 4; i++) {
        float x = xStart + 60 + i * 55.0f;
        add_building_box(V3(x, deckY, z - 4.5f), V3(10, 4.5f, 5), PASTELS[i * 3 % 10], 2, i * 0.3f);
        add_neon_strip(V3(x - 4, deckY + 4.6f, z - 1.9f), V3(x + 4, deckY + 4.6f, z - 1.9f), 0.3f, NEON_COLS[i % 5]);
    }
    // ferris wheel base (wheel itself is animated in the renderer)
    float fx = xe - 40.0f;
    W.ferrisCenter = V3(fx, deckY + 24.0f, z);
    add_static(SS_BOX, V3(fx, deckY, z - 3.2f), qaxis(V3(1, 0, 0), 0.0f), V3(1.2f, 24.0f, 1.2f), 0xEAEAEA, MAT_METAL);
    add_static(SS_BOX, V3(fx, deckY, z + 3.2f), qidentity(), V3(1.2f, 24.0f, 1.2f), 0xEAEAEA, MAT_METAL);
    add_box_collider(V3(fx, deckY + 12, z), V3(1.0f, 12.0f, 3.8f), qidentity(), 0);
    Landmark lm = {V3(fx, deckY, z), "Coral Pier"};
    W.landmarks.push(lm);
    for (int i = 0; i < 6; i++) W.pedPoints.push(V3(xStart + 30 + i * 60.0f, deckY, z + 3));
}

static void gen_docks() {
    // piers into the harbor bay
    v3 bay = V3(900, 0, -1250);
    int idx = 0;
    for (float a = 0.25f * PI; a < 0.85f * PI; a += 0.075f * PI) {
        v3 dir = V3(cosf(a), 0, sinf(a));
        // find shoreline along the ray from the bay center outwards
        float rShore = 0;
        for (float r = 120; r < 420; r += 4) {
            v3 p = bay + dir * r;
            if (terrain_height(p.x, p.z) > 0.8f) { rShore = r; break; }
        }
        if (rShore == 0) continue;
        float len = 45.0f + (idx % 3) * 12.0f;
        v3 s = bay + dir * (rShore + 4);
        v3 e = bay + dir * (rShore - len);
        v3 mid = (s + e) * 0.5f;
        float yaw = atan2f(-(e.x - s.x), -(e.z - s.z));
        float deckY = 2.4f;
        add_static(SS_BOX, V3(mid.x, deckY - 0.4f, mid.z), qyaw(yaw), V3(4.0f, 0.4f, len + 4), 0x8A6A48, MAT_WOOD);
        add_box_collider(V3(mid.x, deckY - 0.2f, mid.z), V3(2.0f, 0.2f, (len + 4) * 0.5f), qyaw(yaw), COLF_DRIVABLE);
        for (float t = 0; t < 1.0f; t += 0.2f) {
            v3 p = lerp(s, e, t);
            add_static(SS_CYL, V3(p.x, -4, p.z), qidentity(), V3(0.3f, deckY + 4, 0.3f), 0x5A4630, MAT_WOOD);
        }
        if (idx % 2 == 0) {
            SpawnPoint sp;
            v3 side = V3(-dir.z, 0, dir.x);
            sp.p = lerp(s, e, 0.7f) + side * 5.0f;
            sp.p.y = 0.3f;
            sp.yaw = yaw;
            sp.kind = SPAWN_BOAT;
            W.spawns.push(sp);
        }
        idx++;
    }
    // cranes on the quay
    for (int i = 0; i < 3; i++) {
        float a = (0.35f + i * 0.15f) * PI;
        v3 dir = V3(cosf(a), 0, sinf(a));
        float rShore = 0;
        for (float r = 120; r < 420; r += 4) {
            v3 p = bay + dir * r;
            if (terrain_height(p.x, p.z) > 1.5f) { rShore = r; break; }
        }
        if (rShore == 0) continue;
        v3 base = bay + dir * (rShore + 14);
        float y = terrain_height(base.x, base.z);
        float yaw = atan2f(dir.x, dir.z);
        quat q = qyaw(yaw);
        v3 side = V3(-dir.z, 0, dir.x);
        for (int s = -1; s <= 1; s += 2) {
            v3 leg = base + side * (s * 6.0f);
            add_static(SS_BOX, V3(leg.x, y, leg.z), q, V3(1.2f, 34.0f, 1.2f), 0xE0A020, MAT_METAL);
            add_box_collider(V3(leg.x, y + 17, leg.z), V3(0.6f, 17, 0.6f), q, 0);
            v3 leg2 = leg - dir * 10.0f;
            add_static(SS_BOX, V3(leg2.x, y, leg2.z), q, V3(1.2f, 34.0f, 1.2f), 0xE0A020, MAT_METAL);
            add_box_collider(V3(leg2.x, y + 17, leg2.z), V3(0.6f, 17, 0.6f), q, 0);
        }
        v3 boomC = base - dir * 8.0f;
        add_static(SS_BOX, V3(boomC.x, y + 34, boomC.z), qyaw(atan2f(-dir.x, -dir.z)), V3(3.0f, 2.5f, 70.0f), 0xE0A020, MAT_METAL);
        add_static(SS_BOX, V3(base.x, y + 31, base.z), q, V3(6.0f, 4.0f, 5.0f), 0xD0D0D0, MAT_FACADE, 6);
    }
    // fuel tanks
    for (int i = 0; i < 4; i++) {
        float x = 1040 + (i % 2) * 34.0f, z = -900 - (i / 2) * 34.0f;
        float y = terrain_height(x, z);
        if (land_sdf_at(x, z) > -15) continue;
        add_static(SS_CYL, V3(x, y, z), qidentity(), V3(12, 13, 12), 0xE8E8E8, MAT_METAL);
        add_cyl_collider(V3(x, y, z), 12, 13, COLF_BUILDING | COLF_DRIVABLE);
    }
    Landmark lm = {V3(900, 0, -980), "Port Brava"};
    W.landmarks.push(lm);
}

static void gen_airport() {
    float y = 5.0f;
    // terminal
    add_building_box(V3(-800, y, 775), V3(220, 14, 28), 0x8FB8C8, 1, 0.33f);
    add_building_box(V3(-800, y + 14, 775), V3(180, 3, 20), 0xDADADA, 6, 0);
    for (int i = 0; i < 5; i++) add_neon_strip(V3(-900 + i * 50.0f, y + 12, 789.2f), V3(-880 + i * 50.0f, y + 12, 789.2f), 0.5f, 0x22E5FF);
    // control tower
    add_static(SS_CYL, V3(-640, y, 790), qidentity(), V3(3.5f, 38, 3.5f), 0xE8E8E8, MAT_CONCRETE);
    add_static(SS_CYL, V3(-640, y + 38, 790), qidentity(), V3(7.5f, 6, 7.5f), 0x4A8AA8, MAT_GLASS);
    add_static(SS_CYL, V3(-640, y + 44, 790), qidentity(), V3(8.0f, 1.2f, 8.0f), 0xDADADA, MAT_CONCRETE);
    add_static(SS_SPHERE, V3(-640, y + 47, 790), qidentity(), V3(0.6f, 0.6f, 0.6f), 0xFF2020, MAT_EMISSIVE, 0, 0, 2.0f);
    add_cyl_collider(V3(-640, y, 790), 3.6f, 38, COLF_BUILDING);
    add_cyl_collider(V3(-640, y + 38, 790), 8.0f, 7.2f, COLF_BUILDING | COLF_DRIVABLE);
    // hangars
    for (int i = 0; i < 4; i++) {
        float x = -1300 + i * 75.0f;
        add_building_box(V3(x, y, 805), V3(60, 18, 44), 0xB7BCC2, 5, i * 0.17f);
        SpawnPoint sp;
        sp.p = V3(x, y + 0.3f, 850);
        sp.yaw = PI;
        sp.kind = (i == 1) ? SPAWN_JET : SPAWN_PLANE;
        W.spawns.push(sp);
    }
    SpawnPoint sp;
    sp.p = V3(-560, y + 0.3f, 840);
    sp.yaw = PI * 0.5f;
    sp.kind = SPAWN_HELI_AIRPORT;
    W.spawns.push(sp);
    sp.p = V3(-760, y + 0.3f, 845);
    sp.yaw = PI;
    sp.kind = SPAWN_PLANE;
    W.spawns.push(sp);
    // helipad marking
    add_static(SS_CYL, V3(-560, y + 0.02f, 840), qidentity(), V3(9, 0.05f, 9), 0xE8C020, MAT_PLAIN);
    add_static(SS_CYL, V3(-560, y + 0.04f, 840), qidentity(), V3(8, 0.05f, 8), 0x3A3D42, MAT_CONCRETE);
    // runway lights
    for (float x = -1400; x <= -220; x += 30) {
        W.runwayLights.push(V3(x, y + 0.3f, 955 - 23.5f));
        W.runwayLights.push(V3(x, y + 0.3f, 955 + 23.5f));
    }
    // windsock pole
    add_static(SS_CYL, V3(-1420, y, 915), qidentity(), V3(0.15f, 8, 0.15f), 0xDDDDDD, MAT_METAL);
    add_static(SS_CYL, V3(-1420, y + 7, 915), qaxis(V3(0, 0, 1), PI * 0.5f), V3(0.5f, 3, 0.5f), 0xFF7020, MAT_CLOTH);
    // big stunt ramp on the runway
    Ramp rp = {V3(-520, y, 955), PI * 0.5f, 26.0f, 14.0f, 6.5f};
    W.ramps.push(rp);
    Landmark lm = {V3(-800, y, 800), "Brava International Airport"};
    W.landmarks.push(lm);
    for (int i = 0; i < 6; i++) W.pedPoints.push(V3(-880 + i * 30.0f, y, 795));
}

static void gen_summit() {
    float x = MOUNTAIN_CENTER.x, z = MOUNTAIN_CENTER.z;
    float y = terrain_height(x, z);
    // observatory
    add_static(SS_CYL, V3(x - 25, y, z - 10), qidentity(), V3(9, 8, 9), 0xEDEDED, MAT_CONCRETE);
    add_static(SS_SPHERE, V3(x - 25, y + 8, z - 10), qidentity(), V3(9, 8, 9), 0xD8DCE0, MAT_METAL);
    add_cyl_collider(V3(x - 25, y, z - 10), 9, 15, COLF_BUILDING | COLF_DRIVABLE);
    // radio tower
    add_static(SS_BOX, V3(x + 22, y, z - 18), qidentity(), V3(2.2f, 70, 2.2f), 0xC83030, MAT_METAL);
    for (int i = 0; i < 7; i++) add_static(SS_BOX, V3(x + 22, y + i * 10.0f + 5, z - 18), qidentity(), V3(4.0f, 0.4f, 4.0f), 0xEEEEEE, MAT_METAL);
    add_static(SS_SPHERE, V3(x + 22, y + 71, z - 18), qidentity(), V3(0.8f, 0.8f, 0.8f), 0xFF2020, MAT_EMISSIVE, 0, 0, 3.0f);
    add_box_collider(V3(x + 22, y + 35, z - 18), V3(1.5f, 35, 1.5f), qidentity(), COLF_BUILDING);
    W.radioTowerTop = V3(x + 22, y + 71, z - 18);
    // lookout railing
    for (int i = 0; i < 16; i++) {
        float a = i / 16.0f * TAU;
        add_prop(PROP_CONE, V3(x + cosf(a) * 46, terrain_height(x + cosf(a) * 46, z + sinf(a) * 46), z + sinf(a) * 46), 0, 0xFF6A00);
    }
    SpawnPoint sp;
    sp.p = V3(x + 10, y + 0.3f, z + 20);
    sp.yaw = 0;
    sp.kind = SPAWN_SPORTS;
    W.spawns.push(sp);
    Landmark lm = {V3(x, y, z), "Monte Sol Observatory"};
    W.landmarks.push(lm);
}

static void gen_beach_stuff(Rng* rng) {
    // along the east beach: umbrellas, loungers, lifeguard towers, palms
    for (float z = -620; z < 1000; z += 7.0f) {
        // find the sand band
        float xSand0 = 1300, xWater = 0;
        for (float x = 1290; x < 1700; x += 2) {
            if (terrain_height(x, z) < 0.25f) { xWater = x; break; }
        }
        if (xWater == 0) continue;
        if (fabsf(z - 260) < 14) continue;  // pier
        // palms near the promenade
        if (rng_chance(rng, 0.45f)) {
            float x = rng_range(rng, xSand0 + 2, xSand0 + 24);
            add_tree(TREE_PALM, V3(x, terrain_height(x, z), z + rng_range(rng, -2, 2)), rng_range(rng, 1.0f, 1.5f), rng_range(rng, 0, TAU), 0xFFFFFF);
        }
        if (rng_chance(rng, 0.35f)) {
            float x = rng_range(rng, xSand0 + 35, xWater - 25);
            float y = terrain_height(x, z);
            u32 c = PASTELS[rng_int(rng, ARRAY_COUNT(PASTELS))];
            add_prop(PROP_UMBRELLA, V3(x, y, z), rng_range(rng, 0, TAU), c);
            add_prop(PROP_LOUNGER, V3(x + 1.4f, terrain_height(x + 1.4f, z + 1), z + 1), rng_range(rng, -0.3f, 0.3f), 0xF2F2F2);
            W.pedPoints.push(V3(x + 2, y, z - 1));
        }
        if (((int)(z + 620) % 182) < 7) {
            float x = xWater - 55;
            float y = terrain_height(x, z);
            // lifeguard tower
            for (int k = 0; k < 4; k++) {
                float ox = (k & 1) ? 1.2f : -1.2f, oz = (k & 2) ? 1.2f : -1.2f;
                add_static(SS_BOX, V3(x + ox, y, z + oz), qidentity(), V3(0.2f, 2.6f, 0.2f), 0xEDEDED, MAT_WOOD);
            }
            add_static(SS_BOX, V3(x, y + 2.6f, z), qidentity(), V3(3.0f, 2.2f, 3.0f), PASTELS[rng_int(rng, 10)], MAT_FACADE, 6);
            add_static(SS_PRISM, V3(x, y + 4.8f, z), qyaw(PI * 0.5f), V3(3.6f, 0.9f, 3.6f), 0xE04040, MAT_ROOF);
            add_box_collider(V3(x, y + 2.4f, z), V3(1.6f, 2.4f, 1.6f), qidentity(), COLF_DRIVABLE);
        }
    }
    // beach parking spawns
    SpawnPoint sp;
    sp.p = V3(1300, 4.0f, -80);
    sp.yaw = PI;
    sp.kind = SPAWN_BEACH_CAR;
    W.spawns.push(sp);
}

static void gen_lookout_north() {
    float x = -450, z = -1300;
    float y = terrain_height(x, z);
    flatten_rect(x - 18, z - 14, x + 18, z + 14, y, 8);
    y = terrain_height(x, z);
    add_plain_box(V3(x, y - 0.05f, z), V3(36, 0.15f, 28), 0x5A5A5E, MAT_CONCRETE, false);
    SpawnPoint sp;
    sp.p = V3(x + 6, y + 0.2f, z);
    sp.yaw = PI * 0.5f;
    sp.kind = SPAWN_PARKED_CAR;
    W.spawns.push(sp);
    Landmark lm = {V3(x, y, z), "North Point"};
    W.landmarks.push(lm);
}

// stunt ramps on straight streets
static void gen_ramps(Rng* rng) {
    int placed = 0;
    for (int tries = 0; tries < 4000 && placed < 14; tries++) {
        int ei = rng_int(rng, W.edges.count);
        RoadEdge& e = W.edges[ei];
        if (e.type == ROAD_RUNWAY || e.type == ROAD_APRON) continue;
        if (e.grid && e.district == DIST_SUBURB && rng_chance(rng, 0.7f)) continue;
        if (e.length < 90) continue;
        int seg = e.np > 2 ? rng_int(rng, e.np - 1) : 0;
        v3 a = W.pts[e.p0 + seg], b = W.pts[e.p0 + seg + 1];
        if (!e.grid) {
            // rural: need a long straight-ish stretch; use 6 segments ahead
            if (seg + 8 >= e.np) continue;
            v3 c = W.pts[e.p0 + seg + 8];
            v3 d1 = norm(b - a), d2 = norm(c - b);
            if (dot(flat(d1), flat(d2)) < 0.995f) continue;
            if (fabsf(c.y - a.y) > 4) continue;
        }
        v3 p = e.grid ? lerp(a, b, 0.5f) : a;
        bool close = false;
        for (int k = 0; k < W.ramps.count; k++)
            if (dist_xz(W.ramps[k].p, p) < 300) close = true;
        if (close) continue;
        v3 dir = norm(V3(b.x - a.x, 0, b.z - a.z));
        float yaw = atan2f(-dir.x, -dir.z);
        if (rng_chance(rng, 0.5f)) yaw += PI;
        Ramp r;
        r.p = V3(p.x, p.y, p.z);
        r.yaw = yaw;
        r.len = 12.0f + rng_range(rng, 0, 6);
        r.width = minf(e.halfW * 2 - 1.5f, 7.0f);
        r.height = 2.6f + rng_range(rng, 0, 1.6f);
        W.ramps.push(r);
        placed++;
    }
    for (int i = 0; i < W.ramps.count; i++) {
        Ramp& r = W.ramps[i];
        quat q = qyaw(r.yaw);
        add_static(SS_WEDGE, r.p, q, V3(r.width, r.height, r.len), 0xE8B020, MAT_METAL);
        // collider: inclined thin plate matching the wedge top
        float ang = atanf(r.height / r.len);
        float hyp = sqrtf(r.len * r.len + r.height * r.height);
        quat tilt = q * qaxis(V3(1, 0, 0), ang);
        v3 fwd = qforward(q);
        v3 c = r.p + V3(0, r.height * 0.5f, 0) - qup(tilt) * 0.25f;
        (void)fwd;
        add_box_collider(c, V3(r.width * 0.5f, 0.25f, hyp * 0.5f), tilt, COLF_DRIVABLE | COLF_RAMP);
        // back wall
        v3 back = r.p + qforward(q) * (-r.len * 0.5f) * -1.0f;
        (void)back;
    }
}

// ---------------------------------------------------------------------
//  Street furniture
// ---------------------------------------------------------------------
static void gen_street_furniture(Rng* rng) {
    for (int ei = 0; ei < W.edges.count; ei++) {
        RoadEdge& e = W.edges[ei];
        if (e.type == ROAD_RUNWAY || e.type == ROAD_APRON) continue;
        RoadNode& na = W.nodes[e.a];
        RoadNode& nb = W.nodes[e.b];
        if (e.grid) {
            v3 a = na.p, b = nb.p;
            v3 dir = norm(b - a);
            v3 right = V3(-dir.z, 0, dir.x);
            float startOff = (e.axis == 0 ? na.hx : na.hz) + e.sideW + 2;
            float endOff = (e.axis == 0 ? nb.hx : nb.hz) + e.sideW + 2;
            float L = e.length;
            int k = 0;
            for (float s = startOff; s < L - endOff; s += 34.0f, k++) {
                v3 p = a + (b - a) * (s / L);
                int side = (k % 2) ? 1 : -1;
                v3 lp = p + right * (side * (e.halfW + 0.7f));
                float yaw = atan2f(-right.x * side, -right.z * side) + PI;
                add_prop(PROP_LAMP, V3(lp.x, p.y + 0.15f, lp.z), yaw, 0x2A2D30);
                W.lampLights.push(lp + V3(0, 7.3f, 0) - right * (side * 1.8f));
                // other furniture on the sidewalk
                float r = rng_f(rng);
                v3 fp = p + right * (-side * (e.halfW + e.sideW * 0.6f)) + dir * rng_range(rng, -8, 8);
                if (e.district == DIST_DOWNTOWN || e.district == DIST_MIDTOWN || e.district == DIST_BEACH) {
                    if (r < 0.25f) add_prop(PROP_BENCH, V3(fp.x, p.y + 0.15f, fp.z), yaw, 0x5B4A3A);
                    else if (r < 0.45f) add_prop(PROP_BIN, V3(fp.x, p.y + 0.15f, fp.z), 0, 0x2F5F3F);
                    else if (r < 0.58f) add_prop(PROP_HYDRANT, V3(fp.x, p.y + 0.15f, fp.z), 0, 0xC8282A);
                    else if (r < 0.75f && e.district == DIST_BEACH) add_tree(TREE_PALM, V3(fp.x, p.y + 0.15f, fp.z), rng_range(rng, 1.0f, 1.4f), rng_range(rng, 0, TAU), 0xFFFFFF);
                    else if (r < 0.70f && e.district == DIST_DOWNTOWN) add_prop(PROP_PALM_SMALL, V3(fp.x, p.y + 0.15f, fp.z), rng_range(rng, 0, TAU), 0xFFFFFF);
                } else if (e.district == DIST_SUBURB) {
                    if (r < 0.15f) add_prop(PROP_HYDRANT, V3(fp.x, p.y + 0.15f, fp.z), 0, 0xC8282A);
                }
                v3 pp = p + right * (side * (e.halfW + e.sideW * 0.5f));
                if (k % 2 == 0) W.pedPoints.push(V3(pp.x, p.y + 0.15f, pp.z));
            }
        } else if (e.type == ROAD_RURAL && e.lanes >= 2) {
            // highway lamps every ~60 m on the right side
            float acc = 0;
            for (int i = 1; i < e.np; i++) {
                v3 a = W.pts[e.p0 + i - 1], b = W.pts[e.p0 + i];
                acc += dist_xz(a, b);
                if (acc < 60) continue;
                acc = 0;
                v3 dir = norm(V3(b.x - a.x, 0, b.z - a.z));
                v3 right = V3(-dir.z, 0, dir.x);
                v3 lp = b + right * (e.halfW + 1.2f);
                float yaw = atan2f(-right.x, -right.z) + PI;
                add_prop(PROP_LAMP, V3(lp.x, terrain_height(lp.x, lp.z), lp.z), yaw, 0x2A2D30);
                W.lampLights.push(lp + V3(0, 7.3f, 0) - right * 1.8f);
            }
        }
    }
    // traffic lights at intersections
    for (int ni = 0; ni < W.nodes.count; ni++) {
        RoadNode& n = W.nodes[ni];
        if (!n.light) continue;
        for (int q = 0; q < 4; q++) {
            float sx = (q & 1) ? 1.0f : -1.0f, sz = (q & 2) ? 1.0f : -1.0f;
            v3 p = n.p + V3(sx * (n.hx + 1.0f), 0.15f, sz * (n.hz + 1.0f));
            // pole faces traffic of one axis (alternating)
            float yaw = (q == 0) ? 0 : (q == 1) ? -PI * 0.5f : (q == 2) ? PI * 0.5f : PI;
            int idx = add_prop(PROP_TRAFFIC, p, yaw, 0x2A2D30);
            // store the axis this signal controls in the prop tint field
            W.props[idx].tint = (q == 0 || q == 3) ? 1.0f : 0.0f;  // 1 = controls N-S traffic
            W.staticInst[SS_PROP0 + PROP_TRAFFIC][W.staticInst[SS_PROP0 + PROP_TRAFFIC].count - 1].in.params =
                V4(0, W.props[idx].tint, n.lightPhase, 0);
        }
    }
}

// ---------------------------------------------------------------------
//  Shop fronts: awnings, cafe terraces. Bus stops on the busier streets.
// ---------------------------------------------------------------------
static const u32 AWNING_COLS[] = {0xB83227, 0x1F6F8B, 0x2E7D4F, 0xE07B24, 0x7D3C98, 0xE8B923, 0x2C3E50, 0xA93263, 0x138D75, 0x5D6D7E, 0xD35400, 0x1B4F72};

// nothing (prop or street palm) within r of p?
static bool street_spot_free(v3 p, float r) {
    for (int i = 0; i < W.props.count; i++) {
        const Prop& pr = W.props[i];
        float rr = r + (pr.type == PROP_SHELTER ? 2.0f : pr.type == PROP_CAFE ? 0.9f : pr.type == PROP_UMBRELLA ? 0.4f : 0.45f);
        if (sqr(pr.p.x - p.x) + sqr(pr.p.z - p.z) < rr * rr) return false;
    }
    const Array<StaticInst>& palms = W.staticInst[SS_TREE0 + TREE_PALM];
    for (int i = 0; i < palms.count; i++)
        if (sqr(palms[i].in.r0.w - p.x) + sqr(palms[i].in.r2.w - p.z) < sqr(r + 0.6f)) return false;
    return true;
}

static void add_awning(const ShopFront& sf, float w, u32 col, bool striped, float y) {
    float yaw = atan2f(sf.out.x, sf.out.z);    // local +z points away from the wall
    quat q = qyaw(yaw);
    v3 p = sf.p + sf.out * 0.03f;
    p.y = y + 3.55f;
    v3 scale = V3(w, 1, 1);
    v3 c = hex3(col);
    StaticInst si;
    si.chunk = chunk_of(p.x, p.z);
    si.propIndex = -1;
    si.in = inst_make(p, q, scale, V4(c, 1), V4((float)MAT_CLOTH, 0, 0, 0));
    W.staticInst[SS_AWNING_A].push(si);
    v3 c2 = striped ? V3(0.95f, 0.93f, 0.88f) : c * 0.9f;
    si.in = inst_make(p, q, scale, V4(c2, 1), V4((float)MAT_CLOTH, 0, 0, 0));
    W.staticInst[SS_AWNING_B].push(si);
}

static void gen_shopfronts(Rng* rng) {
    int nAwn = 0, nCafe = 0;
    for (int i = 0; i < W.shopFronts.count; i++) {
        const ShopFront& sf = W.shopFronts[i];
        v3 along = V3(-sf.out.z, 0, sf.out.x);
        // the sidewalk in front of the shop
        float top;
        v3 probe = sf.p + sf.out * 1.2f;
        if (!sidewalk_at(probe.x, probe.z, &top)) continue;
        if (fabsf(top - sf.p.y) > 0.8f) continue;
        bool awning = !sf.hotel && rng_chance(rng, 0.6f);
        float w = minf(sf.width - 2.0f, 10.0f);
        if (w < 4.0f) continue;
        if (awning) {
            add_awning(sf, w, AWNING_COLS[rng_int(rng, ARRAY_COUNT(AWNING_COLS))], rng_chance(rng, 0.6f), top);
            nAwn++;
            // a neon name sign above some shops
            if (rng_chance(rng, 0.22f)) {
                v3 a = sf.p + sf.out * 0.12f - along * (w * 0.3f), b = sf.p + sf.out * 0.12f + along * (w * 0.3f);
                a.y = b.y = top + 4.15f;
                add_neon_strip(a, b, 0.22f, NEON_COLS[rng_int(rng, ARRAY_COUNT(NEON_COLS))]);
            }
        }
        // cafe terrace: under the awning, or with parasols in front of hotels
        float pc = sf.hotel ? 0.55f : (awning ? 0.38f : 0.0f);
        if (!rng_chance(rng, pc)) continue;
        if (awning) {
            // a string of warm bulbs along the front of the awning
            float yb = top + 3.55f - 0.55f - 0.34f;
            v3 front = sf.p + sf.out * 1.9f;
            for (float x = -w * 0.5f + 0.4f; x <= w * 0.5f - 0.4f; x += 0.9f) {
                v3 bp = front + along * x;
                float sag = 0.06f * sinf((x + w * 0.5f) / 0.9f * PI);
                add_static(SS_SPHERE, V3(bp.x, yb - fabsf(sag), bp.z), qidentity(), V3(0.045f, 0.06f, 0.045f), 0xFFD9A0, MAT_LIGHT);
            }
        }
        int n = clampi((int)(w / 2.5f), 1, 4);
        float yawT = atan2f(along.x, along.z);     // chairs side by side along the wall
        u32 parasol = AWNING_COLS[rng_int(rng, ARRAY_COUNT(AWNING_COLS))];
        for (int k = 0; k < n; k++) {
            float off = (k - (n - 1) * 0.5f) * 2.5f;
            v3 tp = sf.p + sf.out * (sf.hotel ? 1.6f : 1.05f) + along * off;
            float ty;
            if (!sidewalk_at(tp.x, tp.z, &ty)) continue;
            tp.y = ty;
            if (!street_spot_free(tp, 0.95f)) continue;
            add_prop(PROP_CAFE, tp, yawT + (k & 1 ? PI : 0), 0xFFFFFF);
            if (!awning) add_prop(PROP_UMBRELLA, tp + V3(0, 0.0f, 0), rng_range(rng, 0, TAU), parasol);
            nCafe++;
        }
    }
    log_msg("world: %d awnings, %d cafe tables", nAwn, nCafe);
}

static void gen_bus_stops(Rng* rng) {
    int nStops = 0;
    for (int ei = 0; ei < W.edges.count; ei++) {
        const RoadEdge& e = W.edges[ei];
        if (!e.grid || e.type == ROAD_RUNWAY || e.type == ROAD_APRON) continue;
        if (e.district != DIST_DOWNTOWN && e.district != DIST_MIDTOWN && e.district != DIST_BEACH && e.district != DIST_SUBURB) continue;
        if (e.length < 70.0f || e.sideW < 2.4f) continue;
        u32 h = hash_u32((u32)ei * 2654435761u);
        if (h % 100 >= (e.lanes >= 2 ? 55u : 22u)) continue;
        const RoadNode& na = W.nodes[e.a];
        const RoadNode& nb = W.nodes[e.b];
        v3 a = na.p, b = nb.p;
        v3 dir = norm(b - a);
        v3 right = V3(-dir.z, 0, dir.x);
        float side = (h & 1) ? 1.0f : -1.0f;
        bool shelter = e.sideW >= 3.2f;
        float startOff = (e.axis == 0 ? na.hx : na.hz) + e.sideW + 6.0f;
        float endOff = (e.axis == 0 ? nb.hx : nb.hz) + e.sideW + 6.0f;
        // try a few spots around the middle of the block
        for (int t = 0; t < 7; t++) {
            float sAlong = e.length * 0.5f + ((t + 1) / 2) * ((t & 1) ? 3.5f : -3.5f);
            if (sAlong < startOff || sAlong > e.length - endOff) continue;
            v3 p = a + (b - a) * (sAlong / e.length);
            v3 sp = p + right * (side * (e.halfW + e.sideW - 0.85f));
            v3 pole = p + right * (side * (e.halfW + 0.45f)) + dir * (side * 2.8f);
            float top;
            if (!sidewalk_at(sp.x, sp.z, &top)) continue;
            if (shelter && !street_spot_free(sp, 1.9f)) continue;
            if (!street_spot_free(pole, 0.6f)) continue;
            // the open side faces the road
            float yaw = atan2f(right.x * side, right.z * side);
            BusStop bs;
            bs.edge = ei;
            bs.s = sAlong;
            bs.side = side > 0 ? 1 : -1;
            bs.shelter = shelter ? add_prop(PROP_SHELTER, V3(sp.x, top, sp.z), yaw, 0xFFFFFF) : -1;
            bs.p = shelter ? V3(sp.x, top, sp.z) : V3(pole.x, top, pole.z);
            add_prop(PROP_BUSSIGN, V3(pole.x, top, pole.z), yaw + PI * 0.5f, 0xFFFFFF);
            W.busStops.push(bs);
            nStops++;
            break;
        }
        (void)rng;
    }
    log_msg("world: %d bus stops", nStops);
}

// ---------------------------------------------------------------------
//  Vegetation
// ---------------------------------------------------------------------
static bool near_road(float x, float z, float margin) {
    RoadHit h;
    if (!road_nearest(x, z, 60.0f, &h)) return false;
    const RoadEdge& e = W.edges[h.edge];
    return h.dist < e.halfW + e.sideW + margin;
}

static u32 tree_tint(Rng* rng, int type) {
    float r = rng_range(rng, 0.82f, 1.12f), g = rng_range(rng, 0.85f, 1.15f), b = rng_range(rng, 0.8f, 1.05f);
    if (type == TREE_BROAD && rng_chance(rng, 0.12f)) { r = 1.35f; g = 1.05f; b = 0.6f; }  // a few yellowish trees
    if (type == TREE_PINE) { r *= 0.9f; b *= 1.05f; }
    u32 R8 = (u32)(minf(r, 1.0f) * 255), G8 = (u32)(minf(g, 1.0f) * 255), B8 = (u32)(minf(b, 1.0f) * 255);
    return (R8 << 16) | (G8 << 8) | B8;
}

static void gen_vegetation(Rng* rng) {
    float cell = 7.0f;
    for (float z = -WORLD_HALF + 4; z < WORLD_HALF - 4; z += cell)
        for (float x = -WORLD_HALF + 4; x < WORLD_HALF - 4; x += cell) {
            float jx = x + rng_range(rng, -3, 3), jz = z + rng_range(rng, -3, 3);
            float sdf = land_sdf_at(jx, jz);
            if (sdf > -2) continue;
            float h = terrain_height(jx, jz);
            if (h < 0.6f) continue;
            float u = urban_mask(jx, jz, 30.0f);
            if (u > 0.05f) continue;
            if (airport_mask(jx, jz) > 0.01f) continue;
            v3 n = terrain_normal(jx, jz);
            if (n.y < 0.78f) continue;
            float forest = fbm2(jx / 320.0f, jz / 320.0f, 3, 808) * 0.5f + 0.5f;
            float ds = sqrtf(sqr(jx - SWAMP_CENTER.x) + sqr(jz - SWAMP_CENTER.z));
            float s = -sdf;
            float pTree = 0, pBush = 0;
            int type = TREE_BROAD;
            if (ds < 380) {
                pTree = 0.22f;
                type = TREE_MANGROVE;
                pBush = 0.08f;
            } else if (jx > 1150 && jz > -900 && jz < 1150 && s < 320) {
                pTree = 0.008f;
                type = TREE_PALM;
                pBush = 0.0f;
            } else if (s < 110 && h < 8) {
                pTree = 0.035f;
                type = TREE_PALM;
                pBush = 0.01f;
            } else if (h > 45) {
                pTree = 0.04f + smoothstepf(0.35f, 0.75f, forest) * 0.55f;
                type = rng_chance(rng, 0.7f) ? TREE_PINE : TREE_BROAD;
                pBush = 0.04f;
            } else {
                pTree = forest > 0.5f ? (forest - 0.45f) * 0.7f : 0.012f;
                type = rng_chance(rng, 0.18f) ? TREE_PALM : TREE_BROAD;
                pBush = 0.04f;
            }
            float r = rng_f(rng);
            if (r < pTree) {
                if (near_road(jx, jz, 3.0f)) continue;
                add_tree(type, V3(jx, h - 0.1f, jz), rng_range(rng, 0.8f, 1.35f), rng_range(rng, 0, TAU), tree_tint(rng, type));
            } else if (r < pTree + pBush) {
                if (near_road(jx, jz, 1.5f)) continue;
                add_tree(TREE_BUSH, V3(jx, h - 0.1f, jz), rng_range(rng, 0.7f, 1.4f), rng_range(rng, 0, TAU), tree_tint(rng, TREE_BUSH));
            }
        }
    // islet palms
    for (int i = 0; i < 40; i++) {
        float a = rng_range(rng, 0, TAU), r = rng_range(rng, 10, 120);
        float x = -250 + cosf(a) * r, z = -1760 + sinf(a) * r;
        float h = terrain_height(x, z);
        if (h > 1.0f) add_tree(TREE_PALM, V3(x, h, z), rng_range(rng, 0.9f, 1.4f), rng_range(rng, 0, TAU), 0xFFFFFF);
    }
}

// ---------------------------------------------------------------------
//  Terrain materials, AO, district map
// ---------------------------------------------------------------------
static void compute_terrain_attributes() {
    for (int j = 0; j < HM_V; j++)
        for (int i = 0; i < HM_V; i++) {
            int k = hm_index(i, j);
            float x = hm_x(i), z = hm_z(j);
            float h = W.h[k];
            float sdf = W.sdf[k];
            float hl = W.h[hm_index(maxi(i - 1, 0), j)], hr = W.h[hm_index(mini(i + 1, HM_N), j)];
            float hd = W.h[hm_index(i, maxi(j - 1, 0))], hu = W.h[hm_index(i, mini(j + 1, HM_N))];
            v3 n = norm(V3(hl - hr, 2 * HM_CELL, hd - hu));
            float slope = 1.0f - n.y;
            float nz = fbm2(x / 60.0f, z / 60.0f, 3, 909) * 0.5f + 0.5f;
            float sand = 0, grass = 0, rock = 0, urban = 0;
            float s = -sdf;
            float beachW = (x > 1150 && z > -900 && z < 1150) ? 260.0f : 26.0f + nz * 40.0f;
            if (sdf > -2.0f || h < 1.2f) sand = 1;
            else if (s < beachW && h < 9) sand = smoothstepf(beachW, beachW * 0.6f, s);
            float um = urban_mask(x, z, 8.0f);
            int d = urban_district(x, z);
            if (um > 0.5f && d != DIST_SUBURB) { urban = 1; sand = 0; }
            if (airport_mask(x, z) > 0.6f) { urban = 0.6f; sand = 0; grass = 0.4f; }
            rock = smoothstepf(0.36f, 0.6f, slope + (nz - 0.5f) * 0.2f);
            if (h > 185) rock = maxf(rock, smoothstepf(185, 240, h + nz * 30) * 0.7f);
            if (sdf > 8) rock = maxf(rock, smoothstepf(20, 120, sdf) * 0.6f);
            grass = maxf(grass, 1.0f - sand - rock - urban);
            if (grass < 0) grass = 0;
            float tot = sand + grass + rock + urban;
            if (tot <= 0) { grass = 1; tot = 1; }
            u8* m = &W.mat[k * 4];
            m[0] = (u8)(saturate(sand / tot) * 255);
            m[1] = (u8)(saturate(grass / tot) * 255);
            m[2] = (u8)(saturate(rock / tot) * 255);
            m[3] = (u8)(saturate(urban / tot) * 255);
            // ambient occlusion from local concavity
            float avg = (hl + hr + hd + hu) * 0.25f;
            float ao = clampf(1.0f - (avg - h) * 0.08f, 0.55f, 1.0f);
            float dry = saturate(nz * 0.8f + (h > 30 ? 0.2f : 0.0f) - (sdf < -300 ? 0.1f : 0.0f));
            float ds = sqrtf(sqr(x - SWAMP_CENTER.x) + sqr(z - SWAMP_CENTER.z));
            float mud = smoothstepf(380, 260, ds) * smoothstepf(2.0f, 0.4f, h) * 0.8f;
            float forestN = fbm2(x / 320.0f, z / 320.0f, 3, 808) * 0.5f + 0.5f;
            float forest = smoothstepf(0.55f, 0.75f, forestN) * (1.0f - um);
            u8* ex = &W.extra[k * 4];
            ex[0] = (u8)(ao * 255);
            ex[1] = (u8)(dry * 255);
            ex[2] = (u8)(forest * 255);
            ex[3] = (u8)(mud * 255);
        }
    for (int j = 0; j < HM_N; j++)
        for (int i = 0; i < HM_N; i++) {
            float x = hm_x(i) + HM_CELL * 0.5f, z = hm_z(j) + HM_CELL * 0.5f;
            int d = urban_district(x, z);
            float sdf = W.sdf[hm_index(i, j)];
            if (sdf > 0) d = DIST_WATER;
            else if (d == DIST_NONE && x > 1150 && z > -900 && z < 1150) d = DIST_BEACH;
            else if (d == DIST_NONE) {
                if (airport_mask(x, z) > 0.5f) d = DIST_AIRPORT;
                else if (sqrtf(sqr(x - MOUNTAIN_CENTER.x) + sqr(z - MOUNTAIN_CENTER.z)) < 700) d = DIST_MOUNTAIN;
                else if (sqrtf(sqr(x - SWAMP_CENTER.x) + sqr(z - SWAMP_CENTER.z)) < 400) d = DIST_SWAMP;
                else d = DIST_RURAL;
            }
            W.district[j * HM_N + i] = (u8)d;
        }
}

// ---------------------------------------------------------------------
//  Minimap image
// ---------------------------------------------------------------------
static void build_minimap() {
    const int N = 1024;
    W.mapRGBA = (u8*)malloc(N * N * 4);
    W.radarRGBA = (u8*)malloc(N * N * 4);
    for (int j = 0; j < N; j++)
        for (int i = 0; i < N; i++) {
            float x = -WORLD_HALF + (i + 0.5f) * (WORLD_SIZE / N), z = -WORLD_HALF + (j + 0.5f) * (WORLD_SIZE / N);
            float h = terrain_height(x, z);
            v3 c;
            if (h < 0.05f) {
                float dd = saturate(-h / 25.0f);
                c = lerp(V3(0.30f, 0.62f, 0.72f), V3(0.10f, 0.24f, 0.40f), sqrtf(dd));
            } else {
                int k = hm_index(clampi((int)((x + WORLD_HALF) / HM_CELL + 0.5f), 0, HM_N), clampi((int)((z + WORLD_HALF) / HM_CELL + 0.5f), 0, HM_N));
                u8* m = &W.mat[k * 4];
                v3 sand = V3(0.85f, 0.79f, 0.62f), grass = V3(0.36f, 0.52f, 0.30f), rock = V3(0.55f, 0.52f, 0.48f), urb = V3(0.42f, 0.43f, 0.45f);
                c = (sand * (float)m[0] + grass * (float)m[1] + rock * (float)m[2] + urb * (float)m[3]) * (1.0f / 255.0f);
                float shade = 0.85f + clampf(h / 260.0f, 0, 1) * 0.35f;
                v3 nn = terrain_normal(x, z);
                shade *= 0.75f + 0.35f * saturate(dot(nn, norm(V3(-0.5f, 0.8f, -0.4f))));
                c = c * shade;
            }
            u8* p = &W.mapRGBA[(j * N + i) * 4];
            p[0] = (u8)(saturate(c.x) * 255);
            p[1] = (u8)(saturate(c.y) * 255);
            p[2] = (u8)(saturate(c.z) * 255);
            p[3] = 255;
            // radar palette: dark land, readable water / parks / sand
            v3 rc;
            if (h < 0.05f) rc = lerp(V3(0.20f, 0.36f, 0.50f), V3(0.11f, 0.20f, 0.32f), saturate(-h / 30.0f));
            else {
                int k = hm_index(clampi((int)((x + WORLD_HALF) / HM_CELL + 0.5f), 0, HM_N), clampi((int)((z + WORLD_HALF) / HM_CELL + 0.5f), 0, HM_N));
                u8* m = &W.mat[k * 4];
                v3 sand = V3(0.42f, 0.39f, 0.30f), grass = V3(0.19f, 0.27f, 0.20f), rock = V3(0.25f, 0.25f, 0.26f), urb = V3(0.17f, 0.18f, 0.22f);
                rc = (sand * (float)m[0] + grass * (float)m[1] + rock * (float)m[2] + urb * (float)m[3]) * (1.0f / 255.0f);
                rc = rc * (0.9f + clampf(h / 300.0f, 0, 1) * 0.4f);
            }
            u8* q = &W.radarRGBA[(j * N + i) * 4];
            q[0] = (u8)(saturate(rc.x) * 255);
            q[1] = (u8)(saturate(rc.y) * 255);
            q[2] = (u8)(saturate(rc.z) * 255);
            q[3] = 255;
        }
    // buildings
    for (int i = 0; i < W.cols.count; i++) {
        const Collider& c = W.cols[i];
        if (!(c.flags & COLF_BUILDING)) continue;
        int x0 = (int)((c.bmin.x + WORLD_HALF) / 4.0f), x1 = (int)((c.bmax.x + WORLD_HALF) / 4.0f);
        int z0 = (int)((c.bmin.z + WORLD_HALF) / 4.0f), z1 = (int)((c.bmax.z + WORLD_HALF) / 4.0f);
        float tall = saturate((c.bmax.y - c.bmin.y) / 120.0f);
        v3 bc = lerp(V3(0.62f, 0.60f, 0.58f), V3(0.85f, 0.84f, 0.82f), tall);
        v3 rb = lerp(V3(0.27f, 0.29f, 0.35f), V3(0.36f, 0.38f, 0.45f), tall);
        for (int z = maxi(z0, 0); z <= mini(z1, N - 1); z++)
            for (int x = maxi(x0, 0); x <= mini(x1, N - 1); x++) {
                u8* p = &W.mapRGBA[(z * N + x) * 4];
                p[0] = (u8)(bc.x * 255); p[1] = (u8)(bc.y * 255); p[2] = (u8)(bc.z * 255);
                u8* q = &W.radarRGBA[(z * N + x) * 4];
                q[0] = (u8)(rb.x * 255); q[1] = (u8)(rb.y * 255); q[2] = (u8)(rb.z * 255);
            }
    }
    // roads
    for (int ei = 0; ei < W.edges.count; ei++) {
        const RoadEdge& e = W.edges[ei];
        v3 col = e.type == ROAD_RUNWAY ? V3(0.30f, 0.30f, 0.32f) : (e.type == ROAD_APRON ? V3(0.38f, 0.38f, 0.40f) : (e.lanes >= 2 ? V3(0.98f, 0.90f, 0.55f) : V3(0.95f, 0.95f, 0.95f)));
        float hw = maxf(e.halfW, 3.0f) + (e.type == ROAD_RURAL ? 1.5f : 0.0f);
        for (int s = 0; s < e.np - 1; s++) {
            v3 a = W.pts[e.p0 + s], b = W.pts[e.p0 + s + 1];
            float L = dist_xz(a, b);
            int steps = maxi(1, (int)(L / 2.0f));
            for (int k = 0; k <= steps; k++) {
                v3 p = lerp(a, b, (float)k / steps);
                int r = (int)(hw / 4.0f + 0.5f);
                int cx = (int)((p.x + WORLD_HALF) / 4.0f), cz = (int)((p.z + WORLD_HALF) / 4.0f);
                for (int dz = -r; dz <= r; dz++)
                    for (int dx = -r; dx <= r; dx++) {
                        int x = cx + dx, z = cz + dz;
                        if (x < 0 || z < 0 || x >= N || z >= N) continue;
                        u8* px = &W.mapRGBA[(z * N + x) * 4];
                        px[0] = (u8)(col.x * 255); px[1] = (u8)(col.y * 255); px[2] = (u8)(col.z * 255);
                        v3 rcol = e.type == ROAD_RUNWAY ? V3(0.45f, 0.45f, 0.5f) : (e.lanes >= 2 ? V3(0.86f, 0.80f, 0.52f) : V3(0.78f, 0.80f, 0.84f));
                        u8* qx = &W.radarRGBA[(z * N + x) * 4];
                        qx[0] = (u8)(rcol.x * 255); qx[1] = (u8)(rcol.y * 255); qx[2] = (u8)(rcol.z * 255);
                    }
            }
        }
    }
}

// ---------------------------------------------------------------------
//  Main generation entry
// ---------------------------------------------------------------------
static void world_generate(u32 seed) {
    double t0 = plat_time();
    Rng rng = rng_make(seed);
    int NV = HM_V * HM_V;
    W.h = (float*)malloc(sizeof(float) * NV);
    W.sdf = (float*)malloc(sizeof(float) * NV);
    W.mat = (u8*)malloc(NV * 4);
    W.extra = (u8*)malloc(NV * 4);
    W.district = (u8*)malloc(HM_N * HM_N);

    // 1. base terrain
    for (int j = 0; j < HM_V; j++)
        for (int i = 0; i < HM_V; i++) {
            float x = hm_x(i), z = hm_z(j);
            float d = land_sdf_raw(x, z);
            float h = natural_height(x, z, d);
            float inland = smoothstepf(8.0f, 45.0f, -d);
            float u = urban_mask(x, z) * inland;
            h = lerpf(h, urban_base_height(x, z), u);
            float a = airport_mask(x, z);
            h = lerpf(h, 5.0f, a);
            W.h[hm_index(i, j)] = h;
            W.sdf[hm_index(i, j)] = d;
        }
    log_msg("world: terrain %.2fs", plat_time() - t0);

    // 2. roads
    build_road_network();
    // 3. flatten city blocks to node-interpolated heights, then carve roads
    for (int gi = -GRID_R; gi < GRID_R; gi++)
        for (int gj = -GRID_R; gj < GRID_R; gj++) {
            float x0 = gi * GRID_S, z0 = gj * GRID_S, x1 = x0 + GRID_S, z1 = z0 + GRID_S;
            float cx = (x0 + x1) * 0.5f, cz = (z0 + z1) * 0.5f;
            if (urban_district(cx, cz) == DIST_NONE) continue;
            if (land_sdf_at(cx, cz) > -20) continue;
            int i0 = (int)((x0 + WORLD_HALF) / HM_CELL), i1 = (int)((x1 + WORLD_HALF) / HM_CELL);
            int j0 = (int)((z0 + WORLD_HALF) / HM_CELL), j1 = (int)((z1 + WORLD_HALF) / HM_CELL);
            for (int j = j0; j <= j1; j++)
                for (int i = i0; i <= i1; i++) {
                    int k = hm_index(i, j);
                    if (W.sdf[k] > -10) continue;
                    float bh = block_height(hm_x(i), hm_z(j)) + 0.15f;
                    float inland = smoothstepf(10.0f, 40.0f, -W.sdf[k]);
                    W.h[k] = lerpf(W.h[k], bh, inland);
                }
        }
    carve_roads();
    // airport: perfectly flat
    flatten_rect(AIRPORT_RECT.x0, AIRPORT_RECT.z0, AIRPORT_RECT.x1, AIRPORT_RECT.z1, 5.0f, 40.0f);
    build_road_grid();
    log_msg("world: roads %d nodes %d edges %.2fs", W.nodes.count, W.edges.count, plat_time() - t0);

    // 4. districts content
    for (int gi = -GRID_R; gi < GRID_R; gi++)
        for (int gj = -GRID_R; gj < GRID_R; gj++) {
            float x0 = gi * GRID_S, z0 = gj * GRID_S, x1 = x0 + GRID_S, z1 = z0 + GRID_S;
            float cx = (x0 + x1) * 0.5f, cz = (z0 + z1) * 0.5f;
            int d = urban_district(cx, cz);
            if (d == DIST_NONE) continue;
            // insets from surrounding streets
            int eS = grid_edge(gi, gj, 0), eN = grid_edge(gi, gj + 1, 0);
            int eW = grid_edge(gi, gj, 1), eE = grid_edge(gi + 1, gj, 1);
            float iS = eS >= 0 ? W.edges[eS].halfW + W.edges[eS].sideW : 8.0f;
            float iN = eN >= 0 ? W.edges[eN].halfW + W.edges[eN].sideW : 8.0f;
            float iW = eW >= 0 ? W.edges[eW].halfW + W.edges[eW].sideW : 8.0f;
            float iE = eE >= 0 ? W.edges[eE].halfW + W.edges[eE].sideW : 8.0f;
            float bx0 = x0 + iW + 0.5f, bx1 = x1 - iE - 0.5f, bz0 = z0 + iS + 0.5f, bz1 = z1 - iN - 0.5f;
            if (bx1 - bx0 < 20 || bz1 - bz0 < 20) continue;
            int roadsAround = (eS >= 0) + (eN >= 0) + (eW >= 0) + (eE >= 0);
            if (roadsAround == 0) continue;
            if (!footprint_on_land(bx0, bz0, bx1, bz1, 12.0f)) {
                // partially on land: only allow if most of it is land (shrink)
                continue;
            }
            float y = block_height(cx, cz) + 0.15f;
            Rng br = rng_make(hash2i(gi, gj) ^ seed);
            switch (d) {
                case DIST_DOWNTOWN: gen_downtown_block(&br, bx0, bz0, bx1, bz1, y); break;
                case DIST_MIDTOWN: gen_midtown_block(&br, bx0, bz0, bx1, bz1, y); break;
                case DIST_BEACH: gen_beach_block(&br, bx0, bz0, bx1, bz1, y, x1 >= 1280.0f - 1.0f); break;
                case DIST_SUBURB: gen_suburb_block(&br, bx0, bz0, bx1, bz1, y); break;
                case DIST_INDUSTRIAL: gen_industrial_block(&br, bx0, bz0, bx1, bz1, y); break;
            }
        }
    // police station + hospital markers: reuse specific blocks
    {
        SpawnPoint sp;
        sp.p = V3(-128 + 12, block_height(-128, -256) + 0.3f, -256 + 20);
        sp.yaw = PI;
        sp.kind = SPAWN_POLICE;
        W.spawns.push(sp);
    }
    gen_lighthouse();
    gen_pier();
    gen_docks();
    gen_airport();
    gen_summit();
    gen_beach_stuff(&rng);
    gen_lookout_north();
    gen_ramps(&rng);
    gen_street_furniture(&rng);
    gen_bus_stops(&rng);
    gen_shopfronts(&rng);
    gen_vegetation(&rng);
    log_msg("world: content %.2fs", plat_time() - t0);

    compute_terrain_attributes();
    build_collider_grid();
    build_minimap();
    // player start: on the beach promenade
    W.playerStart = V3(1296, 0, 120);
    W.playerStart.y = world_ground(V3(1296, 50, 120), 0.5f) + 0.05f;
    W.playerStartYaw = PI * 0.5f;
    int ninst = 0;
    for (int s = 0; s < SS_COUNT; s++) ninst += W.staticInst[s].count;
    log_msg("world: done in %.2fs  colliders=%d instances=%d props=%d spawns=%d helipads=%d", plat_time() - t0, W.cols.count, ninst, W.props.count, W.spawns.count, W.helipads.count);
}
