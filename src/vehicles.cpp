// =====================================================================
//  NEON PALMS - vehicles.cpp
//  Vehicle definitions, procedural vehicle meshes and the simulation of
//  cars (raycast suspension + tire model), boats (buoyancy on waves),
//  helicopters (arcade attitude control) and planes (lift/drag model).
// =====================================================================

enum VehicleType {
    VT_COMPACT, VT_SEDAN, VT_SPORTS, VT_TAXI, VT_POLICE, VT_SUV, VT_PICKUP, VT_VAN,
    VT_MUSCLE, VT_CONVERT, VT_SUPER, VT_BIKE,
    VT_BOAT, VT_HELI, VT_PLANE, VT_JET, VT_BUS, VT_COUNT
};
enum VehicleClass { VC_CAR, VC_BOAT, VC_HELI, VC_PLANE };

enum {
    MESH_VEH0 = MESH_COUNT_BASE,
    MESH_WHEEL = MESH_VEH0 + VT_COUNT,
    MESH_ROTOR, MESH_TAILROTOR, MESH_PROPELLER, MESH_PARACHUTE, MESH_HUMAN_HEAD,
    MESH_FERRIS_RIM, MESH_PICKUP_ITEM,
    MESH_TOTAL
};

struct VehicleDef {
    const char* name;
    int cls;
    float mass;
    v3 halfExt;        // for inertia
    float comY;        // center of mass height above ground at rest (mesh offset)
    // wheels (cars and planes)
    int nWheels;
    v3 wheelPos[4];    // suspension attach point (local, relative to COM)
    float wheelR, wheelW;
    float suspLen, springK, damperC;
    bool steerWheel[4], driveWheel[4];
    float engineForce, maxSpeed, brakeForce, steerMax, gripK, mu;
    float downforce;
    // collision spheres (local xyz + radius)
    int nSph;
    v4 sph[12];
    // flight
    float wingArea, thrust, cl0, cla, cd0, stallAoA;
    float seatY;       // driver head height (for camera)
    float camDist, camHeight;
    int value;         // $ value
    bool bike;         // two-wheeler (kept upright, leans visually, rider visible)
    bool open;         // no roof: driver visible
};

static VehicleDef VDEF[VT_COUNT];

// implemented in game code
static void audio_crash(v3 p, float strength);
static void on_vehicle_hit_vehicle(int a, int b, float dv);

struct Vehicle {
    bool active;
    int type;
    RigidBody rb;
    v3 prevPos;
    quat prevRot;
    u32 color, color2;
    float health;
    bool wrecked;
    float burnTime;
    float inThrottle, inBrake, inSteer, inHandbrake, inPitch, inRoll, inYaw, inLift;
    bool inHorn;
    float steer;
    float wheelRot[4], wheelComp[4], wheelSlip[4];
    bool wheelContact[4];
    v3 wheelHit[4];
    int groundedWheels;
    float airTime;
    float rpm;
    int gear;
    float rotor, rotorAngle;
    float throttleLevel;
    int driver;          // -1 none, 0 = player, >0 = ped id + 1
    int ai;
    bool siren, lights;
    bool sleeping;
    float sleepTimer;
    float impactTimer;
    float lastImpulse;
    bool persistent;
    float spawnTime;
    float submerged;
    float speedKmh;
    // AI route state
    int aiEdge, aiDir;
    float aiS;
    int aiNext, aiNextDir;
    float aiStuck, aiWait, aiTarget;
    float aiReverse;
    int aiLane;
    v3 aiGoal;
    float aiHornT;
    bool copsOut;        // police officers already got out
    float playerHitT;    // game time when the player last damaged it
    float lean;          // motorbike visual lean (radians, + = right)
    int busLast;         // city bus: last stop served (-1 none)
    bool mission;        // belongs to the running mission: never cleaned up
    int blink;           // turn indicator: -1 left, 0 off, 1 right, 2 hazards
    bool aiHold;         // AI wants to stand still: the brake holds instead of reversing
};

#define MAX_VEHICLES 120
static Vehicle g_veh[MAX_VEHICLES];

static inline const VehicleDef& vdef(const Vehicle* v) { return VDEF[v->type]; }

// ---------------------------------------------------------------------
//  Definitions
// ---------------------------------------------------------------------
static void def_car(VehicleDef& d, const char* name, float mass, float L, float Wd, float H, float wheelbase, float track, float wheelR,
                    float engine, float maxSpeed, float grip, float comY) {
    memset(&d, 0, sizeof(d));
    d.name = name;
    d.cls = VC_CAR;
    d.mass = mass;
    d.halfExt = V3(Wd * 0.5f, H * 0.5f, L * 0.5f);
    d.comY = comY;
    d.nWheels = 4;
    float wy = wheelR - comY + 0.33f;   // attach point height (local)
    d.wheelPos[0] = V3(-track * 0.5f, wy, -wheelbase * 0.5f);
    d.wheelPos[1] = V3(track * 0.5f, wy, -wheelbase * 0.5f);
    d.wheelPos[2] = V3(-track * 0.5f, wy, wheelbase * 0.5f);
    d.wheelPos[3] = V3(track * 0.5f, wy, wheelbase * 0.5f);
    d.wheelR = wheelR;
    d.wheelW = 0.26f;
    d.suspLen = 0.38f;
    d.springK = mass * 27.0f;
    d.damperC = mass * 2.4f;
    d.steerWheel[0] = d.steerWheel[1] = true;
    d.driveWheel[2] = d.driveWheel[3] = true;
    d.engineForce = engine;
    d.maxSpeed = maxSpeed;
    d.brakeForce = mass * 9.0f;
    d.steerMax = 0.58f;
    d.gripK = mass * 7.5f;
    d.mu = grip;
    d.downforce = 0.6f;
    // collision spheres: 4 per side + cabin
    float r = minf(Wd * 0.25f, 0.5f);
    float y0 = -comY + r + 0.18f;
    int n = 0;
    for (int i = 0; i < 4; i++) {
        float z = lerpf(-L * 0.5f + r, L * 0.5f - r, i / 3.0f);
        d.sph[n++] = V4(-Wd * 0.5f + r, y0, z, r);
        d.sph[n++] = V4(Wd * 0.5f - r, y0, z, r);
    }
    d.sph[n++] = V4(0, y0 + H * 0.45f, -L * 0.08f, minf(Wd * 0.38f, 0.65f));
    d.sph[n++] = V4(0, y0 + H * 0.45f, L * 0.18f, minf(Wd * 0.38f, 0.65f));
    d.nSph = n;
    d.seatY = H * 0.75f;
    d.camDist = L * 1.35f + 1.5f;
    d.camHeight = H * 0.9f + 0.6f;
    d.value = 500;
}

static void def_bus(VehicleDef& d) {
    def_car(d, "Coastliner", 11000, 11.6f, 2.5f, 3.1f, 6.3f, 2.1f, 0.52f, 30000, 23, 1.05f, 1.05f);
    d.steerMax = 0.62f;
    d.wheelW = 0.34f;
    d.brakeForce = 11000 * 7.0f;
    d.value = 4000;
    d.camDist = 17.0f;
    d.camHeight = 4.6f;
    d.seatY = 2.1f;
    int n = 0;
    for (int i = 0; i < 5; i++) {
        float z = lerpf(-5.8f + 0.8f, 5.8f - 0.8f, i / 4.0f);
        d.sph[n++] = V4(-0.5f, -0.25f, z, 0.75f);
        d.sph[n++] = V4(0.5f, -0.25f, z, 0.75f);
    }
    d.sph[n++] = V4(0, 1.0f, -3.0f, 1.0f);
    d.sph[n++] = V4(0, 1.0f, 3.0f, 1.0f);
    d.nSph = n;
}

static void vehicle_defs_init() {
    def_bus(VDEF[VT_BUS]);
    def_car(VDEF[VT_COMPACT], "Pico", 1050, 3.8f, 1.7f, 1.45f, 2.4f, 1.62f, 0.31f, 6800, 46, 1.15f, 0.55f);
    def_car(VDEF[VT_SEDAN], "Meridian", 1350, 4.7f, 1.85f, 1.45f, 2.8f, 1.78f, 0.34f, 8400, 52, 1.15f, 0.58f);
    def_car(VDEF[VT_SPORTS], "Vipera GT", 1250, 4.5f, 1.95f, 1.2f, 2.65f, 1.9f, 0.35f, 14500, 76, 1.3f, 0.5f);
    def_car(VDEF[VT_TAXI], "Cab", 1400, 4.8f, 1.85f, 1.5f, 2.85f, 1.78f, 0.34f, 8200, 50, 1.15f, 0.58f);
    def_car(VDEF[VT_POLICE], "Patrol", 1500, 4.9f, 1.9f, 1.5f, 2.9f, 1.83f, 0.35f, 12500, 66, 1.22f, 0.58f);
    def_car(VDEF[VT_SUV], "Caiman", 2100, 4.9f, 2.0f, 1.85f, 2.95f, 1.92f, 0.42f, 11500, 50, 1.1f, 0.7f);
    def_car(VDEF[VT_PICKUP], "Terrapin", 1900, 5.2f, 2.0f, 1.8f, 3.2f, 1.92f, 0.42f, 10500, 49, 1.1f, 0.68f);
    def_car(VDEF[VT_VAN], "Carryall", 2300, 5.2f, 2.0f, 2.2f, 3.2f, 1.9f, 0.38f, 9500, 42, 1.05f, 0.75f);
    def_car(VDEF[VT_MUSCLE], "Rumbler", 1600, 4.9f, 1.95f, 1.3f, 2.85f, 1.86f, 0.36f, 15500, 68, 1.12f, 0.55f);
    def_car(VDEF[VT_CONVERT], "Palmetto", 1300, 4.5f, 1.85f, 1.25f, 2.65f, 1.78f, 0.34f, 11000, 60, 1.2f, 0.52f);
    def_car(VDEF[VT_SUPER], "Hypernova", 1350, 4.6f, 2.05f, 1.12f, 2.75f, 1.98f, 0.36f, 21000, 92, 1.38f, 0.46f);
    VDEF[VT_SUPER].downforce = 2.4f; VDEF[VT_SUPER].value = 9000; VDEF[VT_SUPER].steerMax = 0.52f;
    VDEF[VT_SUPER].driveWheel[0] = VDEF[VT_SUPER].driveWheel[1] = true;
    VDEF[VT_MUSCLE].value = 2200;
    VDEF[VT_CONVERT].value = 2600; VDEF[VT_CONVERT].open = true;
    // motorbike: narrow car underneath, kept upright, leans for the eye
    def_car(VDEF[VT_BIKE], "Volta", 260, 2.1f, 0.7f, 1.1f, 1.45f, 0.5f, 0.32f, 5200, 64, 1.35f, 0.5f);
    {
        VehicleDef& m = VDEF[VT_BIKE];
        m.bike = true;
        m.open = true;
        m.steerMax = 0.62f;
        m.springK = m.mass * 32.0f;
        m.damperC = m.mass * 3.0f;
        m.gripK = m.mass * 8.0f;
        m.brakeForce = m.mass * 11.0f;
        m.downforce = 0.2f;
        m.nSph = 3;
        m.sph[0] = V4(0, -0.05f, -0.75f, 0.32f);
        m.sph[1] = V4(0, 0.05f, 0.0f, 0.36f);
        m.sph[2] = V4(0, -0.05f, 0.75f, 0.32f);
        m.seatY = 1.25f;
        m.camDist = 5.2f;
        m.camHeight = 1.9f;
        m.value = 1800;
    }
    for (int t = VT_SPORTS; t <= VT_POLICE; t++) VDEF[t].driveWheel[0] = VDEF[t].driveWheel[1] = (t != VT_TAXI);
    VDEF[VT_SUV].driveWheel[0] = VDEF[VT_SUV].driveWheel[1] = true;
    VDEF[VT_SPORTS].downforce = 1.6f;
    VDEF[VT_SPORTS].steerMax = 0.55f;
    VDEF[VT_SPORTS].value = 2500;
    VDEF[VT_POLICE].value = 900;
    VDEF[VT_SUV].value = 1200;
    VDEF[VT_COMPACT].value = 300;

    // speedboat
    VehicleDef& b = VDEF[VT_BOAT];
    memset(&b, 0, sizeof(b));
    b.name = "Marlin";
    b.cls = VC_BOAT;
    b.mass = 1500;
    b.halfExt = V3(1.2f, 0.7f, 3.4f);
    b.comY = 0.45f;
    b.nSph = 6;
    b.sph[0] = V4(0, -0.1f, -2.6f, 0.6f);
    b.sph[1] = V4(-0.7f, -0.1f, -0.8f, 0.6f);
    b.sph[2] = V4(0.7f, -0.1f, -0.8f, 0.6f);
    b.sph[3] = V4(-0.75f, -0.1f, 1.2f, 0.65f);
    b.sph[4] = V4(0.75f, -0.1f, 1.2f, 0.65f);
    b.sph[5] = V4(0, 0.5f, 0.6f, 0.7f);
    b.engineForce = 16000;
    b.maxSpeed = 30;
    b.seatY = 1.3f;
    b.camDist = 9.5f;
    b.camHeight = 3.0f;
    b.value = 3000;

    // helicopter
    VehicleDef& h = VDEF[VT_HELI];
    memset(&h, 0, sizeof(h));
    h.name = "Hummingbird";
    h.cls = VC_HELI;
    h.mass = 2200;
    h.halfExt = V3(1.2f, 1.2f, 4.5f);
    h.comY = 1.1f;
    h.nSph = 7;
    h.sph[0] = V4(0, 0.0f, -1.2f, 1.1f);
    h.sph[1] = V4(0, 0.0f, 0.6f, 1.0f);
    h.sph[2] = V4(0, 0.4f, 3.0f, 0.4f);
    h.sph[3] = V4(0, 0.6f, 5.2f, 0.45f);
    h.sph[4] = V4(-0.9f, -0.85f, -0.8f, 0.25f);
    h.sph[5] = V4(0.9f, -0.85f, -0.8f, 0.25f);
    h.sph[6] = V4(0, -0.85f, 1.2f, 0.25f);
    h.seatY = 1.0f;
    h.camDist = 15.0f;
    h.camHeight = 4.0f;
    h.value = 15000;

    // prop plane (tricycle gear)
    VehicleDef& p = VDEF[VT_PLANE];
    memset(&p, 0, sizeof(p));
    p.name = "Skylark";
    p.cls = VC_PLANE;
    p.mass = 1100;
    p.halfExt = V3(4.5f, 1.0f, 3.8f);
    p.comY = 1.2f;
    p.nWheels = 3;
    p.wheelPos[0] = V3(0, -0.5f, -1.8f);
    p.wheelPos[1] = V3(-1.3f, -0.5f, 0.4f);
    p.wheelPos[2] = V3(1.3f, -0.5f, 0.4f);
    p.wheelR = 0.3f;
    p.wheelW = 0.16f;
    p.suspLen = 0.4f;
    p.springK = 1100 * 30.0f;
    p.damperC = 1100 * 3.0f;
    p.steerWheel[0] = true;
    p.brakeForce = 1100 * 5.0f;
    p.gripK = 1100 * 6.0f;
    p.mu = 0.9f;
    p.steerMax = 0.4f;
    p.nSph = 8;
    p.sph[0] = V4(0, 0.1f, -2.6f, 0.6f);
    p.sph[1] = V4(0, 0.1f, -0.5f, 0.7f);
    p.sph[2] = V4(0, 0.2f, 1.8f, 0.5f);
    p.sph[3] = V4(0, 0.5f, 3.6f, 0.4f);
    p.sph[4] = V4(-3.0f, 0.6f, -0.6f, 0.35f);
    p.sph[5] = V4(3.0f, 0.6f, -0.6f, 0.35f);
    p.sph[6] = V4(-5.2f, 0.6f, -0.6f, 0.3f);
    p.sph[7] = V4(5.2f, 0.6f, -0.6f, 0.3f);
    p.wingArea = 18.0f;
    p.thrust = 6200.0f;
    p.cl0 = 0.4f;
    p.cla = 5.0f;
    p.cd0 = 0.05f;
    p.stallAoA = 0.27f;
    p.seatY = 1.0f;
    p.camDist = 14.0f;
    p.camHeight = 3.5f;
    p.value = 20000;

    VehicleDef& j = VDEF[VT_JET];
    j = p;
    j.name = "Stingray";
    j.mass = 6500;
    j.halfExt = V3(4.5f, 1.2f, 7.0f);
    j.comY = 1.5f;
    j.wheelPos[0] = V3(0, -0.6f, -3.8f);
    j.wheelPos[1] = V3(-1.6f, -0.6f, 1.0f);
    j.wheelPos[2] = V3(1.6f, -0.6f, 1.0f);
    j.wheelR = 0.38f;
    j.springK = 6500 * 30.0f;
    j.damperC = 6500 * 3.0f;
    j.brakeForce = 6500 * 5.0f;
    j.gripK = 6500 * 6.0f;
    j.nSph = 8;
    j.sph[0] = V4(0, 0.1f, -5.6f, 0.6f);
    j.sph[1] = V4(0, 0.1f, -2.5f, 0.9f);
    j.sph[2] = V4(0, 0.1f, 1.0f, 0.9f);
    j.sph[3] = V4(0, 0.4f, 4.6f, 0.7f);
    j.sph[4] = V4(-2.8f, 0.2f, 1.6f, 0.45f);
    j.sph[5] = V4(2.8f, 0.2f, 1.6f, 0.45f);
    j.sph[6] = V4(-4.4f, 0.2f, 2.6f, 0.35f);
    j.sph[7] = V4(4.4f, 0.2f, 2.6f, 0.35f);
    j.wingArea = 34.0f;
    j.thrust = 62000.0f;
    j.cl0 = 0.12f;
    j.cla = 4.2f;
    j.cd0 = 0.055f;
    j.stallAoA = 0.32f;
    j.camDist = 22.0f;
    j.camHeight = 5.0f;
    j.value = 90000;
}

