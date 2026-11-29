// =====================================================================
//  NEON PALMS - audio.cpp
//  Software mixer with fully procedural sound: sample-free sound effects,
//  synthesized engine voices (car/boat/heli/plane/jet), ambience, and a
//  generative radio (synthwave / lo-fi / eurodance stations).
// =====================================================================

#define AUDIO_RATE 44100
#if defined(_MSC_VER)
#define ATOMIC_LOAD(p) (*(volatile int*)(p))
#define ATOMIC_STORE(p, v) (*(volatile int*)(p) = (v))
#else
#define ATOMIC_LOAD(p) __atomic_load_n((p), __ATOMIC_ACQUIRE)
#define ATOMIC_STORE(p, v) __atomic_store_n((p), (v), __ATOMIC_RELEASE)
#endif

// SoundId lives in assets.cpp (needed earlier by the weapon table)

struct SoundBuf { float* data; int len; };
static SoundBuf g_snd[SND_COUNT];

// --- events: game thread -> audio thread ---
struct AudioEvent { int sound; float vol, pan, pitch; };
#define EVQ 128
static AudioEvent g_evq[EVQ];
static int g_evHead, g_evTail;

// --- continuous state written by the game thread ---
enum EngineKind { ENG_CAR, ENG_SPORTS, ENG_BOAT, ENG_HELI, ENG_PROP, ENG_JET, ENG_BIG };
struct EngineVoice { int active; int kind; float rpm, load, vol, pan, pitch; };
#define MAX_ENGINE_VOICES 8
struct AudioShared {
    EngineVoice eng[MAX_ENGINE_VOICES];
    float wind, waves, city, rain, siren, sirenPan, hornVol, hornPan;
    float radioVol;
    int station;
    float master, sfxVol, musicVol, ambVol;
    float underwater;
    float slowmo;
};
static AudioShared g_as;

// ---------------------------------------------------------------------
//  DSP helpers
// ---------------------------------------------------------------------
static u32 g_noiseState = 0x12345678;
static inline float noisef() {
    g_noiseState ^= g_noiseState << 13;
    g_noiseState ^= g_noiseState >> 17;
    g_noiseState ^= g_noiseState << 5;
    return (float)(g_noiseState & 0xFFFFFF) / 8388608.0f - 1.0f;
}
static inline float polyblep(float t, float dt) {
    if (t < dt) { t /= dt; return t + t - t * t - 1.0f; }
    if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
    return 0.0f;
}
static inline float osc_saw(float ph, float dt) { return 2.0f * ph - 1.0f - polyblep(ph, dt); }
static inline float osc_square(float ph, float dt, float pw = 0.5f) {
    float v = ph < pw ? 1.0f : -1.0f;
    v += polyblep(ph, dt);
    float t2 = ph + (1.0f - pw);
    if (t2 >= 1.0f) t2 -= 1.0f;
    v -= polyblep(t2, dt);
    return v;
}
static inline float note_freq(float midi) { return 440.0f * powf(2.0f, (midi - 69.0f) / 12.0f); }

struct OnePole { float z; };
static inline float lp1(OnePole* f, float x, float a) { f->z += (x - f->z) * a; return f->z; }
static inline float lp_coef(float hz) { return 1.0f - expf(-TAU * hz / AUDIO_RATE); }

struct SVF { float ic1, ic2; };
static inline float svf_lp(SVF* s, float x, float cutoff, float res) {
    float g = tanf(PI * clampf(cutoff, 20.0f, AUDIO_RATE * 0.45f) / AUDIO_RATE);
    float k = 2.0f - 2.0f * res;
    float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
    float v3_ = x - s->ic2;
    float v1 = a1 * s->ic1 + a2 * v3_;
    float v2 = s->ic2 + a2 * s->ic1 + a3 * v3_;
    s->ic1 = 2 * v1 - s->ic1;
    s->ic2 = 2 * v2 - s->ic2;
    return v2;
}

// ---------------------------------------------------------------------
//  Sound effect synthesis (done once at startup)
// ---------------------------------------------------------------------
static float* snd_alloc(int id, float seconds) {
    g_snd[id].len = (int)(seconds * AUDIO_RATE);
    g_snd[id].data = (float*)calloc(g_snd[id].len, sizeof(float));
    return g_snd[id].data;
}

