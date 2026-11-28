// =====================================================================
//  NEON PALMS - physics.cpp
//  Small rigid body engine: sphere-set bodies vs heightfield, static
//  boxes/cylinders and each other; impulse based contacts with friction.
//  Also: Gerstner wave height on the CPU (matches the water shader).
// =====================================================================

#define GRAVITY 9.81f
#define PHYS_DT (1.0f / 120.0f)

struct RigidBody {
    v3 pos;
    quat rot;
    v3 vel;
    v3 angVel;
    float mass, invMass;
    v3 invInertiaLocal;   // diagonal
    m3 R;                 // cached rotation matrix
    v3 force, torque;
};

static void rb_init(RigidBody* b, float mass, v3 halfExt) {
    memset(b, 0, sizeof(*b));
    b->rot = qidentity();
    b->mass = mass;
    b->invMass = 1.0f / mass;
    // solid box inertia
    float x2 = sqr(halfExt.x * 2), y2 = sqr(halfExt.y * 2), z2 = sqr(halfExt.z * 2);
    v3 I = V3(mass * (y2 + z2) / 12.0f, mass * (x2 + z2) / 12.0f, mass * (x2 + y2) / 12.0f);
    b->invInertiaLocal = V3(1.0f / I.x, 1.0f / I.y, 1.0f / I.z);
    b->R = m3_identity();
}

static inline v3 rb_inv_inertia_mul(const RigidBody* b, v3 v) {
    // I_world^-1 v = R * Iinv_local * R^T * v
    v3 l = m3_mul_t(b->R, v);
    l = V3(l.x * b->invInertiaLocal.x, l.y * b->invInertiaLocal.y, l.z * b->invInertiaLocal.z);
    return m3_mul(b->R, l);
}
static inline v3 rb_point_vel(const RigidBody* b, v3 p) { return b->vel + cross(b->angVel, p - b->pos); }
static inline void rb_add_force_at(RigidBody* b, v3 f, v3 p) {
    b->force += f;
    b->torque += cross(p - b->pos, f);
}
static inline void rb_apply_impulse(RigidBody* b, v3 j, v3 p) {
    b->vel += j * b->invMass;
    b->angVel += rb_inv_inertia_mul(b, cross(p - b->pos, j));
}
static inline v3 rb_local_to_world(const RigidBody* b, v3 l) { return b->pos + m3_mul(b->R, l); }
static inline v3 rb_dir_to_world(const RigidBody* b, v3 l) { return m3_mul(b->R, l); }
static inline v3 rb_dir_to_local(const RigidBody* b, v3 w) { return m3_mul_t(b->R, w); }

static void rb_integrate(RigidBody* b, float dt, float linDamp, float angDamp) {
    b->vel += (b->force * b->invMass + V3(0, -GRAVITY, 0)) * dt;
    b->angVel += rb_inv_inertia_mul(b, b->torque) * dt;
    b->vel *= 1.0f / (1.0f + linDamp * dt);
    b->angVel *= 1.0f / (1.0f + angDamp * dt);
    // clamp crazy spins
    float w2 = len2(b->angVel);
    if (w2 > 400.0f) b->angVel *= 20.0f / sqrtf(w2);
    b->pos += b->vel * dt;
    b->rot = qintegrate(b->rot, b->angVel, dt);
    b->R = m3_from_quat(b->rot);
    b->force = V3(0, 0, 0);
    b->torque = V3(0, 0, 0);
}

// resolve a contact of body b at point p with normal n (pointing toward b), penetration depth
// returns the normal impulse magnitude
static float rb_contact(RigidBody* b, v3 p, v3 n, float depth, float restitution, float friction, v3 otherVel = V3(0, 0, 0)) {
    v3 r = p - b->pos;
    v3 vrel = rb_point_vel(b, p) - otherVel;
    float vn = dot(vrel, n);
    float jn = 0;
    if (vn < 0) {
        v3 rn = cross(r, n);
        float k = b->invMass + dot(n, cross(rb_inv_inertia_mul(b, rn), r));
        float e = vn < -1.5f ? restitution : 0.0f;
        jn = -(1.0f + e) * vn / k;
        rb_apply_impulse(b, n * jn, p);
        // friction
        vrel = rb_point_vel(b, p) - otherVel;
        v3 vt = vrel - n * dot(vrel, n);
        float vtl = len(vt);
        if (vtl > 1e-4f) {
            v3 t = vt / vtl;
            v3 rt = cross(r, t);
            float kt = b->invMass + dot(t, cross(rb_inv_inertia_mul(b, rt), r));
            float jt = minf(vtl / kt, friction * jn);
            rb_apply_impulse(b, t * -jt, p);
        }
    }
    // positional correction (translation only)
    float slop = 0.01f;
    if (depth > slop) b->pos += n * ((depth - slop) * 0.6f);
    return jn;
}