// ---------------------------------------------------------------------
//  Meshes
// ---------------------------------------------------------------------
static void mb_hexa_pts(MeshBuilder* b, v3 c0, v3 c1, v3 c2, v3 c3, v3 c4, v3 c5, v3 c6, v3 c7, u32 col) {
    v3 c[8] = {c0, c1, c2, c3, c4, c5, c6, c7};
    mb_hexa(b, c, col);
}

// generic car body built from a lower slab and a cabin. dims in meters, y = 0 at ground
struct CarShape {
    float L, W, h0, h1, h2;  // ground clearance, beltline, roof
    float hoodLen, trunkLen; // cabin placement
    float cabinInset;
    float noseDrop;          // front of hood lower
    float windshieldSlope, rearSlope;
};

static void build_car_body(MeshBuilder* b, const CarShape& s, int type) {
    u32 paint = vcol(0xFFFFFF, MAT_PAINT);
    u32 dark = vcol(0x1C1C1E, MAT_PLAIN);
    u32 glass = vcol(0x8FB0C8, MAT_GLASS);
    u32 chrome = vcol(0xC8CCD0, MAT_METAL);
    float hl = s.L * 0.5f, hw = s.W * 0.5f;
    // lower body (slightly tapered nose and tail)
    float nz = -hl, tz = hl;
    mb_hexa_pts(b,
                V3(-hw, s.h0, nz + 0.15f), V3(hw, s.h0, nz + 0.15f), V3(hw, s.h0, tz - 0.1f), V3(-hw, s.h0, tz - 0.1f),
                V3(-hw + 0.04f, s.h1 - s.noseDrop, nz), V3(hw - 0.04f, s.h1 - s.noseDrop, nz), V3(hw, s.h1, tz), V3(-hw, s.h1, tz),
                paint);
    // cabin
    float cz0 = nz + s.hoodLen, cz1 = tz - s.trunkLen;
    float ci = s.cabinInset;
    if (type == VT_CONVERT) {
        // open top: windshield, seats, dashboard, roll bar
        u32 seat = vcol(0xE8D5B0, MAT_CLOTH), dash = vcol(0x2A2A2E, MAT_PLAIN);
        mb_hexa_pts(b, V3(-hw + 0.08f, s.h1, cz0), V3(hw - 0.08f, s.h1, cz0), V3(hw - 0.08f, s.h1, cz0 + 0.05f), V3(-hw + 0.08f, s.h1, cz0 + 0.05f),
                    V3(-hw + 0.12f, s.h1 + 0.38f, cz0 + 0.32f), V3(hw - 0.12f, s.h1 + 0.38f, cz0 + 0.32f), V3(hw - 0.12f, s.h1 + 0.38f, cz0 + 0.36f), V3(-hw + 0.12f, s.h1 + 0.38f, cz0 + 0.36f), glass);
        mb_box(b, V3(0, s.h1 - 0.02f, (cz0 + cz1) * 0.5f), V3(hw - 0.12f, 0.03f, (cz1 - cz0) * 0.5f), dash);
        mb_box(b, V3(0, s.h1 + 0.08f, cz0 + 0.2f), V3(hw - 0.15f, 0.1f, 0.12f), dash);
        for (int k = -1; k <= 1; k += 2) {
            mb_box(b, V3(k * 0.38f, s.h1 + 0.05f, cz0 + 0.95f), V3(0.24f, 0.08f, 0.26f), seat);
            mb_box(b, V3(k * 0.38f, s.h1 + 0.35f, cz0 + 1.2f), V3(0.24f, 0.3f, 0.06f), seat);
        }
        mb_box(b, V3(0, s.h1 + 0.02f, cz1 - 0.05f), V3(hw - 0.1f, 0.06f, 0.25f), paint);
        return;
    }
    mb_hexa_pts(b,
                V3(-hw + 0.05f, s.h1, cz0), V3(hw - 0.05f, s.h1, cz0), V3(hw - 0.05f, s.h1, cz1), V3(-hw + 0.05f, s.h1, cz1),
                V3(-hw + ci, s.h2, cz0 + s.windshieldSlope), V3(hw - ci, s.h2, cz0 + s.windshieldSlope), V3(hw - ci, s.h2, cz1 - s.rearSlope), V3(-hw + ci, s.h2, cz1 - s.rearSlope),
                glass);
    // roof panel
    mb_box(b, V3(0, s.h2 + 0.02f, (cz0 + s.windshieldSlope + cz1 - s.rearSlope) * 0.5f),
           V3(hw - ci + 0.02f, 0.03f, (cz1 - s.rearSlope - cz0 - s.windshieldSlope) * 0.5f + 0.02f), paint);
    // pillars between windows (B pillar)
    float bz = (cz0 + cz1) * 0.5f;
    mb_box(b, V3(-hw + ci * 0.5f + 0.03f, (s.h1 + s.h2) * 0.5f, bz), V3(0.04f, (s.h2 - s.h1) * 0.5f, 0.06f), paint);
    mb_box(b, V3(hw - ci * 0.5f - 0.03f, (s.h1 + s.h2) * 0.5f, bz), V3(0.04f, (s.h2 - s.h1) * 0.5f, 0.06f), paint);
    // bumpers
    mb_box(b, V3(0, s.h0 + 0.02f, nz + 0.05f), V3(hw + 0.02f, 0.14f, 0.08f), dark);
    mb_box(b, V3(0, s.h0 + 0.02f, tz - 0.02f), V3(hw + 0.02f, 0.14f, 0.08f), dark);
    // side skirts between the wheels
    mb_box(b, V3(-hw + 0.03f, s.h0 + 0.02f, 0), V3(0.04f, 0.08f, hl * 0.42f), dark);
    mb_box(b, V3(hw - 0.03f, s.h0 + 0.02f, 0), V3(0.04f, 0.08f, hl * 0.42f), dark);
    // lights
    mb_box(b, V3(-hw + 0.28f, s.h1 - s.noseDrop - 0.12f, nz - 0.01f), V3(0.2f, 0.07f, 0.03f), vcol(0xFFF6E0, MAT_HEADLIGHT));
    mb_box(b, V3(hw - 0.28f, s.h1 - s.noseDrop - 0.12f, nz - 0.01f), V3(0.2f, 0.07f, 0.03f), vcol(0xFFF6E0, MAT_HEADLIGHT));
    mb_box(b, V3(-hw + 0.25f, s.h1 - 0.14f, tz + 0.01f), V3(0.18f, 0.06f, 0.03f), vcol(0xFF2010, MAT_BRAKE));
    mb_box(b, V3(hw - 0.25f, s.h1 - 0.14f, tz + 0.01f), V3(0.18f, 0.06f, 0.03f), vcol(0xFF2010, MAT_BRAKE));
    // turn indicators: front corners, small side repeaters, rear next to the brake lights
    {
        u32 bl = vcol(0xFF9A1A, MAT_BLINK_L), br = vcol(0xFF9A1A, MAT_BLINK_R);
        float fy = s.h1 - s.noseDrop - 0.12f;
        mb_box(b, V3(-hw + 0.05f, fy, nz + 0.02f), V3(0.05f, 0.05f, 0.04f), bl);
        mb_box(b, V3(hw - 0.05f, fy, nz + 0.02f), V3(0.05f, 0.05f, 0.04f), br);
        mb_box(b, V3(-hw - 0.012f, s.h1 - 0.05f, nz + 0.75f), V3(0.012f, 0.025f, 0.05f), bl);
        mb_box(b, V3(hw + 0.012f, s.h1 - 0.05f, nz + 0.75f), V3(0.012f, 0.025f, 0.05f), br);
        mb_box(b, V3(-hw + 0.06f, s.h1 - 0.14f, tz + 0.015f), V3(0.05f, 0.05f, 0.03f), bl);
        mb_box(b, V3(hw - 0.06f, s.h1 - 0.14f, tz + 0.015f), V3(0.05f, 0.05f, 0.03f), br);
    }
    // grille + plate
    mb_box(b, V3(0, s.h1 - s.noseDrop - 0.15f, nz - 0.005f), V3(hw * 0.35f, 0.06f, 0.02f), chrome);
    mb_box(b, V3(0, s.h0 + 0.3f, tz + 0.07f), V3(0.25f, 0.07f, 0.01f), vcol(0xF2F2F2, MAT_PLAIN));
    // mirrors
    mb_box(b, V3(-hw - 0.08f, s.h1 + 0.12f, cz0 + 0.25f), V3(0.08f, 0.06f, 0.05f), paint);
    mb_box(b, V3(hw + 0.08f, s.h1 + 0.12f, cz0 + 0.25f), V3(0.08f, 0.06f, 0.05f), paint);
    // wheel arches (dark)
    if (type == VT_POLICE) {
        // white doors + lightbar
        mb_box(b, V3(-hw - 0.005f, (s.h0 + s.h1) * 0.5f + 0.05f, bz), V3(0.01f, (s.h1 - s.h0) * 0.4f, 1.0f), vcol(0xF4F4F4, MAT_PLAIN));
        mb_box(b, V3(hw + 0.005f, (s.h0 + s.h1) * 0.5f + 0.05f, bz), V3(0.01f, (s.h1 - s.h0) * 0.4f, 1.0f), vcol(0xF4F4F4, MAT_PLAIN));
        float rz = (cz0 + s.windshieldSlope + cz1 - s.rearSlope) * 0.5f - 0.1f;
        mb_box(b, V3(0, s.h2 + 0.08f, rz), V3(0.62f, 0.05f, 0.13f), dark);
        mb_box(b, V3(-0.32f, s.h2 + 0.16f, rz), V3(0.28f, 0.06f, 0.11f), rgba8(255, 30, 30, MAT_SIREN_R));
        mb_box(b, V3(0.32f, s.h2 + 0.16f, rz), V3(0.28f, 0.06f, 0.11f), rgba8(30, 80, 255, MAT_SIREN_B));
    }
    if (type == VT_TAXI) {
        float rz = (cz0 + s.windshieldSlope + cz1 - s.rearSlope) * 0.5f;
        mb_box(b, V3(0, s.h2 + 0.15f, rz), V3(0.35f, 0.12f, 0.15f), vcol(0xFFE680, MAT_LIGHT));
        // checker stripe
        for (int i = 0; i < 8; i++)
            mb_box(b, V3(-hw - 0.006f, s.h1 - 0.12f, nz + 1.2f + i * 0.3f), V3(0.01f, 0.05f, 0.07f), vcol(i % 2 ? 0x111111 : 0xF5F5F5, MAT_PLAIN));
    }
    if (type == VT_MUSCLE) {
        // hood scoop + racing stripes
        mb_box(b, V3(0, s.h1 + 0.06f, nz + s.hoodLen * 0.5f), V3(0.28f, 0.06f, 0.4f), dark);
        mb_box(b, V3(-0.18f, s.h1 + 0.006f, (nz + tz) * 0.5f), V3(0.08f, 0.005f, hl - 0.05f), vcol(0xF4F4F4, MAT_PAINT2));
        mb_box(b, V3(0.18f, s.h1 + 0.006f, (nz + tz) * 0.5f), V3(0.08f, 0.005f, hl - 0.05f), vcol(0xF4F4F4, MAT_PAINT2));
        mb_box(b, V3(-hw + 0.25f, s.h0 + 0.18f, tz + 0.08f), V3(0.06f, 0.05f, 0.08f), chrome);
        mb_box(b, V3(hw - 0.25f, s.h0 + 0.18f, tz + 0.08f), V3(0.06f, 0.05f, 0.08f), chrome);
    }
    if (type == VT_SUPER) {
        // big wing + side intakes + diffuser
        mb_box(b, V3(0, s.h1 + 0.36f, tz - 0.2f), V3(hw - 0.05f, 0.025f, 0.22f), dark);
        mb_box(b, V3(-hw + 0.35f, s.h1 + 0.18f, tz - 0.2f), V3(0.03f, 0.18f, 0.1f), dark);
        mb_box(b, V3(hw - 0.35f, s.h1 + 0.18f, tz - 0.2f), V3(0.03f, 0.18f, 0.1f), dark);
        mb_box(b, V3(-hw - 0.005f, s.h0 + 0.28f, 0.6f), V3(0.012f, 0.14f, 0.6f), dark);
        mb_box(b, V3(hw + 0.005f, s.h0 + 0.28f, 0.6f), V3(0.012f, 0.14f, 0.6f), dark);
        mb_box(b, V3(0, s.h0 - 0.02f, tz - 0.1f), V3(hw - 0.2f, 0.06f, 0.12f), dark);
    }
    if (type == VT_SPORTS) {
        // spoiler
        mb_box(b, V3(0, s.h1 + 0.3f, tz - 0.15f), V3(hw - 0.1f, 0.03f, 0.18f), paint);
        mb_box(b, V3(-hw + 0.3f, s.h1 + 0.15f, tz - 0.15f), V3(0.03f, 0.15f, 0.08f), dark);
        mb_box(b, V3(hw - 0.3f, s.h1 + 0.15f, tz - 0.15f), V3(0.03f, 0.15f, 0.08f), dark);
        // side intakes
        mb_box(b, V3(-hw - 0.005f, s.h0 + 0.25f, 0.4f), V3(0.01f, 0.1f, 0.5f), dark);
        mb_box(b, V3(hw + 0.005f, s.h0 + 0.25f, 0.4f), V3(0.01f, 0.1f, 0.5f), dark);
    }
    if (type == VT_PICKUP) {
        // open bed: remove look by adding dark floor and walls on top of the rear slab
        float bz0 = cz1 + 0.05f, bz1 = tz - 0.05f;
        mb_box(b, V3(0, s.h1 + 0.01f, (bz0 + bz1) * 0.5f), V3(hw - 0.12f, 0.02f, (bz1 - bz0) * 0.5f), dark);
        mb_box(b, V3(-hw + 0.06f, s.h1 + 0.2f, (bz0 + bz1) * 0.5f), V3(0.06f, 0.2f, (bz1 - bz0) * 0.5f), paint);
        mb_box(b, V3(hw - 0.06f, s.h1 + 0.2f, (bz0 + bz1) * 0.5f), V3(0.06f, 0.2f, (bz1 - bz0) * 0.5f), paint);
        mb_box(b, V3(0, s.h1 + 0.2f, bz1), V3(hw, 0.2f, 0.05f), paint);
    }
}