static void synth_sounds() {
    // crash: noisy metallic burst + low thud
    {
        float* d = snd_alloc(SND_CRASH, 0.9f);
        OnePole lp = {0}, lp2 = {0};
        float ph = 0;
        for (int i = 0; i < g_snd[SND_CRASH].len; i++) {
            float t = (float)i / AUDIO_RATE;
            float n = noisef();
            float body = lp1(&lp, n, lp_coef(900)) * expf(-t * 7.0f) * 2.2f;
            float metal = (n - lp1(&lp2, n, lp_coef(3000))) * expf(-t * 12.0f) * 0.6f;
            ph += (60.0f + 40.0f * expf(-t * 20.0f)) / AUDIO_RATE;
            float thud = sinf(ph * TAU) * expf(-t * 9.0f) * 0.9f;
            float ring = sinf(t * TAU * 1240.0f) * sinf(t * TAU * 1730.0f) * expf(-t * 6.0f) * 0.15f;
            d[i] = (body + metal + thud + ring) * 0.7f;
        }
    }
    {
        float* d = snd_alloc(SND_CRASH_SMALL, 0.3f);
        OnePole lp = {0};
        for (int i = 0; i < g_snd[SND_CRASH_SMALL].len; i++) {
            float t = (float)i / AUDIO_RATE;
            d[i] = lp1(&lp, noisef(), lp_coef(1500)) * expf(-t * 18.0f) * 1.6f + sinf(t * TAU * 90) * expf(-t * 25.0f) * 0.5f;
        }
    }
    // explosion
    {
        float* d = snd_alloc(SND_EXPLOSION, 3.0f);
        OnePole a = {0}, b = {0};
        float ph = 0;
        for (int i = 0; i < g_snd[SND_EXPLOSION].len; i++) {
            float t = (float)i / AUDIO_RATE;
            float n = noisef();
            float rumble = lp1(&a, n, lp_coef(220)) * 4.0f * expf(-t * 1.6f);
            float crack = lp1(&b, n, lp_coef(3500)) * expf(-t * 14.0f) * 1.4f;
            ph += (45.0f * expf(-t * 2.0f) + 25.0f) / AUDIO_RATE;
            float boom = sinf(ph * TAU) * expf(-t * 2.5f) * 1.2f;
            d[i] = clampf((rumble + crack + boom) * 0.8f, -1.2f, 1.2f);
        }
    }
    // gunshot
    {
        float* d = snd_alloc(SND_GUNSHOT, 0.5f);
        OnePole a = {0};
        for (int i = 0; i < g_snd[SND_GUNSHOT].len; i++) {
            float t = (float)i / AUDIO_RATE;
            float n = noisef();
            d[i] = (n * expf(-t * 60.0f) * 1.2f + lp1(&a, n, lp_coef(700)) * expf(-t * 9.0f) * 1.5f + sinf(t * TAU * 140) * expf(-t * 30)) * 0.8f;
        }
    }
    // horn (loop-friendly 0.5 s)
    {
        float* d = snd_alloc(SND_HORN, 0.5f);
        float p1 = 0, p2 = 0;
        for (int i = 0; i < g_snd[SND_HORN].len; i++) {
            p1 += 392.0f / AUDIO_RATE; if (p1 >= 1) p1 -= 1;
            p2 += 494.0f / AUDIO_RATE; if (p2 >= 1) p2 -= 1;
            d[i] = (osc_square(p1, 392.0f / AUDIO_RATE) + osc_square(p2, 494.0f / AUDIO_RATE)) * 0.18f;
        }
    }
    // splash
    {
        float* d = snd_alloc(SND_SPLASH, 1.2f);
        OnePole a = {0};
        for (int i = 0; i < g_snd[SND_SPLASH].len; i++) {
            float t = (float)i / AUDIO_RATE;
            float n = noisef();
            float env = (1.0f - expf(-t * 60.0f)) * expf(-t * 3.5f);
            d[i] = (n - lp1(&a, n, lp_coef(400))) * env * 0.9f;
        }
    }
    // pickup chime
    {
        float* d = snd_alloc(SND_PICKUP, 0.7f);
        float notes[4] = {84, 88, 91, 96};
        for (int i = 0; i < g_snd[SND_PICKUP].len; i++) {
            float t = (float)i / AUDIO_RATE;
            int k = mini((int)(t / 0.07f), 3);
            float tt = t - k * 0.07f;
            float f = note_freq(notes[k]);
            d[i] = (sinf(t * TAU * f) + 0.3f * sinf(t * TAU * f * 2)) * expf(-tt * 5.0f) * 0.35f;
        }
    }
    {
        float* d = snd_alloc(SND_BLIP, 0.08f);
        for (int i = 0; i < g_snd[SND_BLIP].len; i++) {
            float t = (float)i / AUDIO_RATE;
            d[i] = sinf(t * TAU * 1200) * expf(-t * 50) * 0.3f;
        }
    }
    {
        float* d = snd_alloc(SND_PUNCH, 0.25f);
        OnePole a = {0};
        for (int i = 0; i < g_snd[SND_PUNCH].len; i++) {
            float t = (float)i / AUDIO_RATE;
            d[i] = (lp1(&a, noisef(), lp_coef(600)) * 2.0f + sinf(t * TAU * (110 - t * 200))) * expf(-t * 22) * 0.8f;
        }
    }
    {
        float* d = snd_alloc(SND_THUNDER, 4.0f);
        OnePole a = {0}, b = {0};
        for (int i = 0; i < g_snd[SND_THUNDER].len; i++) {
            float t = (float)i / AUDIO_RATE;
            float n = noisef();
            float env = (1.0f - expf(-t * 8.0f)) * expf(-t * 0.9f) * (0.7f + 0.3f * sinf(t * 7.0f) * sinf(t * 2.3f));
            d[i] = (lp1(&a, n, lp_coef(160)) * 5.0f + lp1(&b, n, lp_coef(900)) * expf(-t * 5) * 1.5f) * env;
        }
    }
    {
        float* d = snd_alloc(SND_STEP, 0.08f);
        OnePole a = {0};
        for (int i = 0; i < g_snd[SND_STEP].len; i++) {
            float t = (float)i / AUDIO_RATE;
            d[i] = lp1(&a, noisef(), lp_coef(1800)) * expf(-t * 70) * 0.5f;
        }
    }
    {
        float* d = snd_alloc(SND_DOOR, 0.3f);
        OnePole a = {0};
        for (int i = 0; i < g_snd[SND_DOOR].len; i++) {
            float t = (float)i / AUDIO_RATE;
            d[i] = (lp1(&a, noisef(), lp_coef(500)) * 2.0f + sinf(t * TAU * 70) * 0.6f) * expf(-t * 25);
        }
    }
    {
        float* d = snd_alloc(SND_WHOOSH, 0.6f);
        SVF s = {0, 0};
        for (int i = 0; i < g_snd[SND_WHOOSH].len; i++) {
            float t = (float)i / AUDIO_RATE;
            float env = sinf(PI * t / 0.6f);
            d[i] = svf_lp(&s, noisef(), 300 + 2500 * env, 0.6f) * env * 0.6f;
        }
    }
    // jingle (mission passed) and fail
    {
        float* d = snd_alloc(SND_JINGLE, 2.2f);
        float seq[8] = {72, 76, 79, 84, 79, 84, 88, 91};
        for (int i = 0; i < g_snd[SND_JINGLE].len; i++) {
            float t = (float)i / AUDIO_RATE;
            int k = mini((int)(t / 0.13f), 7);
            float tt = t - k * 0.13f;
            float f = note_freq(seq[k]);
            float ph = fract_f(t * f);
            float v = osc_saw(ph, f / AUDIO_RATE) * 0.25f + sinf(t * TAU * f * 0.5f) * 0.3f;
            float env = k == 7 ? expf(-tt * 1.5f) : expf(-tt * 6.0f);
            d[i] = v * env * 0.5f;
        }
    }
    {
        float* d = snd_alloc(SND_FAIL, 1.5f);
        float seq[4] = {67, 63, 60, 55};
        for (int i = 0; i < g_snd[SND_FAIL].len; i++) {
            float t = (float)i / AUDIO_RATE;
            int k = mini((int)(t / 0.25f), 3);
            float tt = t - k * 0.25f;
            float f = note_freq(seq[k]);
            d[i] = osc_square(fract_f(t * f), f / AUDIO_RATE) * expf(-tt * (k == 3 ? 2.0f : 5.0f)) * 0.18f;
        }
    }
    // shotgun: wide noise blast with a deep body
    {
        float* d = snd_alloc(SND_SHOTGUN, 0.8f);
        OnePole a = {0}, b = {0};
        for (int i = 0; i < g_snd[SND_SHOTGUN].len; i++) {
            float t = (float)i / AUDIO_RATE;
            float n = noisef();
            d[i] = clampf((n * expf(-t * 40.0f) * 1.4f + lp1(&a, n, lp_coef(450)) * expf(-t * 6.0f) * 2.6f +
                           lp1(&b, n, lp_coef(2000)) * expf(-t * 18.0f) + sinf(t * TAU * (90 - t * 60)) * expf(-t * 14)) * 0.75f, -1.2f, 1.2f);
        }
    }
    // rifle: sharp crack with a short tail
    {
        float* d = snd_alloc(SND_RIFLE, 0.45f);
        OnePole a = {0};
        for (int i = 0; i < g_snd[SND_RIFLE].len; i++) {
            float t = (float)i / AUDIO_RATE;
            float n = noisef();
            d[i] = (n * expf(-t * 90.0f) * 1.5f + lp1(&a, n, lp_coef(1100)) * expf(-t * 12.0f) * 1.3f + sinf(t * TAU * 180) * expf(-t * 40)) * 0.75f;
        }
    }
    // sniper: huge crack + long echo
    {
        float* d = snd_alloc(SND_SNIPER, 1.6f);
        OnePole a = {0}, b = {0};
        for (int i = 0; i < g_snd[SND_SNIPER].len; i++) {
            float t = (float)i / AUDIO_RATE;
            float n = noisef();
            float echo = t > 0.25f ? lp1(&b, n, lp_coef(600)) * expf(-(t - 0.25f) * 3.0f) * 0.9f : 0.0f;
            d[i] = clampf((n * expf(-t * 70.0f) * 2.0f + lp1(&a, n, lp_coef(800)) * expf(-t * 7.0f) * 2.2f + echo) * 0.7f, -1.2f, 1.2f);
        }
    }
    // reload: two metallic clicks
    {
        float* d = snd_alloc(SND_RELOAD, 0.6f);
        for (int i = 0; i < g_snd[SND_RELOAD].len; i++) {
            float t = (float)i / AUDIO_RATE;
            float c1 = t < 0.1f ? (noisef() * 0.6f + sinf(t * TAU * 2400)) * expf(-t * 80) : 0.0f;
            float t2 = t - 0.38f;
            float c2 = t2 > 0 ? (noisef() * 0.8f + sinf(t2 * TAU * 1800) + sinf(t2 * TAU * 3100) * 0.5f) * expf(-t2 * 60) : 0.0f;
            d[i] = (c1 + c2) * 0.35f;
        }
    }
    {
        float* d = snd_alloc(SND_CLICK, 0.06f);
        for (int i = 0; i < g_snd[SND_CLICK].len; i++) {
            float t = (float)i / AUDIO_RATE;
            d[i] = (noisef() * 0.5f + sinf(t * TAU * 2800)) * expf(-t * 120) * 0.3f;
        }
    }
    {
        float* d = snd_alloc(SND_BOUNCE, 0.15f);
        for (int i = 0; i < g_snd[SND_BOUNCE].len; i++) {
            float t = (float)i / AUDIO_RATE;
            d[i] = (sinf(t * TAU * 900) + sinf(t * TAU * 1430) * 0.6f + noisef() * 0.3f) * expf(-t * 45) * 0.4f;
        }
    }
    // talk: a short vowel-like syllable (formants), pitched per speaker at play time
    {
        float* d = snd_alloc(SND_TALK, 0.11f);
        float ph = 0;
        SVF f1 = {0, 0};
        for (int i = 0; i < g_snd[SND_TALK].len; i++) {
            float t = (float)i / AUDIO_RATE;
            float f = 180.0f + 30.0f * sinf(t * 40.0f);
            ph += f / AUDIO_RATE;
            if (ph >= 1) ph -= 1;
            float src = osc_saw(ph, f / AUDIO_RATE);
            float env = sinf(PI * t / 0.11f);
            d[i] = svf_lp(&f1, src, 900 + 700 * sinf(t * 30.0f), 0.75f) * env * 0.35f;
        }
    }
    {
        float* d = snd_alloc(SND_CASH, 0.5f);
        for (int i = 0; i < g_snd[SND_CASH].len; i++) {
            float t = (float)i / AUDIO_RATE;
            float k = t < 0.08f ? 0 : 1;
            float f = k == 0 ? 1318.5f : 1760.0f;
            float tt = t - k * 0.08f;
            d[i] = (sinf(t * TAU * f) + 0.5f * sinf(t * TAU * f * 2.01f) + noisef() * 0.15f * expf(-tt * 40)) * expf(-tt * 9) * 0.28f;
        }
    }
    {
        float* d = snd_alloc(SND_SWOOSH_UI, 0.35f);
        SVF s = {0, 0};
        for (int i = 0; i < g_snd[SND_SWOOSH_UI].len; i++) {
            float t = (float)i / AUDIO_RATE;
            float env = sinf(PI * t / 0.35f);
            d[i] = svf_lp(&s, noisef(), 600 + 5000 * (t / 0.35f), 0.5f) * env * 0.35f;
        }
    }
    {
        float* d = snd_alloc(SND_CHECKPOINT, 0.35f);
        for (int i = 0; i < g_snd[SND_CHECKPOINT].len; i++) {
            float t = (float)i / AUDIO_RATE;
            float f = t < 0.1f ? 1046.5f : 1568.0f;
            d[i] = (sinf(t * TAU * f) + 0.4f * sinf(t * TAU * f * 3)) * expf(-fmodf(t, 0.1f) * 8 - t * 4) * 0.3f;
        }
    }
}