// contact between two bodies
static float rb_contact_pair(RigidBody* a, RigidBody* b, v3 p, v3 n, float depth, float restitution, float friction) {
    // n points from b to a
    v3 ra = p - a->pos, rb = p - b->pos;
    v3 vrel = rb_point_vel(a, p) - rb_point_vel(b, p);
    float vn = dot(vrel, n);
    float jn = 0;
    if (vn < 0) {
        float k = a->invMass + b->invMass + dot(n, cross(rb_inv_inertia_mul(a, cross(ra, n)), ra)) + dot(n, cross(rb_inv_inertia_mul(b, cross(rb, n)), rb));
        jn = -(1.0f + restitution) * vn / k;
        rb_apply_impulse(a, n * jn, p);
        rb_apply_impulse(b, n * -jn, p);
        vrel = rb_point_vel(a, p) - rb_point_vel(b, p);
        v3 vt = vrel - n * dot(vrel, n);
        float vtl = len(vt);
        if (vtl > 1e-4f) {
            v3 t = vt / vtl;
            float kt = a->invMass + b->invMass + dot(t, cross(rb_inv_inertia_mul(a, cross(ra, t)), ra)) + dot(t, cross(rb_inv_inertia_mul(b, cross(rb, t)), rb));
            float jt = minf(vtl / kt, friction * jn);
            rb_apply_impulse(a, t * -jt, p);
            rb_apply_impulse(b, t * jt, p);
        }
    }
    float slop = 0.01f;
    if (depth > slop) {
        float tot = a->invMass + b->invMass;
        a->pos += n * ((depth - slop) * 0.6f * a->invMass / tot);
        b->pos -= n * ((depth - slop) * 0.6f * b->invMass / tot);
    }
    return jn;
}

// ---------------------------------------------------------------------
//  Waves (CPU copy of the GLSL gerstner function)
// ---------------------------------------------------------------------
static const float WAVES_CPU[6][4] = {
    {-0.94f, 0.34f, 42.0f, 0.30f}, {-0.77f, -0.64f, 23.0f, 0.17f}, {-0.99f, 0.12f, 14.0f, 0.10f},
    {-0.50f, 0.86f, 9.0f, 0.055f}, {-0.86f, -0.50f, 5.3f, 0.032f}, {0.20f, -0.98f, 3.1f, 0.018f}};
static float g_waveScale = 1.0f;
static float g_waveTime = 0;

static float wave_amp_at(float x, float z) {
    float th = terrain_height(x, z);
    float depth = maxf(-th, 0.0f);
    return g_waveScale * lerpf(0.35f, 1.0f, smoothstepf(0.0f, 6.0f, depth));
}
static float wave_height(float x, float z) {
    float amp = wave_amp_at(x, z);
    float h = 0;
    // one fixed-point iteration to account for horizontal displacement
    float px = x, pz = z;
    for (int it = 0; it < 2; it++) {
        float dx = 0, dz = 0;
        h = 0;
        for (int i = 0; i < 6; i++) {
            float Dx = WAVES_CPU[i][0], Dz = WAVES_CPU[i][1], L = WAVES_CPU[i][2], A = WAVES_CPU[i][3] * amp;
            float k = TAU / L, w = sqrtf(9.81f * k);
            float ph = k * (Dx * px + Dz * pz) - w * g_waveTime;
            float qa = 0.42f * amp / (k * 6.0f);
            dx += qa * Dx * cosf(ph);
            dz += qa * Dz * cosf(ph);
            h += A * sinf(ph);
        }
        px = x - dx;
        pz = z - dz;
    }
    return h;
}