static void build_vehicle_meshes() {
    MeshBuilder b;
    mb_reset(&b);
    CarShape cs;
    // compact
    cs = {3.8f, 1.7f, 0.36f, 0.9f, 1.45f, 0.75f, 0.5f, 0.12f, 0.08f, 0.45f, 0.3f};
    build_car_body(&b, cs, VT_COMPACT);
    g_mesh[MESH_VEH0 + VT_COMPACT] = mb_build(&b); mb_reset(&b);
    cs = {4.7f, 1.85f, 0.38f, 0.92f, 1.45f, 1.25f, 0.95f, 0.12f, 0.06f, 0.55f, 0.4f};
    build_car_body(&b, cs, VT_SEDAN);
    g_mesh[MESH_VEH0 + VT_SEDAN] = mb_build(&b); mb_reset(&b);
    cs = {4.5f, 1.95f, 0.32f, 0.74f, 1.12f, 1.75f, 1.05f, 0.16f, 0.2f, 0.85f, 0.6f};
    build_car_body(&b, cs, VT_SPORTS);
    g_mesh[MESH_VEH0 + VT_SPORTS] = mb_build(&b); mb_reset(&b);
    cs = {4.8f, 1.85f, 0.38f, 0.92f, 1.48f, 1.25f, 0.98f, 0.12f, 0.06f, 0.55f, 0.4f};
    build_car_body(&b, cs, VT_TAXI);
    g_mesh[MESH_VEH0 + VT_TAXI] = mb_build(&b); mb_reset(&b);
    cs = {4.9f, 1.9f, 0.38f, 0.92f, 1.48f, 1.3f, 1.0f, 0.12f, 0.06f, 0.55f, 0.4f};
    build_car_body(&b, cs, VT_POLICE);
    g_mesh[MESH_VEH0 + VT_POLICE] = mb_build(&b); mb_reset(&b);
    cs = {4.9f, 2.0f, 0.5f, 1.15f, 1.85f, 1.15f, 0.45f, 0.1f, 0.05f, 0.4f, 0.12f};
    build_car_body(&b, cs, VT_SUV);
    g_mesh[MESH_VEH0 + VT_SUV] = mb_build(&b); mb_reset(&b);
    cs = {5.2f, 2.0f, 0.5f, 1.1f, 1.8f, 1.35f, 2.05f, 0.1f, 0.05f, 0.4f, 0.1f};
    build_car_body(&b, cs, VT_PICKUP);
    g_mesh[MESH_VEH0 + VT_PICKUP] = mb_build(&b); mb_reset(&b);
    cs = {5.2f, 2.0f, 0.42f, 1.1f, 2.2f, 0.8f, 0.1f, 0.06f, 0.05f, 0.55f, 0.02f};
    build_car_body(&b, cs, VT_VAN);
    g_mesh[MESH_VEH0 + VT_VAN] = mb_build(&b); mb_reset(&b);
    cs = {4.9f, 1.95f, 0.34f, 0.88f, 1.3f, 2.0f, 1.05f, 0.14f, 0.05f, 0.75f, 0.55f};
    build_car_body(&b, cs, VT_MUSCLE);
    g_mesh[MESH_VEH0 + VT_MUSCLE] = mb_build(&b); mb_reset(&b);
    cs = {4.5f, 1.85f, 0.34f, 0.86f, 1.25f, 1.55f, 1.0f, 0.1f, 0.06f, 0.5f, 0.3f};
    build_car_body(&b, cs, VT_CONVERT);
    g_mesh[MESH_VEH0 + VT_CONVERT] = mb_build(&b); mb_reset(&b);
    cs = {4.6f, 2.05f, 0.28f, 0.66f, 1.12f, 1.7f, 1.25f, 0.2f, 0.25f, 0.95f, 0.75f};
    build_car_body(&b, cs, VT_SUPER);
    g_mesh[MESH_VEH0 + VT_SUPER] = mb_build(&b); mb_reset(&b);
    mb_box(&b, V3(0, 0, 0), V3(0.01f, 0.01f, 0.01f), 0);   // bike body comes from assets.cpp
    g_mesh[MESH_VEH0 + VT_BIKE] = mb_build(&b); mb_reset(&b);

    // ---- boat (origin at waterline-ish, y=0 = keel bottom) ----
    {
        u32 hull = vcol(0xF4F4F4, MAT_PAINT), stripe = vcol(0xFFFFFF, MAT_PAINT2);
        u32 deck = vcol(0xC9B08A, MAT_WOOD), dark = vcol(0x202022, MAT_PLAIN);
        float hw = 1.15f;
        // V-hull: bottom keel line narrow
        mb_hexa_pts(&b, V3(-0.25f, 0.0f, -2.2f), V3(0.25f, 0.0f, -2.2f), V3(0.35f, 0.0f, 3.2f), V3(-0.35f, 0.0f, 3.2f),
                    V3(-hw, 0.75f, -2.0f), V3(hw, 0.75f, -2.0f), V3(hw, 0.75f, 3.3f), V3(-hw, 0.75f, 3.3f), hull);
        // bow
        mb_hexa_pts(&b, V3(-0.05f, 0.4f, -3.4f), V3(0.05f, 0.4f, -3.4f), V3(0.25f, 0.0f, -2.2f), V3(-0.25f, 0.0f, -2.2f),
                    V3(-0.05f, 0.95f, -3.5f), V3(0.05f, 0.95f, -3.5f), V3(hw, 0.75f, -2.0f), V3(-hw, 0.75f, -2.0f), hull);
        // colored stripe
        mb_box(&b, V3(-hw - 0.01f, 0.55f, 0.6f), V3(0.01f, 0.08f, 2.6f), stripe);
        mb_box(&b, V3(hw + 0.01f, 0.55f, 0.6f), V3(0.01f, 0.08f, 2.6f), stripe);
        // deck & gunwale
        mb_box(&b, V3(0, 0.78f, 0.7f), V3(hw - 0.08f, 0.03f, 2.5f), deck);
        mb_box(&b, V3(0, 0.82f, -2.2f), V3(hw - 0.2f, 0.05f, 0.8f), hull);
        // windshield + console
        mb_hexa_pts(&b, V3(-0.9f, 0.8f, -0.6f), V3(0.9f, 0.8f, -0.6f), V3(0.9f, 0.8f, -0.45f), V3(-0.9f, 0.8f, -0.45f),
                    V3(-0.8f, 1.35f, -0.35f), V3(0.8f, 1.35f, -0.35f), V3(0.8f, 1.35f, -0.25f), V3(-0.8f, 1.35f, -0.25f), vcol(0x9FC0D8, MAT_GLASS));
        mb_box(&b, V3(0.45f, 1.0f, -0.1f), V3(0.35f, 0.2f, 0.25f), vcol(0xE8E8E8, MAT_PLAIN));
        // seats
        mb_box(&b, V3(-0.45f, 1.0f, 0.5f), V3(0.3f, 0.2f, 0.3f), vcol(0xE85050, MAT_CLOTH));
        mb_box(&b, V3(0.45f, 1.0f, 0.5f), V3(0.3f, 0.2f, 0.3f), vcol(0xE85050, MAT_CLOTH));
        mb_box(&b, V3(0, 1.0f, 2.3f), V3(0.9f, 0.2f, 0.35f), vcol(0xE85050, MAT_CLOTH));
        // outboard motor
        mb_box(&b, V3(0, 1.0f, 3.5f), V3(0.3f, 0.45f, 0.25f), dark);
        mb_box(&b, V3(0, 0.25f, 3.55f), V3(0.08f, 0.45f, 0.12f), dark);
        mb_box(&b, V3(0, 0.65f, -3.2f), V3(0.08f, 0.04f, 0.1f), vcol(0xFFF6E0, MAT_HEADLIGHT));
    }
    g_mesh[MESH_VEH0 + VT_BOAT] = mb_build(&b); mb_reset(&b);

    // ---- helicopter (y=0 = skid bottom) ----
    {
        u32 paint = vcol(0xFFFFFF, MAT_PAINT), dark = vcol(0x222326, MAT_PLAIN), glass = vcol(0x80A8C8, MAT_GLASS), metal = vcol(0x9A9EA2, MAT_METAL);
        mb_sphere(&b, V3(0, 1.45f, -1.4f), V3(1.0f, 0.95f, 1.15f), 10, 7, glass);
        mb_hexa_pts(&b, V3(-0.95f, 0.65f, -1.2f), V3(0.95f, 0.65f, -1.2f), V3(0.8f, 0.7f, 1.3f), V3(-0.8f, 0.7f, 1.3f),
                    V3(-0.95f, 2.15f, -1.0f), V3(0.95f, 2.15f, -1.0f), V3(0.7f, 2.0f, 1.4f), V3(-0.7f, 2.0f, 1.4f), paint);
        mb_cyl_between(&b, V3(0, 1.6f, 1.3f), V3(0, 1.85f, 5.6f), 0.42f, 0.16f, 8, paint, true);
        mb_hexa_pts(&b, V3(-0.05f, 1.6f, 5.0f), V3(0.05f, 1.6f, 5.0f), V3(0.05f, 1.6f, 5.8f), V3(-0.05f, 1.6f, 5.8f),
                    V3(-0.05f, 3.0f, 5.5f), V3(0.05f, 3.0f, 5.5f), V3(0.05f, 3.0f, 6.0f), V3(-0.05f, 3.0f, 6.0f), paint);
        mb_box(&b, V3(0, 1.85f, 5.0f), V3(0.9f, 0.03f, 0.25f), paint);
        // engine housing + mast
        mb_box(&b, V3(0, 2.35f, 0.2f), V3(0.55f, 0.25f, 1.0f), paint);
        mb_cylinder(&b, V3(0, 2.5f, -0.2f), 0.12f, 0.1f, 0.5f, 6, metal, true, true);
        // skids
        for (int s = -1; s <= 1; s += 2) {
            mb_cyl_between(&b, V3(s * 1.0f, 0.12f, -2.0f), V3(s * 1.0f, 0.12f, 1.6f), 0.07f, 0.07f, 5, metal, true);
            mb_cyl_between(&b, V3(s * 1.0f, 0.12f, -1.2f), V3(s * 0.7f, 0.8f, -1.0f), 0.05f, 0.05f, 4, metal, false);
            mb_cyl_between(&b, V3(s * 1.0f, 0.12f, 0.9f), V3(s * 0.7f, 0.8f, 0.9f), 0.05f, 0.05f, 4, metal, false);
        }
        mb_box(&b, V3(0, 0.55f, 0.0f), V3(0.7f, 0.1f, 1.0f), dark);
        mb_box(&b, V3(-0.3f, 0.7f, -2.3f), V3(0.15f, 0.08f, 0.05f), vcol(0xFFF6E0, MAT_HEADLIGHT));
        mb_sphere(&b, V3(0, 2.2f, 1.3f), V3(0.1f, 0.1f, 0.1f), 6, 4, rgba8(255, 30, 30, MAT_SIREN_R));
    }
    g_mesh[MESH_VEH0 + VT_HELI] = mb_build(&b); mb_reset(&b);
    {
        u32 blade = vcol(0x2A2A2E, MAT_PLAIN);
        for (int i = 0; i < 4; i++) {
            float a = i * PI * 0.5f;
            quat q = qyaw(a);
            mb_set_xf(&b, V3(0, 0, 0), q);
            mb_box(&b, V3(0, 0, -3.3f), V3(0.16f, 0.025f, 3.2f), blade);
        }
        mb_clear_xf(&b);
        mb_cylinder(&b, V3(0, -0.1f, 0), 0.2f, 0.15f, 0.2f, 6, blade, true, true);
    }
    g_mesh[MESH_ROTOR] = mb_build(&b); mb_reset(&b);
    {
        u32 blade = vcol(0x2A2A2E, MAT_PLAIN);
        mb_box(&b, V3(0, 0, 0), V3(0.04f, 0.6f, 0.07f), blade);
        mb_box(&b, V3(0, 0, 0), V3(0.04f, 0.07f, 0.6f), blade);
    }
    g_mesh[MESH_TAILROTOR] = mb_build(&b); mb_reset(&b);

    // ---- prop plane (y=0 = ground at rest) ----
    {
        u32 paint = vcol(0xFFFFFF, MAT_PAINT), white = vcol(0xF2F2F2, MAT_PLAIN), glass = vcol(0x80A8C8, MAT_GLASS), dark = vcol(0x222222, MAT_PLAIN), metal = vcol(0xA0A4A8, MAT_METAL);
        // fuselage
        mb_hexa_pts(&b, V3(-0.55f, 0.75f, -2.6f), V3(0.55f, 0.75f, -2.6f), V3(0.2f, 1.2f, 3.8f), V3(-0.2f, 1.2f, 3.8f),
                    V3(-0.55f, 1.85f, -2.4f), V3(0.55f, 1.85f, -2.4f), V3(0.2f, 1.75f, 3.8f), V3(-0.2f, 1.75f, 3.8f), white);
        mb_hexa_pts(&b, V3(-0.35f, 0.95f, -3.3f), V3(0.35f, 0.95f, -3.3f), V3(0.55f, 0.75f, -2.6f), V3(-0.55f, 0.75f, -2.6f),
                    V3(-0.3f, 1.6f, -3.3f), V3(0.3f, 1.6f, -3.3f), V3(0.55f, 1.85f, -2.4f), V3(-0.55f, 1.85f, -2.4f), paint);
        // canopy
        mb_hexa_pts(&b, V3(-0.5f, 1.85f, -1.6f), V3(0.5f, 1.85f, -1.6f), V3(0.45f, 1.83f, 0.5f), V3(-0.45f, 1.83f, 0.5f),
                    V3(-0.42f, 2.35f, -1.0f), V3(0.42f, 2.35f, -1.0f), V3(0.38f, 2.3f, 0.3f), V3(-0.38f, 2.3f, 0.3f), glass);
        // wings (high wing) + stripe
        mb_box(&b, V3(0, 2.4f, -0.6f), V3(5.4f, 0.07f, 0.8f), white);
        mb_box(&b, V3(-4.7f, 2.41f, -0.6f), V3(0.6f, 0.075f, 0.8f), paint);
        mb_box(&b, V3(4.7f, 2.41f, -0.6f), V3(0.6f, 0.075f, 0.8f), paint);
        mb_cyl_between(&b, V3(-0.5f, 1.2f, -0.8f), V3(-2.4f, 2.35f, -0.7f), 0.05f, 0.05f, 4, metal, false);
        mb_cyl_between(&b, V3(0.5f, 1.2f, -0.8f), V3(2.4f, 2.35f, -0.7f), 0.05f, 0.05f, 4, metal, false);
        // tail
        mb_box(&b, V3(0, 1.55f, 3.5f), V3(1.8f, 0.05f, 0.45f), white);
        mb_hexa_pts(&b, V3(-0.05f, 1.6f, 2.9f), V3(0.05f, 1.6f, 2.9f), V3(0.05f, 1.6f, 3.9f), V3(-0.05f, 1.6f, 3.9f),
                    V3(-0.05f, 2.9f, 3.5f), V3(0.05f, 2.9f, 3.5f), V3(0.05f, 2.9f, 4.0f), V3(-0.05f, 2.9f, 4.0f), paint);
        // gear struts
        mb_cyl_between(&b, V3(0, 0.95f, -1.8f), V3(0, 0.35f, -1.8f), 0.05f, 0.05f, 4, metal, false);
        mb_cyl_between(&b, V3(-0.4f, 0.9f, 0.4f), V3(-1.3f, 0.35f, 0.4f), 0.05f, 0.05f, 4, metal, false);
        mb_cyl_between(&b, V3(0.4f, 0.9f, 0.4f), V3(1.3f, 0.35f, 0.4f), 0.05f, 0.05f, 4, metal, false);
        // nav lights
        mb_box(&b, V3(-5.4f, 2.4f, -0.6f), V3(0.05f, 0.05f, 0.08f), rgba8(255, 30, 30, MAT_SIREN_R));
        mb_box(&b, V3(5.4f, 2.4f, -0.6f), V3(0.05f, 0.05f, 0.08f), rgba8(30, 255, 60, MAT_EMISSIVE));
        mb_box(&b, V3(0, 1.25f, -3.32f), V3(0.08f, 0.05f, 0.02f), vcol(0xFFF6E0, MAT_HEADLIGHT));
        mb_cylinder(&b, V3(0, 1.28f, -3.45f), 0.0f, 0.18f, 0.0001f, 6, dark, false, false);
    }
    g_mesh[MESH_VEH0 + VT_PLANE] = mb_build(&b); mb_reset(&b);
    {
        u32 blade = vcol(0x2A2A2E, MAT_PLAIN);
        mb_box(&b, V3(0, 0, 0), V3(0.09f, 1.0f, 0.03f), blade);
        mb_sphere(&b, V3(0, 0, -0.1f), V3(0.18f, 0.18f, 0.22f), 6, 4, vcol(0xE0E0E0, MAT_METAL));
    }
    g_mesh[MESH_PROPELLER] = mb_build(&b); mb_reset(&b);

    // ---- jet ----
    {
        u32 paint = vcol(0xFFFFFF, MAT_PAINT), grey = vcol(0x8C939A, MAT_METAL), glass = vcol(0x5A7088, MAT_GLASS), dark = vcol(0x1E1F22, MAT_PLAIN);
        mb_hexa_pts(&b, V3(-0.8f, 0.9f, -4.0f), V3(0.8f, 0.9f, -4.0f), V3(0.9f, 0.9f, 5.2f), V3(-0.9f, 0.9f, 5.2f),
                    V3(-0.8f, 2.1f, -3.6f), V3(0.8f, 2.1f, -3.6f), V3(0.9f, 2.0f, 5.2f), V3(-0.9f, 2.0f, 5.2f), grey);
        // nose cone
        mb_hexa_pts(&b, V3(-0.08f, 1.35f, -7.2f), V3(0.08f, 1.35f, -7.2f), V3(0.8f, 0.9f, -4.0f), V3(-0.8f, 0.9f, -4.0f),
                    V3(-0.08f, 1.5f, -7.2f), V3(0.08f, 1.5f, -7.2f), V3(0.8f, 2.1f, -3.6f), V3(-0.8f, 2.1f, -3.6f), paint);
        // canopy
        mb_hexa_pts(&b, V3(-0.45f, 2.0f, -4.6f), V3(0.45f, 2.0f, -4.6f), V3(0.45f, 2.05f, -2.2f), V3(-0.45f, 2.05f, -2.2f),
                    V3(-0.25f, 2.5f, -3.9f), V3(0.25f, 2.5f, -3.9f), V3(0.25f, 2.45f, -2.6f), V3(-0.25f, 2.45f, -2.6f), glass);
        // swept wings
        for (int s = -1; s <= 1; s += 2) {
            mb_hexa_pts(&b, V3(s * 0.8f, 1.2f, -1.0f), V3(s * 4.8f, 1.25f, 2.6f), V3(s * 4.8f, 1.25f, 3.6f), V3(s * 0.8f, 1.2f, 3.8f),
                        V3(s * 0.8f, 1.38f, -1.0f), V3(s * 4.8f, 1.33f, 2.6f), V3(s * 4.8f, 1.33f, 3.6f), V3(s * 0.8f, 1.38f, 3.8f), paint);
            mb_hexa_pts(&b, V3(s * 0.8f, 1.6f, 4.0f), V3(s * 2.4f, 1.6f, 5.2f), V3(s * 2.4f, 1.6f, 5.8f), V3(s * 0.8f, 1.6f, 5.8f),
                        V3(s * 0.8f, 1.7f, 4.0f), V3(s * 2.4f, 1.66f, 5.2f), V3(s * 2.4f, 1.66f, 5.8f), V3(s * 0.8f, 1.7f, 5.8f), grey);
            mb_hexa_pts(&b, V3(s * 0.55f - 0.04f, 2.0f, 3.6f), V3(s * 0.55f + 0.04f, 2.0f, 3.6f), V3(s * 0.55f + 0.04f, 2.0f, 5.6f), V3(s * 0.55f - 0.04f, 2.0f, 5.6f),
                        V3(s * 0.85f - 0.04f, 3.6f, 5.0f), V3(s * 0.85f + 0.04f, 3.6f, 5.0f), V3(s * 0.85f + 0.04f, 3.6f, 5.9f), V3(s * 0.85f - 0.04f, 3.6f, 5.9f), paint);
        }
        // exhaust (glows with throttle via MAT_BRAKE flag bit)
        mb_cylinder(&b, V3(0, 1.45f, 5.25f), 0.0f, 0.0f, 0.001f, 4, dark, false, false);
        mb_box(&b, V3(0, 1.45f, 5.25f), V3(0.45f, 0.4f, 0.04f), vcol(0xFF8A30, MAT_BRAKE));
        mb_cyl_between(&b, V3(0, 1.0f, -3.8f), V3(0, 0.4f, -3.8f), 0.05f, 0.05f, 4, grey, false);
        mb_cyl_between(&b, V3(-0.8f, 1.0f, 1.0f), V3(-1.6f, 0.4f, 1.0f), 0.06f, 0.06f, 4, grey, false);
        mb_cyl_between(&b, V3(0.8f, 1.0f, 1.0f), V3(1.6f, 0.4f, 1.0f), 0.06f, 0.06f, 4, grey, false);
        mb_box(&b, V3(-4.8f, 1.3f, 3.1f), V3(0.05f, 0.05f, 0.1f), rgba8(255, 30, 30, MAT_SIREN_R));
        mb_box(&b, V3(4.8f, 1.3f, 3.1f), V3(0.05f, 0.05f, 0.1f), rgba8(30, 255, 60, MAT_EMISSIVE));
    }
    g_mesh[MESH_VEH0 + VT_JET] = mb_build(&b); mb_reset(&b);

    // ---- city bus (y = 0 at the ground, front at -z, doors on the right/+x) ----
    {
        u32 paint = vcol(0xFFFFFF, MAT_PAINT), white = vcol(0xF2F2F2, MAT_PAINT2);
        u32 glass = vcol(0x5E7F92, MAT_GLASS), dark = vcol(0x1C1C1E, MAT_PLAIN), grey = vcol(0x9AA0A6, MAT_METAL);
        float hw = 1.25f, hl = 5.8f;
        mb_box(&b, V3(0, 0.84f, 0), V3(hw, 0.44f, hl), paint);                 // lower body
        mb_box(&b, V3(0, 1.93f, 0), V3(hw - 0.03f, 0.66f, hl - 0.03f), glass); // window band
        mb_box(&b, V3(0, 2.8f, 0), V3(hw, 0.22f, hl), white);                  // roof
        mb_box(&b, V3(0, 3.08f, 1.6f), V3(0.8f, 0.12f, 1.3f), grey);           // roof air conditioning
        // window pillars
        for (float z = -hl + 1.9f; z < hl - 0.3f; z += 1.45f)
            for (int sd = -1; sd <= 1; sd += 2) {
                if (sd > 0 && (fabsf(z - (-hl + 1.0f)) < 0.7f || fabsf(z - 0.6f) < 0.7f)) continue;
                mb_box(&b, V3(sd * (hw - 0.01f), 1.93f, z), V3(0.025f, 0.66f, 0.07f), white);
            }
        // white band and a dark skirt
        mb_box(&b, V3(-hw - 0.006f, 1.17f, 0), V3(0.01f, 0.07f, hl - 0.2f), white);
        mb_box(&b, V3(hw + 0.006f, 1.17f, 0), V3(0.01f, 0.07f, hl - 0.2f), white);
        mb_box(&b, V3(0, 0.42f, 0), V3(hw + 0.01f, 0.06f, hl - 0.4f), dark);
        // doors (front and middle, right side)
        for (int k = 0; k < 2; k++) {
            float z = k == 0 ? -hl + 1.0f : 0.6f;
            mb_box(&b, V3(hw + 0.012f, 1.5f, z), V3(0.015f, 1.06f, 0.62f), vcol(0x2E4452, MAT_GLASS));
            mb_box(&b, V3(hw + 0.02f, 1.5f, z), V3(0.012f, 1.06f, 0.025f), dark);
            mb_box(&b, V3(hw + 0.02f, 2.58f, z), V3(0.012f, 0.03f, 0.64f), dark);
        }
        // front: windscreen frame, destination sign, lights, bumper
        mb_box(&b, V3(0, 2.5f, -hl - 0.012f), V3(1.0f, 0.13f, 0.015f), vcol(0x111111, MAT_PLAIN));
        mb_box(&b, V3(0, 2.5f, -hl - 0.02f), V3(0.85f, 0.08f, 0.01f), vcol(0xFFB000, MAT_LIGHT));
        mb_box(&b, V3(-hw + 0.3f, 0.75f, -hl - 0.01f), V3(0.2f, 0.08f, 0.03f), vcol(0xFFF6E0, MAT_HEADLIGHT));
        mb_box(&b, V3(hw - 0.3f, 0.75f, -hl - 0.01f), V3(0.2f, 0.08f, 0.03f), vcol(0xFFF6E0, MAT_HEADLIGHT));
        mb_box(&b, V3(0, 0.45f, -hl - 0.05f), V3(hw, 0.13f, 0.07f), dark);
        mb_box(&b, V3(-hw - 0.15f, 2.2f, -hl + 0.15f), V3(0.04f, 0.2f, 0.08f), dark);
        mb_box(&b, V3(hw + 0.15f, 2.2f, -hl + 0.15f), V3(0.04f, 0.2f, 0.08f), dark);
        // back: engine grille, brake lights, bumper, number sign
        mb_box(&b, V3(0, 0.9f, hl + 0.01f), V3(0.9f, 0.3f, 0.02f), dark);
        mb_box(&b, V3(-hw + 0.2f, 1.25f, hl + 0.01f), V3(0.12f, 0.18f, 0.03f), vcol(0xFF2010, MAT_BRAKE));
        mb_box(&b, V3(hw - 0.2f, 1.25f, hl + 0.01f), V3(0.12f, 0.18f, 0.03f), vcol(0xFF2010, MAT_BRAKE));
        mb_box(&b, V3(0, 0.45f, hl + 0.05f), V3(hw, 0.13f, 0.07f), dark);
        mb_box(&b, V3(0.6f, 2.5f, hl + 0.012f), V3(0.3f, 0.1f, 0.01f), vcol(0xFFB000, MAT_LIGHT));
        u32 bl = vcol(0xFF9A1A, MAT_BLINK_L), br = vcol(0xFF9A1A, MAT_BLINK_R);
        mb_box(&b, V3(-hw + 0.1f, 0.95f, -hl - 0.012f), V3(0.08f, 0.06f, 0.02f), bl);
        mb_box(&b, V3(hw - 0.1f, 0.95f, -hl - 0.012f), V3(0.08f, 0.06f, 0.02f), br);
        mb_box(&b, V3(-hw + 0.2f, 1.6f, hl + 0.012f), V3(0.1f, 0.08f, 0.02f), bl);
        mb_box(&b, V3(hw - 0.2f, 1.6f, hl + 0.012f), V3(0.1f, 0.08f, 0.02f), br);
        mb_box(&b, V3(-hw - 0.012f, 1.0f, -hl + 2.4f), V3(0.012f, 0.04f, 0.08f), bl);
        mb_box(&b, V3(hw + 0.012f, 1.0f, -hl + 2.4f), V3(0.012f, 0.04f, 0.08f), br);
    }
    g_mesh[MESH_VEH0 + VT_BUS] = mb_build(&b); mb_reset(&b);

    // ---- wheel: axle along x, radius 1, width 1 ----
    {
        u32 tire = vcol(0x161616, MAT_RUBBER), rim = vcol(0xB8BCC0, MAT_METAL);
        mb_cyl_between(&b, V3(-0.5f, 0, 0), V3(0.5f, 0, 0), 1.0f, 1.0f, 12, tire, true);
        mb_cyl_between(&b, V3(0.5f, 0, 0), V3(0.53f, 0, 0), 0.62f, 0.55f, 10, rim, true);
        mb_cyl_between(&b, V3(-0.5f, 0, 0), V3(-0.53f, 0, 0), 0.62f, 0.55f, 10, rim, true);
        // spokes so rotation is visible
        mb_box(&b, V3(0.535f, 0, 0), V3(0.01f, 0.5f, 0.08f), vcol(0x606468, MAT_METAL));
        mb_box(&b, V3(-0.535f, 0, 0), V3(0.01f, 0.08f, 0.5f), vcol(0x606468, MAT_METAL));
    }
    g_mesh[MESH_WHEEL] = mb_build(&b); mb_reset(&b);
    // parachute canopy
    {
        u32 c = vcol(0xFFFFFF, MAT_CLOTH);
        mb_sphere(&b, V3(0, 0, 0), V3(3.2f, 1.2f, 2.0f), 12, 4, c);
        for (int i = 0; i < 4; i++) {
            float x = (i & 1) ? 2.6f : -2.6f, z = (i & 2) ? 1.4f : -1.4f;
            mb_cyl_between(&b, V3(x, -0.2f, z), V3(0, -5.0f, 0), 0.015f, 0.015f, 3, vcol(0x303030, MAT_PLAIN), false);
        }
    }
    g_mesh[MESH_PARACHUTE] = mb_build(&b); mb_reset(&b);
    mb_sphere(&b, V3(0, 0, 0), V3(1, 1, 1), 8, 6, rgba8(255, 255, 255, MAT_SKIN));
    g_mesh[MESH_HUMAN_HEAD] = mb_build(&b); mb_reset(&b);
    // pickup item: spinning palm token
    {
        u32 c = rgba8(255, 255, 255, MAT_NEON);
        mb_cylinder(&b, V3(0, -0.6f, 0), 0.05f, 0.05f, 1.2f, 5, c, true, true);
        for (int i = 0; i < 6; i++) {
            float a = i * TAU / 6;
            mb_cyl_between(&b, V3(0, 0.6f, 0), V3(cosf(a) * 0.55f, 0.35f, sinf(a) * 0.55f), 0.06f, 0.02f, 4, c, false);
        }
    }
    g_mesh[MESH_PICKUP_ITEM] = mb_build(&b); mb_reset(&b);
    mb_free(&b);
}