// ---------------------------------------------------------------------
//  One-shot voices
// ---------------------------------------------------------------------
struct Voice { int sound; double pos; float vol, pan, pitch; bool active; };
#define MAX_VOICES 48
static Voice g_voices[MAX_VOICES];

static void voice_start(const AudioEvent& e) {
    int slot = -1;
    for (int i = 0; i < MAX_VOICES; i++) if (!g_voices[i].active) { slot = i; break; }
    if (slot < 0) {
        // steal the most advanced voice
        double best = -1;
        for (int i = 0; i < MAX_VOICES; i++) if (g_voices[i].pos > best) { best = g_voices[i].pos; slot = i; }
    }
    Voice& v = g_voices[slot];
    v.sound = e.sound;
    v.pos = 0;
    v.vol = e.vol;
    v.pan = e.pan;
    v.pitch = e.pitch;
    v.active = true;
}

// ---------------------------------------------------------------------
//  Engine voices (synthesized)
// ---------------------------------------------------------------------
struct EngineSynth { float ph, ph2, ph3, rpm, vol, pan, pitch; OnePole lp, lp2; SVF svf; float pulsePh; };
static EngineSynth g_engSynth[MAX_ENGINE_VOICES];

static void engine_sample(EngineSynth& s, const EngineVoice& ev, float* l, float* r) {
    s.rpm += (ev.rpm - s.rpm) * 0.0008f;
    s.vol += (ev.vol - s.vol) * 0.002f;
    s.pan += (ev.pan - s.pan) * 0.002f;
    s.pitch += (ev.pitch - s.pitch) * 0.002f;
    if (s.vol < 0.0005f) return;
    float out = 0;
    float pitch = s.pitch;
    switch (ev.kind) {
        case ENG_CAR:
        case ENG_SPORTS:
        case ENG_BIG: {
            float cyl = ev.kind == ENG_SPORTS ? 4.0f : (ev.kind == ENG_BIG ? 3.0f : 3.0f);
            float f = s.rpm / 60.0f * cyl * 0.5f * pitch;
            float dt = f / AUDIO_RATE;
            s.ph += dt; if (s.ph >= 1) s.ph -= 1;
            s.ph2 += dt * 0.5f; if (s.ph2 >= 1) s.ph2 -= 1;
            float saw = osc_saw(s.ph, dt);
            float sub = osc_saw(s.ph2, dt * 0.5f);
            float n = noisef() * (0.15f + ev.load * 0.25f);
            float raw = saw * 0.6f + sub * 0.5f + n;
            float cutoff = 300.0f + s.rpm * (ev.kind == ENG_SPORTS ? 0.5f : 0.3f) + ev.load * 900.0f;
            out = svf_lp(&s.svf, raw, cutoff, 0.35f) * (0.5f + ev.load * 0.5f);
        } break;
        case ENG_BOAT: {
            float f = s.rpm / 60.0f * 2.0f * pitch;
            float dt = f / AUDIO_RATE;
            s.ph += dt; if (s.ph >= 1) s.ph -= 1;
            float raw = osc_square(s.ph, dt, 0.3f) * 0.5f + osc_saw(fract_f(s.ph * 2.01f), dt * 2) * 0.3f + noisef() * 0.2f;
            out = svf_lp(&s.svf, raw, 500 + s.rpm * 0.35f, 0.3f) * 0.8f;
        } break;
        case ENG_HELI: {
            float bpf = 17.0f * (s.rpm / 4000.0f) * pitch;
            s.pulsePh += bpf / AUDIO_RATE; if (s.pulsePh >= 1) s.pulsePh -= 1;
            float pulse = expf(-s.pulsePh * 9.0f);
            float n = lp1(&s.lp, noisef(), lp_coef(700)) * 3.0f;
            float thump = n * (0.25f + pulse * 1.2f) + sinf(s.pulsePh * TAU) * pulse * 0.6f;
            float tf = 1800.0f * pitch * (s.rpm / 4000.0f);
            s.ph += tf / AUDIO_RATE; if (s.ph >= 1) s.ph -= 1;
            float whine = sinf(s.ph * TAU) * 0.06f;
            out = (thump + whine) * 0.9f;
        } break;
        case ENG_PROP: {
            float f = s.rpm / 60.0f * 2.0f * pitch;
            float dt = f / AUDIO_RATE;
            s.ph += dt; if (s.ph >= 1) s.ph -= 1;
            float raw = osc_saw(s.ph, dt) * 0.6f + osc_square(fract_f(s.ph * 0.5f), dt * 0.5f) * 0.4f + noisef() * 0.15f;
            out = svf_lp(&s.svf, raw, 600 + s.rpm * 0.3f, 0.4f) * 0.8f;
        } break;
        case ENG_JET: {
            float n = noisef();
            float roar = lp1(&s.lp, n, lp_coef(300 + s.rpm * 0.12f)) * 2.5f;
            float hiss = (n - lp1(&s.lp2, n, lp_coef(2000))) * 0.25f * ev.load;
            float tf = (2000 + s.rpm * 0.6f) * pitch;
            s.ph += tf / AUDIO_RATE; if (s.ph >= 1) s.ph -= 1;
            out = roar + hiss + sinf(s.ph * TAU) * 0.05f;
        } break;
    }
    out *= s.vol;
    float pl = sqrtf(0.5f * (1.0f - s.pan)), pr = sqrtf(0.5f * (1.0f + s.pan));
    *l += out * pl;
    *r += out * pr;
}

