// =====================================================================
//  NEON PALMS - updater.cpp
//  Self-updater (like a game launcher): on start it fetches
//  bin/version.txt from the GitHub repository, and if the build number
//  there is newer it downloads the new executable, checks its size and
//  SHA-256, swaps it in for the running one and restarts the game.
// =====================================================================
#include "version.h"
#include <time.h>

#define UPDATE_BASE "https://raw.githubusercontent.com/Guus-vscode/Gta6/HEAD/bin/"
#if defined(_WIN32)
#define UPDATE_FILE "NeonPalms.exe"
#define UPDATE_KEY "windows"
#elif defined(__APPLE__) && defined(__aarch64__)
#define UPDATE_FILE "neonpalms-mac-arm64"
#define UPDATE_KEY "mac_arm64"
#elif defined(__APPLE__)
#define UPDATE_FILE "neonpalms-mac-x64"
#define UPDATE_KEY "mac_x64"
#else
#define UPDATE_FILE "neonpalms-linux"
#define UPDATE_KEY "linux"
#endif

// ---------------------------------------------------------------------
//  SHA-256 (FIPS 180-4)
// ---------------------------------------------------------------------
struct Sha256 { u32 h[8]; u8 buf[64]; u64 len; int n; };

static const u32 SHA_K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

static inline u32 rotr32(u32 x, int r) { return (x >> r) | (x << (32 - r)); }