// ---------------------------------------------------------------------
//  Spawning
// ---------------------------------------------------------------------
static const u32 CAR_COLORS[] = {0xC81E28, 0x1E4EC8, 0xE8E8E8, 0x202020, 0x8A8F96, 0x2E7D32, 0xF0B400, 0x0EA5B5,
                                 0xE65AA0, 0x7B3FB0, 0xD9661F, 0xB0B6BC, 0x3D2A1E, 0x8FD4F5, 0xF4F0E0, 0x6A1B2A};

static int vehicle_spawn(int type, v3 pos, float yaw, u32 color = 0) {
    int slot = -1;
    for (int i = 0; i < MAX_VEHICLES; i++)
        if (!g_veh[i].active) { slot = i; break; }
    if (slot < 0) return -1;
    Vehicle& v = g_veh[slot];
    memset(&v, 0, sizeof(v));
    const VehicleDef& d = VDEF[type];
    v.active = true;
    v.type = type;
    rb_init(&v.rb, d.mass, d.halfExt);
    v.rb.pos = pos + V3(0, d.comY, 0);
    v.rb.rot = qyaw(yaw);
    v.rb.R = m3_from_quat(v.rb.rot);
    v.prevPos = v.rb.pos;
    v.prevRot = v.rb.rot;
    static Rng crng = rng_make(99);
    v.color = color ? color : CAR_COLORS[rng_int(&crng, ARRAY_COUNT(CAR_COLORS))];
    if (type == VT_POLICE) v.color = 0x18191C;
    if (type == VT_TAXI) v.color = 0xF2C200;
    v.health = 1000;
    v.driver = -1;
    v.throttleLevel = 0;
    v.gear = 1;
    v.aiEdge = -1;
    v.busLast = -1;
    if (type == VT_BUS && !color) v.color = 0x17A2B8;
    return slot;
}