// ---------------------------------------------------------------------
//  Generative radio
// ---------------------------------------------------------------------
struct RadioSong {
    float bpm;
    int root;          // midi
    int scale[7];
    int prog[4];       // chord degrees
    int arpPat[16];
    int melody[32];
    float swing;
    int style;         // 0 synthwave, 1 lofi, 2 dance
    u32 seed;
};

struct Radio {
    RadioSong song;
    double t;           // seconds into song
    double songLen;
    int lastStep;
    // instrument state
    float kickEnv, kickPh, snareEnv, hatEnv, bassEnv, arpEnv, leadEnv, clapEnv;
    float bassPh, arpPh, leadPh, padPh[8];
    float bassNote, arpNote, leadNote;
    float padNotes[4];
    float sidechain;
    SVF bassF, padF, arpF, leadF;
    OnePole hatHP, crackle;
    float* delayL;
    float* delayR;
    int delayLen, delayPos;
    float comb[4][2400];
    int combPos[4];
    float combLp[4];
    int station;
    float stationFade;
};
static Radio g_radio;

static const int SCALE_MINOR[7] = {0, 2, 3, 5, 7, 8, 10};
static const int SCALE_DORIAN[7] = {0, 2, 3, 5, 7, 9, 10};
static const int SCALE_MAJOR[7] = {0, 2, 4, 5, 7, 9, 11};

