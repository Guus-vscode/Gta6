// =====================================================================
//  NEON PALMS - particles.cpp
//  CPU particles rendered as camera facing sprites (smoke, fire, sparks,
//  water spray, dust, rain).
// =====================================================================

enum ParticleType { PT_SMOKE = 0, PT_FIRE = 1, PT_FLARE = 2, PT_SPRAY = 3 };

struct Particle {
    v3 p, v;
    float life, maxLife;
    float size0, size1;
    v4 col0, col1;
    int type;
    float rot, rotV;
    float drag, grav;
};

#define MAX_PARTICLES 6000
static Particle g_part[MAX_PARTICLES];
static int g_partCount;
static Rng g_prng = {0x1234567};

static Particle* particle_new() {
    if (g_partCount >= MAX_PARTICLES) return 0;
    Particle* p = &g_part[g_partCount++];
    memset(p, 0, sizeof(*p));
    p->rot = rng_range(&g_prng, 0, TAU);
    return p;
}

static void spawn_smoke(v3 p, v3 v, float size, float life, v3 color, float alpha) {
    Particle* q = particle_new();
    if (!q) return;
    q->p = p; q->v = v;
    q->life = q->maxLife = life * rng_range(&g_prng, 0.7f, 1.3f);
    q->size0 = size * 0.5f; q->size1 = size * 2.2f;
    q->col0 = V4(color, alpha); q->col1 = V4(color * 1.1f, 0.0f);
    q->type = PT_SMOKE;
    q->rotV = rng_range(&g_prng, -0.6f, 0.6f);
    q->drag = 1.2f; q->grav = -0.6f;
}
static void spawn_fire(v3 p, v3 v, float size, float life) {
    Particle* q = particle_new();
    if (!q) return;
    q->p = p; q->v = v;
    q->life = q->maxLife = life * rng_range(&g_prng, 0.7f, 1.3f);
    q->size0 = size; q->size1 = size * 0.3f;
    q->col0 = V4(4.0f, 1.8f, 0.5f, 1.0f); q->col1 = V4(2.0f, 0.3f, 0.05f, 0.0f);
    q->type = PT_FIRE;
    q->rotV = rng_range(&g_prng, -2, 2);
    q->drag = 1.5f; q->grav = -3.0f;
}
static void spawn_spark(v3 p, v3 v) {
    Particle* q = particle_new();
    if (!q) return;
    q->p = p; q->v = v;
    q->life = q->maxLife = rng_range(&g_prng, 0.25f, 0.6f);
    q->size0 = 0.12f; q->size1 = 0.04f;
    q->col0 = V4(6.0f, 4.0f, 1.5f, 1.0f); q->col1 = V4(3.0f, 0.8f, 0.1f, 0.0f);
    q->type = PT_FIRE;
    q->drag = 0.4f; q->grav = 9.81f;
}
static void spawn_spray(v3 p, v3 v, float size, float life) {
    Particle* q = particle_new();
    if (!q) return;
    q->p = p; q->v = v;
    q->life = q->maxLife = life * rng_range(&g_prng, 0.7f, 1.3f);
    q->size0 = size * 0.6f; q->size1 = size * 1.8f;
    q->col0 = V4(0.95f, 0.97f, 1.0f, 0.8f); q->col1 = V4(1, 1, 1, 0);
    q->type = PT_SPRAY;
    q->drag = 0.8f; q->grav = 9.81f;
}

static void spawn_explosion(v3 p, float scale) {
    for (int i = 0; i < 40; i++) {
        v3 d = rng_unit(&g_prng);
        d.y = fabsf(d.y) * 0.8f + 0.2f;
        spawn_fire(p + d * (rng_f(&g_prng) * 1.5f * scale), d * rng_range(&g_prng, 4, 14) * scale, rng_range(&g_prng, 1.5f, 3.5f) * scale, rng_range(&g_prng, 0.4f, 1.0f));
    }
    for (int i = 0; i < 30; i++) {
        v3 d = rng_unit(&g_prng);
        d.y = fabsf(d.y);
        spawn_smoke(p + d * 2.0f * scale, d * rng_range(&g_prng, 2, 6) * scale + V3(0, 3, 0), rng_range(&g_prng, 2.5f, 5.0f) * scale, rng_range(&g_prng, 3, 6), V3(0.12f, 0.11f, 0.10f), 0.85f);
    }
    for (int i = 0; i < 40; i++) {
        v3 d = rng_unit(&g_prng);
        d.y = fabsf(d.y) + 0.3f;
        spawn_spark(p, d * rng_range(&g_prng, 8, 25));
    }
}

static void particles_update(float dt) {
    for (int i = 0; i < g_partCount;) {
        Particle& q = g_part[i];
        q.life -= dt;
        if (q.life <= 0) {
            g_part[i] = g_part[--g_partCount];
            continue;
        }
        q.v.y -= q.grav * dt;
        q.v *= 1.0f / (1.0f + q.drag * dt);
        q.p += q.v * dt;
        q.rot += q.rotV * dt;
        if (q.type == PT_FIRE && q.grav > 0) {
            float h = terrain_height(q.p.x, q.p.z);
            if (q.p.y < h) { q.p.y = h; q.v.y = -q.v.y * 0.4f; q.v.x *= 0.6f; q.v.z *= 0.6f; }
        }
        if (q.type == PT_SPRAY && q.p.y < -0.5f) q.life = 0;
        i++;
    }
}

static void particles_render(v3 cam) {
    for (int i = 0; i < g_partCount; i++) {
        Particle& q = g_part[i];
        float t = 1.0f - q.life / q.maxLife;
        float size = lerpf(q.size0, q.size1, t);
        v4 c = V4(lerpf(q.col0.x, q.col1.x, t), lerpf(q.col0.y, q.col1.y, t), lerpf(q.col0.z, q.col1.z, t), lerpf(q.col0.w, q.col1.w, t));
        if (q.type == PT_SMOKE) c.w *= smoothstepf(0.0f, 0.15f, t);
        if (dist2(q.p, cam) > 600.0f * 600.0f) continue;
        sprite_add(q.p, size, c, q.type, q.rot, 0);
    }
}