static void vehicle_remove(int i) { g_veh[i].active = false; }

// ---------------------------------------------------------------------
//  Wheel ray against the world
// ---------------------------------------------------------------------
static bool wheel_ray(v3 a, v3 d, float maxT, float* tOut, v3* nOut, int* surface) {
    // terrain (+sidewalks), iterative since the ray is near vertical
    float best = maxT + 1;
    bool hit = false;
    if (d.y < -0.3f) {
        float t = 0;
        for (int it = 0; it < 4; it++) {
            v3 p = a + d * t;
            float h = terrain_height(p.x, p.z);
            float sw;
            if (sidewalk_at(p.x, p.z, &sw) && sw > h) h = sw;
            t = (a.y - h) / -d.y;
            if (t < 0) { t = 0; break; }
        }
        v3 p = a + d * t;
        if (t <= maxT) {
            best = t;
            hit = true;
            *nOut = terrain_normal(p.x, p.z);
            *surface = 0;
        }
    }
    // drivable colliders (ramps, piers, roofs, containers)
    static int ids[64];
    v3 e = a + d * maxT;
    int n = world_query(vmin(a, e) - V3(0.2f, 0.2f, 0.2f), vmax(a, e) + V3(0.2f, 0.2f, 0.2f), ids, 64);
    for (int k = 0; k < n; k++) {
        const Collider& c = W.cols[ids[k]];
        if (!(c.flags & COLF_DRIVABLE)) continue;
        float t;
        v3 nn;
        if (ray_collider(c, a, d, maxT, &t, &nn) && t < best && nn.y > 0.2f) {
            best = t;
            hit = true;
            *nOut = nn;
            *surface = 1;
        }
    }
    *tOut = best;
    return hit && best <= maxT;
}