static void radio_new_song(int station) {
    RadioSong& s = g_radio.song;
    static u32 seedCounter = 1234;
    seedCounter = hash_u32(seedCounter + (u32)station * 977);
    Rng r = rng_make(seedCounter);
    s.seed = seedCounter;
    s.style = station;
    const int* sc = SCALE_MINOR;
    static const int progMinor[6][4] = {{0, 5, 2, 6}, {0, 3, 5, 4}, {5, 6, 0, 0}, {0, 6, 5, 6}, {0, 2, 5, 4}, {3, 4, 0, 0}};
    static const int progLofi[5][4] = {{1, 4, 0, 5}, {0, 5, 1, 4}, {3, 2, 1, 0}, {5, 4, 1, 0}, {0, 3, 1, 4}};
    if (station == 0) {
        s.bpm = rng_range(&r, 96, 112);
        s.root = 45 + rng_int(&r, 7);
        sc = SCALE_MINOR;
        memcpy(s.prog, progMinor[rng_int(&r, 6)], sizeof(s.prog));
        s.swing = 0;
    } else if (station == 1) {
        s.bpm = rng_range(&r, 76, 88);
        s.root = 48 + rng_int(&r, 7);
        sc = rng_chance(&r, 0.5f) ? SCALE_DORIAN : SCALE_MAJOR;
        memcpy(s.prog, progLofi[rng_int(&r, 5)], sizeof(s.prog));
        s.swing = 0.16f;
    } else {
        s.bpm = rng_range(&r, 136, 146);
        s.root = 45 + rng_int(&r, 5);
        sc = SCALE_MINOR;
        memcpy(s.prog, progMinor[rng_int(&r, 6)], sizeof(s.prog));
        s.swing = 0;
    }
    memcpy(s.scale, sc, sizeof(s.scale));
    static const int arps[4][16] = {
        {0, 1, 2, 3, 2, 1, 0, 1, 0, 1, 2, 3, 2, 1, 2, 3},
        {0, 2, 1, 3, 0, 2, 1, 3, 0, 2, 1, 3, 1, 2, 3, 2},
        {0, 0, 2, 2, 1, 1, 3, 3, 0, 2, 1, 3, 2, 1, 0, 3},
        {0, 1, 2, 3, 3, 2, 1, 0, 0, 1, 2, 3, 3, 2, 1, 0}};
    memcpy(s.arpPat, arps[rng_int(&r, 4)], sizeof(s.arpPat));
    // melody: a 2-bar motif in 8ths, -1 = rest
    int last = 4;
    for (int i = 0; i < 32; i++) {
        if (i % 2 == 1 && rng_chance(&r, 0.55f)) { s.melody[i] = -1; continue; }
        if (rng_chance(&r, 0.25f)) { s.melody[i] = -1; continue; }
        last = clampi(last + rng_int(&r, 5) - 2, 0, 9);
        s.melody[i] = last;
    }
    g_radio.t = 0;
    g_radio.songLen = 60.0 / s.bpm * 4 * 4 * (station == 2 ? 12 : 10);
    g_radio.lastStep = -1;
}

static inline float scale_note(const RadioSong& s, int degree, int octave) {
    int oct = degree / 7, d = degree % 7;
    if (d < 0) { d += 7; oct -= 1; }
    return (float)(s.root + s.scale[d] + 12 * (oct + octave));
}

static void radio_init() {
    memset(&g_radio, 0, sizeof(g_radio));
    g_radio.delayLen = (int)(AUDIO_RATE * 0.75f);
    g_radio.delayL = (float*)calloc(g_radio.delayLen, sizeof(float));
    g_radio.delayR = (float*)calloc(g_radio.delayLen, sizeof(float));
    g_radio.station = 0;
    radio_new_song(0);
}