static void sha_block(Sha256* s, const u8* b) {
    u32 w[64];
    for (int i = 0; i < 16; i++) w[i] = (u32)b[i * 4] << 24 | (u32)b[i * 4 + 1] << 16 | (u32)b[i * 4 + 2] << 8 | b[i * 4 + 3];
    for (int i = 16; i < 64; i++) {
        u32 s0 = rotr32(w[i - 15], 7) ^ rotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
        u32 s1 = rotr32(w[i - 2], 17) ^ rotr32(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    u32 a = s->h[0], bb = s->h[1], c = s->h[2], d = s->h[3], e = s->h[4], f = s->h[5], g = s->h[6], h = s->h[7];
    for (int i = 0; i < 64; i++) {
        u32 S1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
        u32 ch = (e & f) ^ (~e & g);
        u32 t1 = h + S1 + ch + SHA_K[i] + w[i];
        u32 S0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
        u32 mj = (a & bb) ^ (a & c) ^ (bb & c);
        u32 t2 = S0 + mj;
        h = g; g = f; f = e; e = d + t1; d = c; c = bb; bb = a; a = t1 + t2;
    }
    s->h[0] += a; s->h[1] += bb; s->h[2] += c; s->h[3] += d; s->h[4] += e; s->h[5] += f; s->h[6] += g; s->h[7] += h;
}
static void sha_init(Sha256* s) {
    static const u32 iv[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    memcpy(s->h, iv, sizeof(iv));
    s->len = 0;
    s->n = 0;
}
static void sha_update(Sha256* s, const u8* d, size_t n) {
    s->len += n;
    while (n > 0) {
        int take = (int)minf((float)(64 - s->n), (float)n);
        memcpy(s->buf + s->n, d, take);
        s->n += take; d += take; n -= take;
        if (s->n == 64) { sha_block(s, s->buf); s->n = 0; }
    }
}
static void sha_final(Sha256* s, char hex[65]) {
    u64 bits = s->len * 8;
    u8 pad = 0x80;
    sha_update(s, &pad, 1);
    u8 z = 0;
    while (s->n != 56) sha_update(s, &z, 1);
    u8 lenb[8];
    for (int i = 0; i < 8; i++) lenb[i] = (u8)(bits >> (56 - i * 8));
    sha_update(s, lenb, 8);
    for (int i = 0; i < 8; i++) snprintf(hex + i * 8, 9, "%08x", s->h[i]);
    hex[64] = 0;
}
static bool sha_file(const char* path, char hex[65], long long* size) {
    FILE* f = fopen(path, "rb");
    if (!f) return false;
    Sha256 s;
    sha_init(&s);
    u8 buf[16384];
    size_t n;
    long long total = 0;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) { sha_update(&s, buf, n); total += (long long)n; }
    fclose(f);
    sha_final(&s, hex);
    if (size) *size = total;
    return true;
}

// ---------------------------------------------------------------------
//  Update state (written by the worker thread, read by the game)
// ---------------------------------------------------------------------
enum UpdateState { UPD_IDLE, UPD_CHECKING, UPD_UPTODATE, UPD_DOWNLOADING, UPD_READY, UPD_INSTALLED, UPD_FAILED, UPD_OFFLINE };

struct Updater {
    volatile int state;
    volatile long long done, total;
    int remoteBuild;
    char sha[80];
    char verPath[1200], newPath[1200];
    char message[160];
    bool busy;
    float shownT;
    bool userAsked;
};
static Updater g_upd;

static bool parse_kv(const char* text, const char* key, char* out, int n) {
    size_t kl = strlen(key);
    const char* p = text;
    while (*p) {
        while (*p == ' ' || *p == '\r' || *p == '\n' || *p == '\t') p++;
        if (!strncmp(p, key, kl) && p[kl] == '=') {
            p += kl + 1;
            int i = 0;
            while (*p && *p != '\r' && *p != '\n' && i < n - 1) out[i++] = *p++;
            out[i] = 0;
            return true;
        }
        while (*p && *p != '\n') p++;
    }
    return false;
}

static const char* update_base() {
    const char* e = getenv("NEONPALMS_UPDATE_URL");   // for testing against a local server
    return (e && e[0]) ? e : UPDATE_BASE;
}

static void updater_worker(void*) {
    Updater& u = g_upd;
    u.state = UPD_CHECKING;
    char url[512];
    snprintf(url, sizeof(url), "%sversion.txt?nocache=%u", update_base(), (unsigned)time(0));
    log_msg("updater: checking %s (this is build %d)", url, NP_BUILD);
    if (!plat_download(url, u.verPath, 0)) {
        snprintf(u.message, sizeof(u.message), "Could not reach the update server");
        u.state = UPD_OFFLINE;
        u.busy = false;
        return;
    }
    char text[4096];
    memset(text, 0, sizeof(text));
    FILE* f = fopen(u.verPath, "rb");
    if (f) { fread(text, 1, sizeof(text) - 1, f); fclose(f); }
    char val[128];
    if (!parse_kv(text, "build", val, sizeof(val))) {
        snprintf(u.message, sizeof(u.message), "Update info is unreadable");
        u.state = UPD_FAILED;
        u.busy = false;
        return;
    }
    u.remoteBuild = atoi(val);
    if (u.remoteBuild <= NP_BUILD) {
        snprintf(u.message, sizeof(u.message), "Up to date (build %d)", NP_BUILD);
        u.state = UPD_UPTODATE;
        u.busy = false;
        return;
    }
    char key[64];
    snprintf(key, sizeof(key), "%s_sha256", UPDATE_KEY);
    if (!parse_kv(text, key, u.sha, sizeof(u.sha))) u.sha[0] = 0;
    snprintf(key, sizeof(key), "%s_size", UPDATE_KEY);
    u.total = parse_kv(text, key, val, sizeof(val)) ? atoll(val) : 0;
    if (u.total <= 0 || !u.sha[0]) {
        snprintf(u.message, sizeof(u.message), "Build %d is out, but not for this system yet", u.remoteBuild);
        u.state = UPD_UPTODATE;
        u.busy = false;
        return;
    }
    u.state = UPD_DOWNLOADING;
    snprintf(url, sizeof(url), "%s" UPDATE_FILE "?build=%d", update_base(), u.remoteBuild);
    log_msg("updater: downloading build %d (%lld bytes)", u.remoteBuild, (long long)u.total);
    bool ok = plat_download(url, u.newPath, &u.done);
    char hex[65];
    long long size = 0;
    if (!ok || !sha_file(u.newPath, hex, &size)) {
        snprintf(u.message, sizeof(u.message), "Download failed");
        plat_delete_file(u.newPath);
        u.state = UPD_FAILED;
        u.busy = false;
        return;
    }
    if (size != u.total || strcmp(hex, u.sha) != 0) {
        log_msg("updater: verification failed (size %lld vs %lld)", size, (long long)u.total);
        // the CDN can lag a few minutes behind a fresh upload: try again later
        snprintf(u.message, sizeof(u.message), "Downloaded file did not match, will retry later");
        plat_delete_file(u.newPath);
        u.state = UPD_FAILED;
        u.busy = false;
        return;
    }
    snprintf(u.message, sizeof(u.message), "Build %d downloaded", u.remoteBuild);
    log_msg("updater: build %d downloaded and verified", u.remoteBuild);
    u.state = UPD_READY;
    u.busy = false;
}

static void updater_start(bool userAsked) {
    Updater& u = g_upd;
    if (u.busy || u.state == UPD_READY || u.state == UPD_INSTALLED) return;
    char exe[1024];
    if (!plat_exe_path(exe, sizeof(exe))) { u.state = UPD_FAILED; snprintf(u.message, sizeof(u.message), "Cannot find the game executable"); return; }
    snprintf(u.newPath, sizeof(u.newPath), "%s.new", exe);
    snprintf(u.verPath, sizeof(u.verPath), "%sversion.txt", plat_data_dir());
    u.userAsked = userAsked;
    u.busy = true;
    u.done = 0;
    u.total = 0;
    u.shownT = 0;
    if (!plat_thread(updater_worker, 0)) { u.busy = false; u.state = UPD_FAILED; }
}

// called once at start: remove leftovers from a previous update
static void updater_cleanup() {
    char exe[1024], p[1100];
    if (!plat_exe_path(exe, sizeof(exe))) return;
    snprintf(p, sizeof(p), "%s.old", exe);
    plat_delete_file(p);
    snprintf(p, sizeof(p), "%s.new", exe);
    plat_delete_file(p);
}

// swap the files and restart (returns only on failure)
static void updater_install_and_restart(int argc, char** argv) {
    Updater& u = g_upd;
    if (u.state != UPD_READY) return;
    if (!plat_install_update(u.newPath)) {
        snprintf(u.message, sizeof(u.message), "Could not replace the game file (no write permission?)");
        u.state = UPD_FAILED;
        return;
    }
    u.state = UPD_INSTALLED;
    log_msg("updated to build %d, restarting", u.remoteBuild);
    plat_restart(argc, argv);
    snprintf(u.message, sizeof(u.message), "Update installed - please start the game again");
}

static const char* updater_status_text(char* buf, int n) {
    Updater& u = g_upd;
    switch (u.state) {
        case UPD_CHECKING: snprintf(buf, n, "Checking for updates..."); break;
        case UPD_DOWNLOADING:
            if (u.total > 0) snprintf(buf, n, "Downloading update (build %d)  %d%%", u.remoteBuild, (int)(100.0 * (double)u.done / (double)u.total));
            else snprintf(buf, n, "Downloading update (build %d)...", u.remoteBuild);
            break;
        case UPD_READY: snprintf(buf, n, "Update ready - installing..."); break;
        case UPD_IDLE: snprintf(buf, n, "Version %s (build %d)", NP_VERSION_NAME, NP_BUILD); break;
        default: snprintf(buf, n, "%s", u.message); break;
    }
    return buf;
}