static float surface_grip(v3 p) {
    int i = clampi((int)((p.x + WORLD_HALF) / HM_CELL + 0.5f), 0, HM_N), j = clampi((int)((p.z + WORLD_HALF) / HM_CELL + 0.5f), 0, HM_N);
    const u8* m = &W.mat[hm_index(i, j) * 4];
    RoadHit rh;
    if (road_nearest(p.x, p.z, 30.0f, &rh)) {
        const RoadEdge& e = W.edges[rh.edge];
        if (rh.dist < e.halfW + e.sideW + 0.5f) return 1.0f;
    }
    float sand = m[0] / 255.0f, grass = m[1] / 255.0f, rock = m[2] / 255.0f, urban = m[3] / 255.0f;
    return (sand * 0.62f + grass * 0.82f + rock * 0.9f + urban * 1.0f) / maxf(sand + grass + rock + urban, 0.01f);
}

// ---------------------------------------------------------------------
//  Car simulation
// ---------------------------------------------------------------------
static void car_forces(Vehicle& v, float dt) {
    const VehicleDef& d = vdef(&v);
    RigidBody& b = v.rb;
    v3 up = rb_dir_to_world(&b, V3(0, 1, 0));
    v3 fwd = rb_dir_to_world(&b, V3(0, 0, -1));
    v3 right = rb_dir_to_world(&b, V3(1, 0, 0));
    float speedF = dot(b.vel, fwd);
    float speed = len(b.vel);
    v.speedKmh = speed * 3.6f;
    bool plane = d.cls == VC_PLANE;

    // steering (speed sensitive, smoothed)
    float maxSteer = d.steerMax * lerpf(1.0f, 0.28f, saturate(fabsf(speedF) / 45.0f));
    float target = v.inSteer * maxSteer;
    v.steer = move_towards(v.steer, target, dt * 3.5f);
    if (d.bike) {
        float wantLean = v.inSteer * saturate(fabsf(speedF) / 16.0f) * 0.75f;
        v.lean = approach_exp(v.lean, wantLean, 5.0f, dt);
    }

    float throttle = v.inThrottle, brake = v.inBrake;
    // reverse logic: brake when moving forward, else reverse
    float drive = 0;
    float brakeAmt = 0;
    if (!plane) {
        if (throttle > 0.05f) {
            if (speedF < -1.0f) brakeAmt = throttle; else drive = throttle;
        } else if (brake > 0.05f) {
            if (speedF > 1.0f || (v.aiHold && v.driver != 0)) brakeAmt = brake; else drive = -brake * 0.55f;
        }
    } else {
        brakeAmt = brake;
    }
    if (v.wrecked) { drive = 0; brakeAmt = 0.3f; }

    float wheelLoadSum = 0;
    v.groundedWheels = 0;
    int nW = d.nWheels;
    int nDrive = 0;
    for (int i = 0; i < nW; i++) if (d.driveWheel[i]) nDrive++;
    float engineF = 0;
    if (!plane && nDrive > 0) {
        float sr = fabsf(speedF) / d.maxSpeed;
        float curve = saturate(1.0f - sr * sr * sr) * (0.75f + 0.5f * saturate(1.0f - sr * 2.0f));
        if (drive < 0) curve = saturate(1.0f - fabsf(speedF) / 12.0f);
        engineF = drive * d.engineForce * curve / nDrive;
    }

    for (int i = 0; i < nW; i++) {
        v3 a = rb_local_to_world(&b, d.wheelPos[i]);
        v3 dn = -up;
        float maxT = d.suspLen + d.wheelR;
        float t;
        v3 n;
        int surf = 0;
        bool hit = wheel_ray(a, dn, maxT, &t, &n, &surf);
        v.wheelContact[i] = hit;
        if (!hit) {
            v.wheelComp[i] = approach_exp(v.wheelComp[i], 0, 10, dt);
            // free spin decay
            continue;
        }
        v.groundedWheels++;
        float comp = maxT - t;
        v.wheelComp[i] = comp;
        v3 pc = a + dn * t;
        v.wheelHit[i] = pc;
        v3 vp = rb_point_vel(&b, pc);
        float compVel = dot(vp, dn);  // >0 when compressing
        float Fs = d.springK * comp + d.damperC * compVel;
        // bump stop
        if (comp > d.suspLen * 0.9f) Fs += (comp - d.suspLen * 0.9f) * d.springK * 8.0f;
        if (Fs < 0) Fs = 0;
        wheelLoadSum += Fs;
        float upDot = maxf(dot(n, up), 0.2f);
        rb_add_force_at(&b, up * Fs * upDot, pc);

        // tire frame
        float sa = d.steerWheel[i] ? v.steer : 0.0f;
        v3 wf = fwd * cosf(sa) + right * sinf(sa);   // positive steer = turn right
        v3 tf = norm(wf - n * dot(wf, n));
        v3 tr = norm(cross(tf, n));
        float vf = dot(vp, tf), vs = dot(vp, tr);
        float mu = d.mu * (surf == 1 ? 1.0f : surface_grip(pc));
        float load = Fs;
        float Fy = -vs * d.gripK;
        float Fx = 0;
        bool rear = d.wheelPos[i].z > 0;
        if (d.driveWheel[i]) Fx += engineF;
        if (brakeAmt > 0) {
            float bf = brakeAmt * d.brakeForce / nW;
            Fx += -clampf(vf * d.mass / (nW * dt) * 0.5f, -bf, bf);
        }
        if (v.inHandbrake > 0.5f && rear && !plane) {
            Fx += -clampf(vf * d.mass / (nW * dt) * 0.5f, -load * mu * 0.7f, load * mu * 0.7f);
            mu *= 0.55f;
        }
        // rolling resistance
        Fx += -vf * (plane ? 4.0f : 40.0f);
        float maxF = load * mu;
        float Fl = sqrtf(Fx * Fx + Fy * Fy);
        float slip = 0;
        if (Fl > maxF && Fl > 1e-3f) {
            slip = (Fl - maxF) / maxF;
            Fx *= maxF / Fl;
            Fy *= maxF / Fl;
        }
        v.wheelSlip[i] = maxf(fabsf(vs) - 1.6f, 0.0f) * 0.45f + (slip > 0.25f && fabsf(Fx) > maxF * 0.7f ? slip * 0.8f : 0.0f);
        rb_add_force_at(&b, tf * Fx + tr * Fy, pc + n * (d.wheelR * 0.5f));
        // wheel spin for visuals
        v.wheelRot[i] += vf / d.wheelR * dt;
    }
    // anti-roll bars (front & rear pairs)
    if (!plane) {
        for (int ax = 0; ax < 2; ax++) {
            int l = ax * 2, r = ax * 2 + 1;
            float diff = v.wheelComp[l] - v.wheelComp[r];
            float k = d.springK * 0.6f;
            if (v.wheelContact[l]) rb_add_force_at(&b, up * (diff * k), rb_local_to_world(&b, d.wheelPos[l]));
            if (v.wheelContact[r]) rb_add_force_at(&b, up * (-diff * k), rb_local_to_world(&b, d.wheelPos[r]));
        }
        // downforce
        if (v.groundedWheels > 0) b.force += -up * (d.downforce * speed * speed);
        if (d.bike) {
            // rider balance: hold the frame upright (the lean is only visual)
            float roll = asinf(clampf(dot(right, V3(0, 1, 0)), -1, 1));
            float rollRate = dot(b.angVel, fwd);
            b.torque += fwd * (roll * d.mass * 55.0f - rollRate * d.mass * 9.0f);
            float pitch = asinf(clampf(dot(fwd, V3(0, 1, 0)), -1, 1));
            if (v.groundedWheels > 0) b.torque += right * (-pitch * d.mass * 4.0f) * 0.0f;
        }
        // aero drag
        b.force += -b.vel * (speed * 0.38f);
        // air control
        if (v.groundedWheels == 0) {
            v.airTime += dt;
            v3 lw = rb_dir_to_local(&b, b.angVel);
            float ctl = smoothstepf(0.25f, 0.6f, v.airTime);   // short hops stay stable
            v3 tq = V3((-v.inThrottle + v.inBrake) * 0.55f, -v.inSteer * 0.6f, -v.inSteer * 0.5f) * (d.mass * 1.8f * ctl);
            if (v.inHandbrake > 0.5f) tq = V3(tq.x, tq.z * 1.5f, 0);
            tq -= lw * (d.mass * 0.4f);
            b.torque += rb_dir_to_world(&b, tq);
        } else {
            v.airTime = 0;
        }
    }
    // engine rpm / gears for audio
    float spd = fabsf(speedF);
    static const float gearTop[6] = {0, 9, 17, 26, 37, 52};
    int g = 1;
    while (g < 5 && spd > gearTop[g] * d.maxSpeed / 52.0f) g++;
    v.gear = g;
    float lo = g == 1 ? 0 : gearTop[g - 1] * d.maxSpeed / 52.0f, hi = gearTop[g] * d.maxSpeed / 52.0f;
    if (g == 5) hi = d.maxSpeed;
    float gr = saturate((spd - lo) / maxf(hi - lo, 1.0f));
    float targetRpm = 900 + gr * 5200 + fabsf(drive) * 600;
    if (v.groundedWheels == 0 && fabsf(drive) > 0) targetRpm = 6800;
    v.rpm = approach_exp(v.rpm, targetRpm, 8, dt);
}

// ---------------------------------------------------------------------
//  Boat
// ---------------------------------------------------------------------
static const v3 BOAT_FLOATS[8] = {
    {0, 0.05f, -2.7f}, {-0.8f, 0.0f, -1.4f}, {0.8f, 0.0f, -1.4f}, {-0.95f, 0.0f, 0.4f},
    {0.95f, 0.0f, 0.4f}, {-0.95f, 0.0f, 2.3f}, {0.95f, 0.0f, 2.3f}, {0, -0.1f, 1.0f}};

static void boat_forces(Vehicle& v, float dt) {
    const VehicleDef& d = vdef(&v);
    RigidBody& b = v.rb;
    v3 fwd = rb_dir_to_world(&b, V3(0, 0, -1));
    v3 right = rb_dir_to_world(&b, V3(1, 0, 0));
    v3 up = rb_dir_to_world(&b, V3(0, 1, 0));
    float speed = len(b.vel);
    v.speedKmh = speed * 3.6f;
    float sub = 0;
    for (int i = 0; i < 8; i++) {
        v3 p = rb_local_to_world(&b, BOAT_FLOATS[i] - V3(0, d.comY, 0));
        float wh = wave_height(p.x, p.z);
        float depth = wh - p.y;
        if (depth <= 0) continue;
        float sd = minf(depth, 0.9f);
        sub += sd;
        float Fb = sd * d.mass * GRAVITY * 2.2f / 8.0f;
        v3 vp = rb_point_vel(&b, p);
        float damp = -vp.y * d.mass * 0.9f / 8.0f;
        rb_add_force_at(&b, V3(0, Fb + damp, 0), p);
    }
    v.submerged = sub / 8.0f;
    if (sub > 0.01f) {
        float inWater = saturate(sub * 2.0f);
        float vf = dot(b.vel, fwd), vs = dot(b.vel, right);
        // drag: low forward, high lateral (keel)
        b.force += fwd * (-vf * fabsf(vf) * 6.0f - vf * 60.0f) * inWater;
        b.force += right * (-vs * d.mass * 1.6f) * inWater;
        b.force.y += -b.vel.y * d.mass * 0.4f * inWater;
        // thrust at the stern
        v3 stern = rb_local_to_world(&b, V3(0, -0.6f, 3.4f) - V3(0, d.comY - 0.45f, 0));
        float sternDepth = wave_height(stern.x, stern.z) - stern.y;
        if (sternDepth > -0.25f && !v.wrecked) {
            float thr = v.inThrottle - v.inBrake * 0.5f;
            float sr = saturate(vf / d.maxSpeed);
            v3 thrustDir = fwd * cosf(v.inSteer * 0.5f) + right * sinf(v.inSteer * 0.5f) * 0.4f;
            b.force += thrustDir * (thr * d.engineForce * (1.0f - sr * sr));
            // steering torque (rudder), works better with speed
            float steerT = -v.inSteer * d.mass * (0.6f + saturate(fabsf(vf) / 12.0f) * 2.2f) * signf(vf + 0.5f);
            b.torque += up * steerT;
        }
        // planing lift at the bow
        float planing = saturate((vf - 8.0f) / 15.0f);
        rb_add_force_at(&b, V3(0, d.mass * 2.2f * planing, 0), rb_local_to_world(&b, V3(0, 0, -2.0f)));
        // angular water damping
        b.angVel *= 1.0f / (1.0f + 1.6f * dt * inWater);
        // spray
        if (speed > 6 && rng_chance(&g_prng, saturate(speed / 30.0f) * 0.6f)) {
            v3 bow = rb_local_to_world(&b, V3(rng_range(&g_prng, -1, 1), -0.2f, -1.6f));
            spawn_spray(V3(bow.x, wave_height(bow.x, bow.z) + 0.2f, bow.z), right * rng_range(&g_prng, -4, 4) + V3(0, rng_range(&g_prng, 2, 5), 0) + b.vel * 0.3f, 0.5f, 0.8f);
        }
    }
    v.rpm = approach_exp(v.rpm, 1000 + fabsf(v.inThrottle) * 5000 + speed * 60.0f, 6, dt);
}