static void radio_sample(float* outL, float* outR, int station) {
    Radio& R = g_radio;
    if (station != R.station) {
        R.station = station;
        if (station < 3) radio_new_song(station);
    }
    if (station >= 3) { *outL = *outR = 0; return; }
    RadioSong& s = R.song;
    double stepLen = 60.0 / s.bpm / 4.0;  // 16th notes
    R.t += 1.0 / AUDIO_RATE;
    if (R.t > R.songLen) radio_new_song(station);
    int step = (int)(R.t / stepLen);
    double stepT = R.t - step * stepLen;
    // swing: delay odd 16ths
    if (s.swing > 0 && (step & 1)) {
        if (stepT < stepLen * s.swing) step -= 1;
    }
    int bar = step / 16, sixteenth = step % 16;
    int chordDeg = s.prog[bar % 4];
    bool newStep = step != R.lastStep;
    if (newStep) {
        R.lastStep = step;
        int beat = sixteenth / 4;
        bool onBeat = sixteenth % 4 == 0;
        // intro/outro arrangement
        float songPos = (float)(R.t / R.songLen);
        bool drums = songPos > 0.08f && songPos < 0.94f;
        bool breakdown = songPos > 0.55f && songPos < 0.62f;
        if (s.style == 0) {
            if (drums && !breakdown && onBeat) { R.kickEnv = 1; R.kickPh = 0; R.sidechain = 1; }
            if (drums && !breakdown && (beat == 1 || beat == 3) && onBeat) R.snareEnv = 1;
            if (drums && sixteenth % 2 == 0) R.hatEnv = 0.5f;
            // pumping octave bass in 8ths
            if (sixteenth % 2 == 0 && songPos > 0.03f) { R.bassEnv = 1; R.bassNote = scale_note(s, chordDeg, -1) + ((sixteenth / 2) % 2 ? 12 : 0); }
            R.arpEnv = 1;
            int idx = s.arpPat[sixteenth];
            static const int chordTones[4] = {0, 2, 4, 7};
            R.arpNote = scale_note(s, chordDeg + chordTones[idx], 1);
            if (sixteenth % 2 == 0 && songPos > 0.3f && !breakdown) {
                int m = s.melody[(bar % 2) * 16 / 2 + sixteenth / 2];
                if (m >= 0) { R.leadEnv = 1; R.leadNote = scale_note(s, m, 2); }
            }
        } else if (s.style == 1) {
            if (drums && (sixteenth == 0 || sixteenth == 10)) { R.kickEnv = 0.9f; R.kickPh = 0; R.sidechain = 0.4f; }
            if (drums && (sixteenth == 4 || sixteenth == 12)) R.snareEnv = 0.7f;
            if (drums && sixteenth % 2 == 0) R.hatEnv = sixteenth % 4 == 2 ? 0.35f : 0.22f;
            if (sixteenth == 0 || sixteenth == 7 || sixteenth == 10) { R.bassEnv = 1; R.bassNote = scale_note(s, chordDeg, -1) + (sixteenth == 7 ? 7 : 0); }
            if (sixteenth % 4 == 0 && songPos > 0.2f) {
                int m = s.melody[(bar % 2) * 16 / 2 + sixteenth / 2];
                if (m >= 0 && (sixteenth / 4) % 2 == 0) { R.leadEnv = 0.8f; R.leadNote = scale_note(s, m, 2); }
            }
        } else {
            if (drums && onBeat) { R.kickEnv = 1; R.kickPh = 0; R.sidechain = 1; }
            if (drums && (beat == 1 || beat == 3) && onBeat) R.clapEnv = 1;
            if (drums && sixteenth % 4 == 2) R.hatEnv = 0.6f;
            if (sixteenth % 4 == 2) { R.bassEnv = 1; R.bassNote = scale_note(s, chordDeg, -1); }
            if ((sixteenth == 0 || sixteenth == 3 || sixteenth == 6 || sixteenth == 10) && songPos > 0.15f && !breakdown) {
                R.arpEnv = 1;
                R.arpNote = scale_note(s, chordDeg + (sixteenth == 6 ? 2 : 0), 1);
            }
            if (sixteenth % 2 == 0 && songPos > 0.4f) {
                int m = s.melody[(bar % 2) * 16 / 2 + sixteenth / 2];
                if (m >= 0) { R.leadEnv = 1; R.leadNote = scale_note(s, m, 2); }
            }
        }
        // pad chord
        R.padNotes[0] = scale_note(s, chordDeg, 0);
        R.padNotes[1] = scale_note(s, chordDeg + 2, 0);
        R.padNotes[2] = scale_note(s, chordDeg + 4, 0);
        R.padNotes[3] = scale_note(s, chordDeg + (s.style == 1 ? 6 : 7), 0);
    }
    float dt = 1.0f / AUDIO_RATE;
    float L = 0, Rr = 0;
    // kick
    if (R.kickEnv > 0.001f) {
        float f = 45.0f + 110.0f * R.kickEnv * R.kickEnv * R.kickEnv;
        R.kickPh += f * dt;
        float k = sinf(R.kickPh * TAU) * R.kickEnv;
        R.kickEnv *= s.style == 1 ? 0.99965f : 0.99975f;
        L += k * 0.55f; Rr += k * 0.55f;
    }
    // snare / clap
    if (R.snareEnv > 0.001f) {
        float n = noisef();
        float sn = (n * 0.7f + sinf(R.t * TAU * 185.0) * 0.4f) * R.snareEnv;
        R.snareEnv *= s.style == 0 ? 0.99955f : 0.9993f;
        L += sn * 0.22f; Rr += sn * 0.22f;
    }
    if (R.clapEnv > 0.001f) {
        float n = noisef() * R.clapEnv;
        R.clapEnv *= 0.9992f;
        L += n * 0.2f; Rr += n * 0.2f;
    }
    if (R.hatEnv > 0.001f) {
        float n = noisef();
        float hp = n - lp1(&R.hatHP, n, lp_coef(6000));
        float h = hp * R.hatEnv;
        R.hatEnv *= 0.9975f;
        L += h * 0.16f; Rr += h * 0.12f;
    }
    R.sidechain *= 0.99985f;
    float duck = 1.0f - R.sidechain * 0.6f;
    // bass
    {
        float f = note_freq(R.bassNote);
        R.bassPh += f * dt; if (R.bassPh >= 1) R.bassPh -= 1;
        float raw = s.style == 1 ? sinf(R.bassPh * TAU) + 0.2f * sinf(R.bassPh * TAU * 2) : osc_saw(R.bassPh, f * dt);
        float cutoff = s.style == 1 ? 600.0f : 200.0f + 1600.0f * R.bassEnv;
        float b = svf_lp(&R.bassF, raw, cutoff, 0.3f) * (0.35f + 0.65f * R.bassEnv);
        R.bassEnv *= s.style == 0 ? 0.99985f : 0.9999f;
        L += b * 0.32f * duck; Rr += b * 0.32f * duck;
    }
    // pad
    {
        float pad = 0;
        for (int i = 0; i < 4; i++) {
            float f = note_freq(R.padNotes[i]);
            for (int dtn = 0; dtn < 2; dtn++) {
                float ff = f * (dtn ? 1.004f : 0.996f);
                float& ph = R.padPh[i * 2 + dtn];
                ph += ff * dt; if (ph >= 1) ph -= 1;
                pad += s.style == 1 ? sinf(ph * TAU) * 0.8f + sinf(ph * TAU * 2.0f) * 0.15f : osc_saw(ph, ff * dt);
            }
        }
        float cut = s.style == 1 ? 1200.0f : (s.style == 2 ? 2600.0f : 1400.0f + 400.0f * sinf((float)R.t * 0.4f));
        pad = svf_lp(&R.padF, pad, cut, 0.2f) * 0.045f;
        if (s.style == 1) pad *= 0.8f + 0.2f * sinf((float)R.t * TAU * 4.0f);
        L += pad * duck; Rr += pad * duck;
    }
    // arp
    if (R.arpEnv > 0.001f) {
        float f = note_freq(R.arpNote);
        R.arpPh += f * dt; if (R.arpPh >= 1) R.arpPh -= 1;
        float raw = s.style == 2 ? osc_saw(R.arpPh, f * dt) + osc_saw(fract_f(R.arpPh * 1.01f), f * dt) : osc_square(R.arpPh, f * dt, 0.35f);
        float a = svf_lp(&R.arpF, raw, 900 + 3500 * R.arpEnv, 0.25f) * R.arpEnv;
        R.arpEnv *= s.style == 2 ? 0.99965f : 0.9994f;
        L += a * 0.07f; Rr += a * 0.05f;
    }
    // lead
    if (R.leadEnv > 0.001f) {
        float f = note_freq(R.leadNote) * (1.0f + 0.004f * sinf((float)R.t * TAU * 5.5f));
        R.leadPh += f * dt; if (R.leadPh >= 1) R.leadPh -= 1;
        float raw = s.style == 1 ? sinf(R.leadPh * TAU) + 0.3f * sinf(R.leadPh * TAU * 3) : osc_saw(R.leadPh, f * dt) * 0.6f + osc_square(R.leadPh, f * dt) * 0.4f;
        float le = svf_lp(&R.leadF, raw, 2200, 0.2f) * R.leadEnv;
        R.leadEnv *= s.style == 1 ? 0.99988f : 0.99992f;
        L += le * 0.06f; Rr += le * 0.07f;
    }
    // vinyl crackle for lofi
    if (s.style == 1) {
        float c = noisef();
        if (c > 0.9985f) { L += 0.08f; Rr += 0.06f; }
        float hiss = lp1(&R.crackle, noisef(), lp_coef(3000)) * 0.012f;
        L += hiss; Rr += hiss;
    }
    // ping-pong delay
    int dp = R.delayPos;
    int dlen = (int)(60.0f / s.bpm * 0.75f * AUDIO_RATE);
    if (dlen >= R.delayLen) dlen = R.delayLen - 1;
    int rp = (dp - dlen + R.delayLen) % R.delayLen;
    float dl = R.delayL[rp], dr = R.delayR[rp];
    R.delayL[dp] = L * 0.35f + dr * 0.38f;
    R.delayR[dp] = Rr * 0.35f + dl * 0.38f;
    R.delayPos = (dp + 1) % R.delayLen;
    L += dl * 0.5f;
    Rr += dr * 0.5f;
    // small comb reverb
    static const int combLen[4] = {1557, 1617, 1491, 1422};
    float rv = 0;
    float in = (L + Rr) * 0.5f;
    for (int i = 0; i < 4; i++) {
        float y = R.comb[i][R.combPos[i]];
        R.combLp[i] += (y - R.combLp[i]) * 0.4f;
        R.comb[i][R.combPos[i]] = in + R.combLp[i] * 0.78f;
        R.combPos[i] = (R.combPos[i] + 1) % combLen[i];
        rv += y;
    }
    L += rv * 0.06f;
    Rr += rv * 0.06f;
    *outL = L;
    *outR = Rr;
}