// ---------------------------------------------------------------------
//  Helicopter
// ---------------------------------------------------------------------
static void heli_forces(Vehicle& v, float dt) {
    const VehicleDef& d = vdef(&v);
    RigidBody& b = v.rb;
    bool engineOn = v.driver >= 0 && !v.wrecked;
    v.rotor = move_towards(v.rotor, engineOn ? 1.0f : 0.0f, dt * (engineOn ? 0.35f : 0.12f));
    v.rotorAngle += v.rotor * 28.0f * dt;
    v3 up = rb_dir_to_world(&b, V3(0, 1, 0));
    float speed = len(b.vel);
    v.speedKmh = speed * 3.6f;
    float collective = 1.0f + v.inLift * 0.65f;
    if (v.ai == 0 && v.driver == 0) {
        // auto-hover helps: compensate tilt and vertical speed when no lift input
        if (fabsf(v.inLift) < 0.05f) collective = 1.0f - b.vel.y * 0.08f;
    }
    float tiltComp = 1.0f / maxf(up.y, 0.5f);
    float lift = d.mass * GRAVITY * collective * tiltComp * v.rotor * v.rotor;
    if (v.rotor < 0.6f) lift *= v.rotor;  // needs spin-up
    b.force += up * lift;
    // attitude control
    v3 lw = rb_dir_to_local(&b, b.angVel);
    v3 fwd = rb_dir_to_world(&b, V3(0, 0, -1));
    v3 right = rb_dir_to_world(&b, V3(1, 0, 0));
    float pitch = asinf(clampf(fwd.y, -1, 1));       // nose up positive
    float roll = asinf(clampf(-right.y, -1, 1));     // right wing down positive
    float tPitch = -v.inPitch * 0.42f, tRoll = v.inRoll * 0.45f;
    float kp = 5.0f, kd = 3.2f;
    v3 tq;
    tq.x = ((tPitch - pitch) * kp - lw.x * kd);
    tq.z = (-(tRoll - roll) * kp - lw.z * kd);
    tq.y = (-v.inYaw * 1.6f - lw.y) * 2.6f;
    v3 I = V3(1.0f / b.invInertiaLocal.x, 1.0f / b.invInertiaLocal.y, 1.0f / b.invInertiaLocal.z);
    tq = V3(tq.x * I.x, tq.y * I.y, tq.z * I.z) * v.rotor;
    b.torque += rb_dir_to_world(&b, tq);
    // drag
    b.force += -b.vel * (d.mass * 0.045f) - b.vel * (speed * 2.2f);
    // weathervane yaw into the travel direction at speed
    float vs = dot(b.vel, right);
    b.torque += up * (-vs * d.mass * 0.25f * saturate(speed / 30.0f));
    v.rpm = v.rotor * (4000 + v.inLift * 800);
    // rotor downwash dust/spray
    float agl = b.pos.y - maxf(terrain_height(b.pos.x, b.pos.z), 0.0f);
    if (v.rotor > 0.7f && agl < 18.0f && rng_chance(&g_prng, 0.5f)) {
        float a = rng_range(&g_prng, 0, TAU);
        v3 gp = V3(b.pos.x + cosf(a) * 6, 0, b.pos.z + sinf(a) * 6);
        float gh = terrain_height(gp.x, gp.z);
        if (gh < 0.2f) spawn_spray(V3(gp.x, wave_height(gp.x, gp.z), gp.z), V3(cosf(a), 0.3f, sinf(a)) * 7.0f, 1.0f, 1.0f);
        else spawn_smoke(V3(gp.x, gh + 0.3f, gp.z), V3(cosf(a), 0.2f, sinf(a)) * 8.0f, 1.5f, 1.2f, V3(0.75f, 0.68f, 0.55f), 0.35f);
    }
}

// ---------------------------------------------------------------------
//  Plane
// ---------------------------------------------------------------------
static void plane_forces(Vehicle& v, float dt) {
    const VehicleDef& d = vdef(&v);
    RigidBody& b = v.rb;
    bool engineOn = v.driver >= 0 && !v.wrecked;
    // throttle level controlled by inLift (+ up / - down)
    v.throttleLevel = clampf(v.throttleLevel + v.inLift * dt * 0.6f, 0.0f, 1.0f);
    if (!engineOn) v.throttleLevel = move_towards(v.throttleLevel, 0, dt * 0.5f);
    v.rotor = approach_exp(v.rotor, engineOn ? 0.25f + v.throttleLevel * 0.75f : 0.0f, 2.0f, dt);
    v.rotorAngle += v.rotor * 60.0f * dt;
    v3 fwd = rb_dir_to_world(&b, V3(0, 0, -1));
    v3 up = rb_dir_to_world(&b, V3(0, 1, 0));
    v3 right = rb_dir_to_world(&b, V3(1, 0, 0));
    float speed = len(b.vel);
    v.speedKmh = speed * 3.6f;
    // thrust
    b.force += fwd * (d.thrust * v.throttleLevel * (engineOn ? 1.0f : 0.0f));
    if (speed > 1.0f) {
        v3 vd = b.vel / speed;
        float vf = dot(b.vel, fwd), vu = dot(b.vel, up), vs = dot(b.vel, right);
        float aoa = atan2f(-vu, maxf(vf, 0.1f));
        float rho = 1.225f;
        float q = 0.5f * rho * speed * speed;
        float cl;
        float absA = fabsf(aoa);
        if (absA < d.stallAoA) cl = d.cl0 + d.cla * aoa;
        else cl = (d.cl0 + d.cla * d.stallAoA * signf(aoa)) * maxf(0.25f, 1.0f - (absA - d.stallAoA) * 3.0f);
        v3 liftDir = norm(up - vd * dot(up, vd));
        float L = q * d.wingArea * cl;
        float cd = d.cd0 + 0.045f * cl * cl;
        float D = q * d.wingArea * cd;
        b.force += liftDir * L - vd * D;
        // sideslip force (fuselage + fin)
        b.force += -right * (vs * q * 0.06f * d.wingArea / 16.0f) * 2.0f;
        // controls: authority scales with dynamic pressure
        float auth = clampf(q / 1300.0f, 0.0f, 1.6f);
        v3 lw = rb_dir_to_local(&b, b.angVel);
        v3 I = V3(1.0f / b.invInertiaLocal.x, 1.0f / b.invInertiaLocal.y, 1.0f / b.invInertiaLocal.z);
        float pitchRate = v.inPitch * 1.1f;
        float rollRate = v.inRoll * 2.4f;
        float yawRate = v.inYaw * 0.5f;
        v3 tq;
        tq.x = ((-pitchRate - lw.x) * 4.0f) * auth;
        tq.z = ((-rollRate - lw.z) * 4.0f) * auth;
        tq.y = ((-yawRate - lw.y) * 3.0f) * auth;
        // stability: nose follows velocity
        tq.x += -aoa * 2.2f * auth;
        float beta = atan2f(vs, maxf(vf, 0.1f));
        tq.y += -beta * 2.5f * auth;
        // coordinated turn helper: bank produces yaw
        tq.y += right.y * 0.6f * auth;
        // arcade assists: wings level and gentle nose-to-horizon when the stick is centred
        if (fabsf(v.inRoll) < 0.1f) tq.z += -right.y * 2.6f * auth * (fabsf(right.y) < 0.9f ? 1.0f : 0.3f);
        if (fabsf(v.inPitch) < 0.1f) tq.x += -fwd.y * 0.6f * auth;
        b.torque += rb_dir_to_world(&b, V3(tq.x * I.x, tq.y * I.y, tq.z * I.z));
    }
    // ground handling via wheels (nose wheel steering on yaw input)
    v.inSteer = v.inYaw;
    car_forces(v, dt);
    v.rpm = 900 + v.rotor * 5200;
    if (v.type == VT_JET && v.throttleLevel > 0.6f && rng_chance(&g_prng, 0.6f)) {
        v3 ex = rb_local_to_world(&b, V3(0, 1.45f - d.comY, 5.6f));
        spawn_fire(ex, b.vel - fwd * 30.0f, 0.6f, 0.15f);
    }
}

// ---------------------------------------------------------------------
//  Collisions
// ---------------------------------------------------------------------
static void vehicle_damage(Vehicle& v, float amount);
static void prop_knock(int prop, v3 hitVel);

static void vehicle_world_collide(Vehicle& v, int vi) {
    const VehicleDef& d = vdef(&v);
    RigidBody& b = v.rb;
    static int ids[128];
    v3 mn = b.pos - V3(6, 6, 6), mx = b.pos + V3(6, 6, 6);
    if (d.cls == VC_PLANE) { mn = b.pos - V3(8, 6, 8); mx = b.pos + V3(8, 6, 8); }
    int n = world_query(mn, mx, ids, 128);
    float maxImpulse = 0;
    v3 impactPt = b.pos;
    for (int s = 0; s < d.nSph; s++) {
        v3 lc = V3(d.sph[s].x, d.sph[s].y, d.sph[s].z);
        float r = d.sph[s].w;
        v3 c = rb_local_to_world(&b, lc);
        // terrain
        float h = terrain_height(c.x, c.z);
        if (c.y - r < h + 0.5f) {
            v3 tn = terrain_normal(c.x, c.z);
            float dd = dot(c - V3(c.x, h, c.z), tn);
            float pen = r - dd;
            if (pen > 0) {
                float j = rb_contact(&b, c - tn * r, tn, pen, 0.15f, 0.55f);
                if (j > maxImpulse) { maxImpulse = j; impactPt = c - tn * r; }
            }
        }
        for (int k = 0; k < n; k++) {
            const Collider& col = W.cols[ids[k]];
            v3 cn;
            float pen;
            if (!collide_sphere(col, c, r, &cn, &pen)) continue;
            if (col.flags & COLF_PROP) {
                v3 vp = rb_point_vel(&b, c);
                if (len(flat(vp)) > 3.5f || d.mass > 1800) {
                    prop_knock(col.prop, vp);
                    b.vel *= 0.985f;
                    continue;
                }
            }
            float e = (col.flags & COLF_BUILDING) ? 0.25f : 0.2f;
            float j = rb_contact(&b, c - cn * (r - pen), cn, pen, e, 0.35f);
            if (j > maxImpulse) { maxImpulse = j; impactPt = c - cn * r; }
        }
    }
    v.lastImpulse = maxImpulse;
    if (maxImpulse > 0) {
        float dv = maxImpulse * b.invMass;
        if (dv > 4.0f) {
            vehicle_damage(v, (dv - 4.0f) * 45.0f);
            if (v.impactTimer <= 0) {
                v.impactTimer = 0.25f;
                for (int i = 0; i < (int)minf(dv * 2, 20); i++) spawn_spark(impactPt, rng_unit(&g_prng) * rng_range(&g_prng, 3, 9) + V3(0, 3, 0));
                audio_crash(impactPt, saturate(dv / 20.0f));
            }
        }
    }
    (void)vi;
}

static void vehicle_pair_collide(Vehicle& a, Vehicle& b) {
    const VehicleDef& da = vdef(&a);
    const VehicleDef& db = vdef(&b);
    float ra = len(da.halfExt) + 0.5f, rbb = len(db.halfExt) + 0.5f;
    if (dist2(a.rb.pos, b.rb.pos) > sqr(ra + rbb)) return;
    float maxJ = 0;
    v3 pt = a.rb.pos;
    for (int i = 0; i < da.nSph; i++) {
        v3 ca = rb_local_to_world(&a.rb, V3(da.sph[i].x, da.sph[i].y, da.sph[i].z));
        for (int k = 0; k < db.nSph; k++) {
            v3 cb = rb_local_to_world(&b.rb, V3(db.sph[k].x, db.sph[k].y, db.sph[k].z));
            float rsum = da.sph[i].w + db.sph[k].w;
            v3 dlt = ca - cb;
            float d2 = len2(dlt);
            if (d2 >= rsum * rsum || d2 < 1e-8f) continue;
            float dd = sqrtf(d2);
            v3 n = dlt / dd;
            v3 p = cb + n * db.sph[k].w;
            if (b.sleeping) { b.sleeping = false; b.sleepTimer = 0; }
            if (a.sleeping) { a.sleeping = false; a.sleepTimer = 0; }
            float j = rb_contact_pair(&a.rb, &b.rb, p, n, rsum - dd, 0.2f, 0.3f);
            if (j > maxJ) { maxJ = j; pt = p; }
        }
    }
    if (maxJ > 0) {
        float dva = maxJ * a.rb.invMass, dvb = maxJ * b.rb.invMass;
        if (dva > 4.0f) vehicle_damage(a, (dva - 4.0f) * 40.0f);
        if (dvb > 4.0f) vehicle_damage(b, (dvb - 4.0f) * 40.0f);
        if ((dva > 3.0f || dvb > 3.0f) && a.impactTimer <= 0) {
            a.impactTimer = 0.25f;
            for (int i = 0; i < 10; i++) spawn_spark(pt, rng_unit(&g_prng) * 6.0f + V3(0, 2, 0));
            audio_crash(pt, saturate(maxf(dva, dvb) / 20.0f));
        }
        on_vehicle_hit_vehicle((int)(&a - g_veh), (int)(&b - g_veh), maxf(dva, dvb));
    }
}

static void vehicle_explode(Vehicle& v);

static void vehicle_damage(Vehicle& v, float amount) {
    if (v.wrecked) return;
    v.health -= amount;
    if (v.health <= 0) {
        v.health = 0;
        if (v.burnTime <= 0) v.burnTime = 0.01f;
    }
}

// ---------------------------------------------------------------------
//  Per-step update
// ---------------------------------------------------------------------
static void vehicle_step(Vehicle& v, int vi, float dt) {
    const VehicleDef& d = vdef(&v);
    v.prevPos = v.rb.pos;
    v.prevRot = v.rb.rot;
    if (v.impactTimer > 0) v.impactTimer -= dt;
    // sleeping parked vehicles
    if (v.sleeping) return;
    switch (d.cls) {
        case VC_CAR: car_forces(v, dt); break;
        case VC_BOAT: boat_forces(v, dt); break;
        case VC_HELI: heli_forces(v, dt); break;
        case VC_PLANE: plane_forces(v, dt); break;
    }
    // cars that fall in water: buoyancy-lite + heavy drag (they sink slowly)
    if (d.cls != VC_BOAT) {
        float wh = 0.0f;
        float depth = wh - (v.rb.pos.y - d.comY * 0.5f);
        if (depth > 0 && terrain_height(v.rb.pos.x, v.rb.pos.z) < -0.2f) {
            v.submerged = saturate(depth);
            v.rb.force += V3(0, d.mass * GRAVITY * 0.85f * saturate(depth), 0);
            v.rb.force += -v.rb.vel * (d.mass * 1.5f * saturate(depth));
            v.rb.angVel *= 1.0f / (1.0f + 2.0f * dt);
            if (depth > 1.2f && d.cls == VC_CAR) vehicle_damage(v, 60.0f * dt);
        } else v.submerged = 0;
    }
    float linDamp = 0.02f, angDamp = d.cls == VC_CAR ? 0.25f : 0.5f;
    rb_integrate(&v.rb, dt, linDamp, angDamp);
    vehicle_world_collide(v, vi);
    // keep inside the world
    v.rb.pos.x = clampf(v.rb.pos.x, -WORLD_HALF * 2.5f, WORLD_HALF * 2.5f);
    v.rb.pos.z = clampf(v.rb.pos.z, -WORLD_HALF * 2.5f, WORLD_HALF * 2.5f);
    if (v.rb.pos.y < -60) { v.rb.pos.y = -60; v.rb.vel = V3(0, 0, 0); }
    // fire & explosion
    if (v.burnTime > 0) {
        v.burnTime += dt;
        v3 eng = rb_local_to_world(&v.rb, V3(0, 0.3f, d.cls == VC_CAR ? -d.halfExt.z * 0.6f : 0));
        if (rng_chance(&g_prng, 0.5f)) spawn_fire(eng + rng_unit(&g_prng) * 0.4f, V3(0, 2, 0), 0.9f, 0.5f);
        if (rng_chance(&g_prng, 0.3f)) spawn_smoke(eng, V3(0, 3, 0), 1.2f, 3.0f, V3(0.1f, 0.1f, 0.1f), 0.7f);
        if (v.burnTime > 4.5f && !v.wrecked) vehicle_explode(v);
    } else if (v.health < 350 && !v.wrecked && rng_chance(&g_prng, 0.15f)) {
        v3 eng = rb_local_to_world(&v.rb, V3(0, 0.4f, d.cls == VC_CAR ? -d.halfExt.z * 0.65f : 0));
        spawn_smoke(eng, V3(0, 2, 0) + v.rb.vel * 0.5f, 0.6f, 1.8f, V3(0.3f, 0.3f, 0.3f) * (v.health / 350.0f), 0.5f);
    }
    // tire smoke
    if (d.cls == VC_CAR) {
        for (int i = 0; i < 4; i++) {
            if (!v.wheelContact[i] || v.wheelSlip[i] < 0.5f) continue;
            if (rng_chance(&g_prng, saturate((v.wheelSlip[i] - 0.4f) * 0.3f) * 0.4f)) {
                float grip = surface_grip(v.wheelHit[i]);
                v3 col = grip < 0.9f ? V3(0.62f, 0.55f, 0.42f) : V3(0.85f, 0.85f, 0.85f);
                spawn_smoke(v.wheelHit[i] + V3(0, 0.2f, 0), v.rb.vel * 0.2f + V3(0, 0.6f, 0), 0.9f, 1.6f, col, 0.35f);
            }
        }
    }
    // sleep test
    if (v.driver < 0 && len2(v.rb.vel) < 0.02f && len2(v.rb.angVel) < 0.02f && v.burnTime <= 0) {
        v.sleepTimer += dt;
        if (v.sleepTimer > 1.5f) {
            v.sleeping = true;
            v.rb.vel = V3(0, 0, 0);
            v.rb.angVel = V3(0, 0, 0);
        }
    } else v.sleepTimer = 0;
}

static void vehicles_physics(float dt) {
    for (int i = 0; i < MAX_VEHICLES; i++)
        if (g_veh[i].active) vehicle_step(g_veh[i], i, dt);
    for (int i = 0; i < MAX_VEHICLES; i++) {
        if (!g_veh[i].active) continue;
        for (int k = i + 1; k < MAX_VEHICLES; k++) {
            if (!g_veh[k].active) continue;
            if (g_veh[i].sleeping && g_veh[k].sleeping) continue;
            vehicle_pair_collide(g_veh[i], g_veh[k]);
        }
    }
}

static bool vehicle_upside_down(const Vehicle& v) { return qup(v.rb.rot).y < 0.2f; }

static void vehicle_flip_upright(Vehicle& v) {
    v3 f = qforward(v.rb.rot);
    float yaw = atan2f(-f.x, -f.z);
    v.rb.rot = qyaw(yaw);
    v.rb.R = m3_from_quat(v.rb.rot);
    v.rb.pos.y += 1.2f;
    v.rb.angVel = V3(0, 0, 0);
    v.rb.vel = V3(0, 0, 0);
}

// ---------------------------------------------------------------------
//  Rendering
// ---------------------------------------------------------------------
static void vehicle_render(const Vehicle& v, float alpha, bool night) {
    const VehicleDef& d = vdef(&v);
    v3 pos = lerp(v.prevPos, v.rb.pos, alpha);
    quat rot = qnlerp(v.prevRot, v.rb.rot, alpha);
    if (d.bike) rot = rot * qaxis(V3(0, 0, 1), -v.lean);
    m3 R = m3_from_quat(rot);
    v3 meshOff = V3(0, -d.comY, 0);
    v3 bodyPos = pos + m3_mul(R, meshOff);
    v3 col = hex3(v.color);
    if (v.wrecked) col = V3(0.08f, 0.07f, 0.07f);
    int flags = 0;
    if (night || v.type == VT_POLICE) flags |= (night ? 1 : 0);
    if (v.driver >= 0 && (v.inBrake > 0.1f && dot(v.rb.vel, qforward(rot)) > 0.5f)) flags |= 2;
    if (v.siren) flags |= 4;
    if (v.type == VT_JET && v.throttleLevel > 0.5f) flags |= 2;
    if (v.blink == -1) flags |= 8;
    else if (v.blink == 1) flags |= 16;
    else if (v.blink == 2) flags |= 32;
    if (d.cls == VC_PLANE || d.cls == VC_HELI) flags |= 4;  // nav lights blink
    if (v.wrecked) flags = 0;
    else flags |= 64;   // tint only the paint
    dyn_add(MESH_VEH0 + v.type, inst_make(bodyPos, rot, V3(1, 1, 1), V4(col, 1), V4(0, 0, 0, (float)flags)));
    // wheels
    for (int i = 0; i < d.nWheels; i++) {
        if (d.bike && (i == 1 || i == 3)) continue;   // two wheels, centered
        float ext = d.suspLen - (v.wheelContact[i] ? v.wheelComp[i] : 0.0f);
        v3 lp = d.wheelPos[i] + V3(0, -ext, 0);
        if (d.bike) lp.x = 0;
        v3 wp = pos + m3_mul(R, lp);
        float sa = d.steerWheel[i] ? v.steer : 0.0f;
        quat q = rot * qyaw(-sa) * qaxis(V3(1, 0, 0), -v.wheelRot[i]);
        float side = d.wheelPos[i].x < 0 ? -1.0f : 1.0f;
        (void)side;
        dyn_add(MESH_WHEEL, inst_make(wp, q, V3(d.bike ? 0.13f : d.wheelW, d.wheelR, d.wheelR), V4(1, 1, 1, 1), V4(0, 0, 0, 0)));
    }
    if (d.cls == VC_HELI) {
        v3 rp = pos + m3_mul(R, V3(0, 2.75f, -0.2f) + meshOff);
        dyn_add(MESH_ROTOR, inst_make(rp, rot * qyaw(v.rotorAngle), V3(1, 1, 1), V4(1, 1, 1, 1), V4(0, 0, 0, 0)));
        v3 tp = pos + m3_mul(R, V3(0.25f, 1.95f, 5.75f) + meshOff);
        dyn_add(MESH_TAILROTOR, inst_make(tp, rot * qaxis(V3(1, 0, 0), v.rotorAngle * 3.0f), V3(1, 1, 1), V4(1, 1, 1, 1), V4(0, 0, 0, 0)));
    }
    if (v.type == VT_PLANE) {
        v3 pp = pos + m3_mul(R, V3(0, 1.28f, -3.5f) + meshOff);
        dyn_add(MESH_PROPELLER, inst_make(pp, rot * qaxis(V3(0, 0, 1), v.rotorAngle), V3(1, 1, 1), V4(1, 1, 1, 1), V4(0, 0, 0, 0)));
    }
    // light flares
    if (night && !v.wrecked && d.cls == VC_CAR) {
        v3 f = m3_mul(R, V3(0, 0, -1));
        for (int s = -1; s <= 1; s += 2) {
            v3 hp = pos + m3_mul(R, V3(s * (d.halfExt.x - 0.3f), 0.15f, -d.halfExt.z - 0.05f));
            sprite_add(hp, 0.55f, V4(1.0f, 0.92f, 0.8f, 1.2f), 2);
            v3 tp = pos + m3_mul(R, V3(s * (d.halfExt.x - 0.28f), 0.25f, d.halfExt.z + 0.05f));
            sprite_add(tp, 0.35f, V4(1.0f, 0.1f, 0.05f, (flags & 2) ? 1.5f : 0.6f), 2);
        }
        // headlight pool on the ground
        v3 gp = pos + f * 9.0f;
        gp.y = terrain_height(gp.x, gp.z) + 0.3f;
        sprite_add(gp, 6.0f, V4(0.5f, 0.45f, 0.35f, 0.25f), 2);
    }
    if (v.siren) {
        float ph = fract_f(g_frame.camPos.w * 2.2f);
        v3 top = pos + m3_mul(R, V3(0, 1.0f, 0.1f));
        v3 rgt = m3_mul(R, V3(1, 0, 0));
        sprite_add(top - rgt * 0.35f, ph < 0.5f ? 1.6f : 0.6f, V4(1.0f, 0.1f, 0.1f, ph < 0.5f ? 2.0f : 0.4f), 2);
        sprite_add(top + rgt * 0.35f, ph >= 0.5f ? 1.6f : 0.6f, V4(0.15f, 0.3f, 1.0f, ph >= 0.5f ? 2.0f : 0.4f), 2);
    }
}