// ---------------------------------------------------------------------
//  Ambience
// ---------------------------------------------------------------------
struct Ambience { OnePole windLp, waveLp, waveLp2, cityLp, rainLp; float wavePh, sirenPh, sirenLfo, hornPh1, hornPh2, sirenVol, hornV; };
static Ambience g_amb;

static void ambience_sample(float* l, float* r) {
    float n1 = noisef(), n2 = noisef();
    float wind = lp1(&g_amb.windLp, n1, lp_coef(250 + g_as.wind * 900)) * g_as.wind * 1.6f;
    g_amb.wavePh += 0.11f / AUDIO_RATE;
    if (g_amb.wavePh >= 1) g_amb.wavePh -= 1;
    float surge = 0.45f + 0.55f * powf(0.5f + 0.5f * sinf(g_amb.wavePh * TAU), 3.0f);
    float waves = lp1(&g_amb.waveLp, n2, lp_coef(500)) * surge * g_as.waves * 1.5f;
    float city = lp1(&g_amb.cityLp, noisef(), lp_coef(180)) * g_as.city * 0.8f;
    float rain = (noisef() - lp1(&g_amb.rainLp, noisef(), lp_coef(1500))) * g_as.rain * 0.25f;
    *l += wind + waves * 0.9f + city + rain;
    *r += wind * 0.9f + waves + city + rain;
    // siren (wail)
    g_amb.sirenVol += (g_as.siren - g_amb.sirenVol) * 0.001f;
    if (g_amb.sirenVol > 0.001f) {
        g_amb.sirenLfo += 0.22f / AUDIO_RATE;
        if (g_amb.sirenLfo >= 1) g_amb.sirenLfo -= 1;
        float f = 650.0f + 450.0f * (0.5f + 0.5f * sinf(g_amb.sirenLfo * TAU));
        g_amb.sirenPh += f / AUDIO_RATE;
        if (g_amb.sirenPh >= 1) g_amb.sirenPh -= 1;
        float s = osc_square(g_amb.sirenPh, f / AUDIO_RATE, 0.5f) * 0.12f + sinf(g_amb.sirenPh * TAU) * 0.15f;
        s *= g_amb.sirenVol;
        float pan = g_as.sirenPan;
        *l += s * sqrtf(0.5f * (1 - pan));
        *r += s * sqrtf(0.5f * (1 + pan));
    }
    g_amb.hornV += (g_as.hornVol - g_amb.hornV) * 0.004f;
    if (g_amb.hornV > 0.001f) {
        g_amb.hornPh1 += 392.0f / AUDIO_RATE; if (g_amb.hornPh1 >= 1) g_amb.hornPh1 -= 1;
        g_amb.hornPh2 += 494.0f / AUDIO_RATE; if (g_amb.hornPh2 >= 1) g_amb.hornPh2 -= 1;
        float h = (osc_square(g_amb.hornPh1, 392.0f / AUDIO_RATE) + osc_square(g_amb.hornPh2, 494.0f / AUDIO_RATE)) * 0.12f * g_amb.hornV;
        float pan = g_as.hornPan;
        *l += h * sqrtf(0.5f * (1 - pan));
        *r += h * sqrtf(0.5f * (1 + pan));
    }
}

// ---------------------------------------------------------------------
//  Main callback
// ---------------------------------------------------------------------
static OnePole g_uwL, g_uwR;
static float g_radioFade;

static void audio_callback(float* out, int frames) {
    // drain events
    int head = ATOMIC_LOAD(&g_evHead);
    while (g_evTail != head) {
        voice_start(g_evq[g_evTail]);
        g_evTail = (g_evTail + 1) % EVQ;
    }
    float master = g_as.master, sfx = g_as.sfxVol, mus = g_as.musicVol, amb = g_as.ambVol;
    for (int i = 0; i < frames; i++) {
        float l = 0, r = 0;
        for (int v = 0; v < MAX_VOICES; v++) {
            Voice& vc = g_voices[v];
            if (!vc.active) continue;
            const SoundBuf& sb = g_snd[vc.sound];
            int ip = (int)vc.pos;
            if (ip >= sb.len - 1) { vc.active = false; continue; }
            float fr = (float)(vc.pos - ip);
            float s = sb.data[ip] * (1 - fr) + sb.data[ip + 1] * fr;
            s *= vc.vol;
            l += s * sqrtf(0.5f * (1 - vc.pan));
            r += s * sqrtf(0.5f * (1 + vc.pan));
            vc.pos += vc.pitch * (1.0 - g_as.slowmo * 0.5);
        }
        for (int e = 0; e < MAX_ENGINE_VOICES; e++)
            if (g_as.eng[e].active) engine_sample(g_engSynth[e], g_as.eng[e], &l, &r);
        l *= sfx;
        r *= sfx;
        {
            float al = 0, ar = 0;
            ambience_sample(&al, &ar);
            l += al * amb;
            r += ar * amb;
        }
        g_radioFade += (g_as.radioVol - g_radioFade) * 0.0005f;
        if (g_radioFade > 0.002f || g_as.station != g_radio.station) {
            float ml, mr;
            radio_sample(&ml, &mr, g_as.station);
            l += ml * g_radioFade * mus;
            r += mr * g_radioFade * mus;
        }
        if (g_as.underwater > 0.01f) {
            float a = lp_coef(lerpf(16000.0f, 500.0f, g_as.underwater));
            l = lp1(&g_uwL, l, a);
            r = lp1(&g_uwR, r, a);
        }
        // soft clip
        l *= master;
        r *= master;
        out[i * 2 + 0] = l / (1.0f + fabsf(l) * 0.6f);
        out[i * 2 + 1] = r / (1.0f + fabsf(r) * 0.6f);
    }
}

// ---------------------------------------------------------------------
//  Game-side API
// ---------------------------------------------------------------------
static v3 g_listenerPos, g_listenerRight;
static bool g_audioOk;

static void audio_init() {
    synth_sounds();
    radio_init();
    memset(&g_as, 0, sizeof(g_as));
    g_as.master = 0.8f;
    g_as.sfxVol = 1.0f;
    g_as.ambVol = 1.0f;
    g_as.musicVol = 0.75f;
    g_as.station = 0;
    g_audioOk = plat_audio_start(audio_callback, AUDIO_RATE);
}

static void audio_play_2d(int sound, float vol, float pan = 0, float pitch = 1) {
    int next = (g_evHead + 1) % EVQ;
    if (next == ATOMIC_LOAD(&g_evTail)) return;
    g_evq[g_evHead].sound = sound;
    g_evq[g_evHead].vol = vol;
    g_evq[g_evHead].pan = clampf(pan, -1, 1);
    g_evq[g_evHead].pitch = pitch;
    ATOMIC_STORE(&g_evHead, next);
}

static void spatial(v3 p, float refDist, float* vol, float* pan) {
    v3 d = p - g_listenerPos;
    float dd = len(d);
    *vol = refDist / (refDist + maxf(dd - refDist * 0.5f, 0.0f));
    *pan = dd > 0.1f ? clampf(dot(d / dd, g_listenerRight), -1, 1) * 0.8f : 0;
}

static void audio_play_at(int sound, v3 p, float vol, float refDist = 12.0f, float pitch = 1.0f) {
    float a, pan;
    spatial(p, refDist, &a, &pan);
    if (a * vol < 0.01f) return;
    audio_play_2d(sound, vol * a, pan, pitch);
}

static void audio_crash(v3 p, float strength) {
    audio_play_at(strength > 0.35f ? SND_CRASH : SND_CRASH_SMALL, p, 0.4f + strength * 0.8f, 15.0f, 0.85f + rng_f(&g_prng) * 0.3f);
}
