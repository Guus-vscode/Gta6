// =====================================================================
//  NEON PALMS - render_core.cpp
//  OpenGL helpers: shaders, textures, framebuffers, meshes, instancing,
//  and a CPU mesh builder for procedural geometry.
// =====================================================================

// ---------------------------------------------------------------------
//  Vertex formats
// ---------------------------------------------------------------------
struct Vtx {          // generic object vertex, 36 bytes
    v3 p;
    v3 n;
    u32 c;            // rgb albedo + a = material id
    v2 uv;
};

struct Inst {         // per-instance data, 80 bytes
    v4 r0, r1, r2;    // affine transform rows
    v4 tint;          // color multiplier (rgb), a = alpha/extra
    v4 params;        // x = material override, y = style, z = seed, w = emissive/misc
};

enum Material {
    MAT_PLAIN = 0,
    MAT_FACADE = 1,
    MAT_GLASS = 2,
    MAT_FOLIAGE = 3,
    MAT_EMISSIVE = 4,
    MAT_PAINT = 5,
    MAT_CONCRETE = 6,
    MAT_POOL = 7,
    MAT_METAL = 8,
    MAT_WOOD = 9,
    MAT_RUBBER = 10,
    MAT_SKIN = 11,
    MAT_NEON = 12,
    MAT_TRUNK = 13,
    MAT_ROOF = 14,
    MAT_LIGHT = 15,     // lamp that only glows at night
    MAT_PALMLEAF = 16,
    MAT_SAND = 17,
    MAT_CLOTH = 18,
    MAT_BRAKE = 19,     // tail lights: glow when braking (params.w)
    MAT_HEADLIGHT = 20, // glows at night (driven by params.w)
    MAT_SIREN_R = 21,
    MAT_SIREN_B = 22,
    MAT_SHADOWBLOB = 23,
    MAT_TRAFFIC = 24,   // traffic light bulb (state computed on GPU from time)
    MAT_BLINK_L = 25,   // left indicator: blinks when params.w has bit 8 (or 32 = hazards)
    MAT_BLINK_R = 26,   // right indicator: bit 16 (or 32)
    MAT_PAINT2 = 27,    // glossy paint that keeps its own colour (stripes, roofs)
};

static inline Inst inst_make(v3 p, quat q, v3 s, v4 tint, v4 params) {
    m3 R = m3_from_quat(q);
    Inst i;
    i.r0 = V4(R.m[0][0] * s.x, R.m[0][1] * s.y, R.m[0][2] * s.z, p.x);
    i.r1 = V4(R.m[1][0] * s.x, R.m[1][1] * s.y, R.m[1][2] * s.z, p.y);
    i.r2 = V4(R.m[2][0] * s.x, R.m[2][1] * s.y, R.m[2][2] * s.z, p.z);
    i.tint = tint;
    i.params = params;
    return i;
}
static inline Inst inst_from_m4(const m4& m, v4 tint, v4 params) {
    Inst i;
    i.r0 = V4(m.m[0], m.m[4], m.m[8], m.m[12]);
    i.r1 = V4(m.m[1], m.m[5], m.m[9], m.m[13]);
    i.r2 = V4(m.m[2], m.m[6], m.m[10], m.m[14]);
    i.tint = tint;
    i.params = params;
    return i;
}
static inline v3 inst_pos(const Inst& i) { return V3(i.r0.w, i.r1.w, i.r2.w); }

// ---------------------------------------------------------------------
//  Shaders
// ---------------------------------------------------------------------
static const char* g_shaderPreamble = 0;  // set by shaders.cpp
static int g_shaderErrors = 0;

static GLuint gl_compile_stage(GLenum type, const char* src, const char* name) {
    const char* srcs[3];
    int n = 0;
    srcs[n++] = "#version 330 core\n";
    srcs[n++] = g_shaderPreamble ? g_shaderPreamble : "";
    srcs[n++] = src;
    char defs[64];
    (void)defs;
    GLuint s = glCreateShader(type);
    glShaderSource(s, n, srcs, 0);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[8192];
        glGetShaderInfoLog(s, sizeof(log), 0, log);
        log_msg("Shader compile error in '%s' (%s):\n%s", name, type == GL_VERTEX_SHADER ? "vertex" : "fragment", log);
        g_shaderErrors++;
    }
    return s;
}

struct Shader {
    GLuint prog;
    const char* name;
};

static void shader_bind_samplers(GLuint prog) {
    glUseProgram(prog);
    static const char* names[] = {"uTex0", "uTex1", "uTex2", "uTex3", "uNoiseTex", "uCloudTex", "uShadowMap", "uSkyLut", "uHeightTex", "uMapTex", "uLightTex"};
    for (int i = 0; i < ARRAY_COUNT(names); i++) {
        GLint loc = glGetUniformLocation(prog, names[i]);
        if (loc >= 0) glUniform1i(loc, i);
    }
    GLuint bi = glGetUniformBlockIndex(prog, "Frame");
    if (bi != GL_INVALID_INDEX) glUniformBlockBinding(prog, bi, 0);
    glUseProgram(0);
}

static Shader shader_create(const char* name, const char* vs, const char* fs) {
    Shader sh;
    sh.name = name;
    GLuint v = gl_compile_stage(GL_VERTEX_SHADER, vs, name);
    GLuint f = gl_compile_stage(GL_FRAGMENT_SHADER, fs, name);
    sh.prog = glCreateProgram();
    glAttachShader(sh.prog, v);
    glAttachShader(sh.prog, f);
    static const char* attribs[] = {"aPos", "aNormal", "aColor", "aUV", "iRow0", "iRow1", "iRow2", "iTint", "iParams"};
    for (int i = 0; i < ARRAY_COUNT(attribs); i++) glBindAttribLocation(sh.prog, (GLuint)i, attribs[i]);
    glBindFragDataLocation(sh.prog, 0, "oColor");
    glLinkProgram(sh.prog);
    GLint ok = 0;
    glGetProgramiv(sh.prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[8192];
        glGetProgramInfoLog(sh.prog, sizeof(log), 0, log);
        log_msg("Shader link error in '%s':\n%s", name, log);
        g_shaderErrors++;
    }
    glDeleteShader(v);
    glDeleteShader(f);
    shader_bind_samplers(sh.prog);
    return sh;
}

static inline GLint uloc(const Shader& s, const char* n) { return glGetUniformLocation(s.prog, n); }
static inline void set_f(const Shader& s, const char* n, float v) { glUniform1f(uloc(s, n), v); }
static inline void set_i(const Shader& s, const char* n, int v) { glUniform1i(uloc(s, n), v); }
static inline void set_v2(const Shader& s, const char* n, float x, float y) { glUniform2f(uloc(s, n), x, y); }
static inline void set_v3(const Shader& s, const char* n, v3 v) { glUniform3f(uloc(s, n), v.x, v.y, v.z); }
static inline void set_v4(const Shader& s, const char* n, v4 v) { glUniform4f(uloc(s, n), v.x, v.y, v.z, v.w); }
static inline void set_m4(const Shader& s, const char* n, const m4& m) { glUniformMatrix4fv(uloc(s, n), 1, GL_FALSE, m.m); }

// ---------------------------------------------------------------------
//  Textures
// ---------------------------------------------------------------------
static GLuint tex_create_2d(int w, int h, GLint internalFmt, GLenum fmt, GLenum type, const void* data,
                            bool linear, bool repeat, bool mips) {
    GLuint t;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, internalFmt, w, h, 0, fmt, type, data);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, linear ? (mips ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR) : GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, linear ? GL_LINEAR : GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    if (mips) glGenerateMipmap(GL_TEXTURE_2D);
    return t;
}

static inline void tex_bind(int unit, GLuint tex) {
    glActiveTexture(GL_TEXTURE0 + unit);
    glBindTexture(GL_TEXTURE_2D, tex);
}

// ---------------------------------------------------------------------
//  Framebuffers
// ---------------------------------------------------------------------
struct RenderTarget {
    GLuint fbo;
    GLuint color;
    GLuint depth;
    int w, h;
};

static RenderTarget rt_create(int w, int h, GLint colorFmt, bool withDepth, bool linear = true) {
    RenderTarget rt;
    memset(&rt, 0, sizeof(rt));
    rt.w = w;
    rt.h = h;
    glGenFramebuffers(1, &rt.fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, rt.fbo);
    if (colorFmt) {
        GLenum type = (colorFmt == GL_RGBA8 || colorFmt == GL_RGB8 || colorFmt == GL_R8) ? GL_UNSIGNED_BYTE : GL_HALF_FLOAT;
        GLenum fmt = colorFmt == GL_R8 || colorFmt == GL_R16F || colorFmt == GL_R32F ? GL_RED : GL_RGBA;
        if (colorFmt == GL_R11F_G11F_B10F || colorFmt == GL_RGB16F || colorFmt == GL_RGB8) fmt = GL_RGB;
        rt.color = tex_create_2d(w, h, colorFmt, fmt, type, 0, linear, false, false);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, rt.color, 0);
    } else {
        glDrawBuffer(GL_NONE);
        glReadBuffer(GL_NONE);
    }
    if (withDepth) {
        glGenTextures(1, &rt.depth);
        glBindTexture(GL_TEXTURE_2D, rt.depth);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, w, h, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, 0);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, rt.depth, 0);
    }
    GLenum st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (st != GL_FRAMEBUFFER_COMPLETE) log_msg("Framebuffer incomplete: 0x%x (%dx%d fmt 0x%x)", st, w, h, colorFmt);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    return rt;
}

static void rt_destroy(RenderTarget* rt) {
    if (rt->fbo) glDeleteFramebuffers(1, &rt->fbo);
    if (rt->color) glDeleteTextures(1, &rt->color);
    if (rt->depth) glDeleteTextures(1, &rt->depth);
    memset(rt, 0, sizeof(*rt));
}

static inline void rt_bind(const RenderTarget* rt) {
    if (rt) {
        glBindFramebuffer(GL_FRAMEBUFFER, rt->fbo);
        glViewport(0, 0, rt->w, rt->h);
    } else {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, g_in.width, g_in.height);
    }
}

// ---------------------------------------------------------------------
//  Meshes
// ---------------------------------------------------------------------
struct Mesh {
    GLuint vao, vbo, ibo;
    int indexCount;
    int vertexCount;
    v3 bmin, bmax;
};

static void setup_instance_attribs(GLuint instVbo, size_t byteOffset) {
    glBindBuffer(GL_ARRAY_BUFFER, instVbo);
    for (int i = 0; i < 5; i++) {
        glEnableVertexAttribArray(4 + i);
        glVertexAttribPointer(4 + i, 4, GL_FLOAT, GL_FALSE, sizeof(Inst), (const void*)(byteOffset + i * sizeof(v4)));
        glVertexAttribDivisor(4 + i, 1);
    }
}

static Mesh mesh_create(const Vtx* v, int nv, const u32* idx, int ni) {
    Mesh m;
    memset(&m, 0, sizeof(m));
    m.indexCount = ni;
    m.vertexCount = nv;
    m.bmin = V3(1e9f, 1e9f, 1e9f);
    m.bmax = V3(-1e9f, -1e9f, -1e9f);
    for (int i = 0; i < nv; i++) {
        m.bmin = vmin(m.bmin, v[i].p);
        m.bmax = vmax(m.bmax, v[i].p);
    }
    glGenVertexArrays(1, &m.vao);
    glBindVertexArray(m.vao);
    glGenBuffers(1, &m.vbo);
    glBindBuffer(GL_ARRAY_BUFFER, m.vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(sizeof(Vtx) * nv), v, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vtx), (void*)offsetof(Vtx, p));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vtx), (void*)offsetof(Vtx, n));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(Vtx), (void*)offsetof(Vtx, c));
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 2, GL_FLOAT, GL_FALSE, sizeof(Vtx), (void*)offsetof(Vtx, uv));
    glGenBuffers(1, &m.ibo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m.ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(sizeof(u32) * ni), idx, GL_STATIC_DRAW);
    glBindVertexArray(0);
    return m;
}

// A set of instances of one mesh. Static sets upload once; dynamic sets each frame.
struct InstanceSet {
    Mesh* mesh;
    GLuint vbo;
    Array<Inst> inst;
    int gpuCap;
    bool dirty;
};

static void iset_init(InstanceSet* s, Mesh* mesh) {
    s->mesh = mesh;
    glGenBuffers(1, &s->vbo);
    s->gpuCap = 0;
    s->dirty = true;
}

static void iset_upload(InstanceSet* s, bool stream) {
    glBindBuffer(GL_ARRAY_BUFFER, s->vbo);
    if (s->inst.count > s->gpuCap || !stream) {
        int cap = s->inst.count > 16 ? s->inst.count : 16;
        if (stream) cap = cap * 3 / 2;
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(sizeof(Inst) * cap), 0, stream ? GL_STREAM_DRAW : GL_STATIC_DRAW);
        s->gpuCap = cap;
    } else {
        // orphan for streaming
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(sizeof(Inst) * s->gpuCap), 0, GL_STREAM_DRAW);
    }
    if (s->inst.count) glBufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)(sizeof(Inst) * s->inst.count), s->inst.data);
    s->dirty = false;
}

// draw instances [first, first+count) of a set (assumes shader bound)
static void iset_draw_range(InstanceSet* s, int first, int count) {
    if (count <= 0 || !s->mesh) return;
    glBindVertexArray(s->mesh->vao);
    setup_instance_attribs(s->vbo, (size_t)first * sizeof(Inst));
    glDrawElementsInstanced(GL_TRIANGLES, s->mesh->indexCount, GL_UNSIGNED_INT, 0, count);
}

static void iset_draw(InstanceSet* s) {
    if (s->dirty) iset_upload(s, true);
    iset_draw_range(s, 0, s->inst.count);
}

// Draw a mesh with constant (non-instanced) instance attributes
static void mesh_draw_single(const Mesh* m, const Inst& in) {
    glBindVertexArray(m->vao);
    for (int i = 0; i < 5; i++) glDisableVertexAttribArray(4 + i);
    const v4* rows = &in.r0;
    for (int i = 0; i < 5; i++) glVertexAttrib4f(4 + i, rows[i].x, rows[i].y, rows[i].z, rows[i].w);
    glDrawElements(GL_TRIANGLES, m->indexCount, GL_UNSIGNED_INT, 0);
}

// ---------------------------------------------------------------------
//  Mesh builder
// ---------------------------------------------------------------------
struct MeshBuilder {
    Array<Vtx> v;
    Array<u32> idx;
    // current transform applied to added geometry
    m3 R;
    v3 T;
    v3 S;
    bool hasXf;
};

static void mb_reset(MeshBuilder* b) {
    b->v.clear();
    b->idx.clear();
    b->hasXf = false;
    b->R = m3_identity();
    b->T = V3(0, 0, 0);
    b->S = V3(1, 1, 1);
}
static void mb_free(MeshBuilder* b) {
    b->v.free_mem();
    b->idx.free_mem();
}
static void mb_set_xf(MeshBuilder* b, v3 t, quat q, v3 s = V3(1, 1, 1)) {
    b->R = m3_from_quat(q);
    b->T = t;
    b->S = s;
    b->hasXf = true;
}
static void mb_clear_xf(MeshBuilder* b) {
    b->hasXf = false;
    b->R = m3_identity();
    b->T = V3(0, 0, 0);
    b->S = V3(1, 1, 1);
}
static inline v3 mb_xp(MeshBuilder* b, v3 p) { return b->hasXf ? m3_mul(b->R, p * b->S) + b->T : p; }
static inline v3 mb_xn(MeshBuilder* b, v3 n) {
    if (!b->hasXf) return n;
    v3 ns = V3(n.x / b->S.x, n.y / b->S.y, n.z / b->S.z);
    return norm(m3_mul(b->R, ns));
}
static inline u32 mb_vert(MeshBuilder* b, v3 p, v3 n, u32 c, v2 uv = V2(0, 0)) {
    Vtx vx;
    vx.p = mb_xp(b, p);
    vx.n = mb_xn(b, n);
    vx.c = c;
    vx.uv = uv;
    b->v.push(vx);
    return (u32)(b->v.count - 1);
}
static inline void mb_tri_idx(MeshBuilder* b, u32 a, u32 c, u32 d) {
    b->idx.push(a);
    b->idx.push(c);
    b->idx.push(d);
}
// flat-shaded triangle (counter-clockwise = front)
static void mb_tri(MeshBuilder* b, v3 p0, v3 p1, v3 p2, u32 c) {
    v3 n = norm(cross(p1 - p0, p2 - p0));
    u32 a = mb_vert(b, p0, n, c), bb = mb_vert(b, p1, n, c), d = mb_vert(b, p2, n, c);
    mb_tri_idx(b, a, bb, d);
}
// flat quad p0..p3 counter-clockwise
static void mb_quad(MeshBuilder* b, v3 p0, v3 p1, v3 p2, v3 p3, u32 c, v2 uvScale = V2(1, 1)) {
    v3 n = norm(cross(p1 - p0, p2 - p0) + cross(p2 - p0, p3 - p0));
    u32 a = mb_vert(b, p0, n, c, V2(0, 0));
    u32 bb = mb_vert(b, p1, n, c, V2(uvScale.x, 0));
    u32 cc = mb_vert(b, p2, n, c, V2(uvScale.x, uvScale.y));
    u32 d = mb_vert(b, p3, n, c, V2(0, uvScale.y));
    mb_tri_idx(b, a, bb, cc);
    mb_tri_idx(b, a, cc, d);
}
// convex hexahedron from 8 corners: bottom 0..3 (ccw from below looks cw), top 4..7 above them
// corner order: 0:(-x,-y,-z) 1:(+x,-y,-z) 2:(+x,-y,+z) 3:(-x,-y,+z), 4..7 same with +y
static void mb_hexa(MeshBuilder* b, const v3* c, u32 col, bool bottom = true) {
    mb_quad(b, c[4], c[7], c[6], c[5], col);          // top (+y)
    if (bottom) mb_quad(b, c[0], c[1], c[2], c[3], col); // bottom (-y)
    mb_quad(b, c[3], c[2], c[6], c[7], col);          // +z
    mb_quad(b, c[1], c[0], c[4], c[5], col);          // -z
    mb_quad(b, c[2], c[1], c[5], c[6], col);          // +x
    mb_quad(b, c[0], c[3], c[7], c[4], col);          // -x
}
static void mb_box(MeshBuilder* b, v3 center, v3 he, u32 col, bool bottom = true) {
    v3 c[8] = {
        center + V3(-he.x, -he.y, -he.z), center + V3(he.x, -he.y, -he.z),
        center + V3(he.x, -he.y, he.z), center + V3(-he.x, -he.y, he.z),
        center + V3(-he.x, he.y, -he.z), center + V3(he.x, he.y, -he.z),
        center + V3(he.x, he.y, he.z), center + V3(-he.x, he.y, he.z),
    };
    mb_hexa(b, c, col, bottom);
}
// box with UVs in meters per face (for facades): u along face, v = height
static void mb_box_uv(MeshBuilder* b, v3 center, v3 he, u32 col) {
    v3 mn = center - he, mx = center + he;
    float sx = he.x * 2, sy = he.y * 2, sz = he.z * 2;
    // +z face
    { v3 n = V3(0, 0, 1); u32 a = mb_vert(b, V3(mn.x, mn.y, mx.z), n, col, V2(0, 0)), b1 = mb_vert(b, V3(mx.x, mn.y, mx.z), n, col, V2(sx, 0)),
      c1 = mb_vert(b, V3(mx.x, mx.y, mx.z), n, col, V2(sx, sy)), d = mb_vert(b, V3(mn.x, mx.y, mx.z), n, col, V2(0, sy)); mb_tri_idx(b, a, b1, c1); mb_tri_idx(b, a, c1, d); }
    // -z face
    { v3 n = V3(0, 0, -1); u32 a = mb_vert(b, V3(mx.x, mn.y, mn.z), n, col, V2(0, 0)), b1 = mb_vert(b, V3(mn.x, mn.y, mn.z), n, col, V2(sx, 0)),
      c1 = mb_vert(b, V3(mn.x, mx.y, mn.z), n, col, V2(sx, sy)), d = mb_vert(b, V3(mx.x, mx.y, mn.z), n, col, V2(0, sy)); mb_tri_idx(b, a, b1, c1); mb_tri_idx(b, a, c1, d); }
    // +x face
    { v3 n = V3(1, 0, 0); u32 a = mb_vert(b, V3(mx.x, mn.y, mx.z), n, col, V2(0, 0)), b1 = mb_vert(b, V3(mx.x, mn.y, mn.z), n, col, V2(sz, 0)),
      c1 = mb_vert(b, V3(mx.x, mx.y, mn.z), n, col, V2(sz, sy)), d = mb_vert(b, V3(mx.x, mx.y, mx.z), n, col, V2(0, sy)); mb_tri_idx(b, a, b1, c1); mb_tri_idx(b, a, c1, d); }
    // -x face
    { v3 n = V3(-1, 0, 0); u32 a = mb_vert(b, V3(mn.x, mn.y, mn.z), n, col, V2(0, 0)), b1 = mb_vert(b, V3(mn.x, mn.y, mx.z), n, col, V2(sz, 0)),
      c1 = mb_vert(b, V3(mn.x, mx.y, mx.z), n, col, V2(sz, sy)), d = mb_vert(b, V3(mn.x, mx.y, mn.z), n, col, V2(0, sy)); mb_tri_idx(b, a, b1, c1); mb_tri_idx(b, a, c1, d); }
    // top
    { v3 n = V3(0, 1, 0); u32 a = mb_vert(b, V3(mn.x, mx.y, mx.z), n, col, V2(0, 0)), b1 = mb_vert(b, V3(mx.x, mx.y, mx.z), n, col, V2(sx, 0)),
      c1 = mb_vert(b, V3(mx.x, mx.y, mn.z), n, col, V2(sx, sz)), d = mb_vert(b, V3(mn.x, mx.y, mn.z), n, col, V2(0, sz)); mb_tri_idx(b, a, b1, c1); mb_tri_idx(b, a, c1, d); }
}
// cylinder along +y from base, radius r, height h
static void mb_cylinder(MeshBuilder* b, v3 base, float r0, float r1, float h, int seg, u32 col, bool caps = true, bool smooth = true) {
    for (int i = 0; i < seg; i++) {
        float a0 = TAU * i / seg, a1 = TAU * (i + 1) / seg;
        v3 d0 = V3(cosf(a0), 0, sinf(a0)), d1 = V3(cosf(a1), 0, sinf(a1));
        v3 p0 = base + d0 * r0, p1 = base + d1 * r0;
        v3 p2 = base + d1 * r1 + V3(0, h, 0), p3 = base + d0 * r1 + V3(0, h, 0);
        if (smooth) {
            float slope = (r0 - r1) / maxf(h, 1e-4f);
            v3 n0 = norm(d0 + V3(0, slope, 0)), n1 = norm(d1 + V3(0, slope, 0));
            u32 a = mb_vert(b, p0, n0, col, V2((float)i / seg, 0)), bb = mb_vert(b, p1, n1, col, V2((float)(i + 1) / seg, 0));
            u32 c = mb_vert(b, p2, n1, col, V2((float)(i + 1) / seg, 1)), d = mb_vert(b, p3, n0, col, V2((float)i / seg, 1));
            mb_tri_idx(b, a, d, c);
            mb_tri_idx(b, a, c, bb);
        } else {
            mb_quad(b, p1, p0, p3, p2, col);
        }
        if (caps) {
            if (r1 > 0) mb_tri(b, base + V3(0, h, 0), p2, p3, col);
            if (r0 > 0) mb_tri(b, base, p0, p1, col);
        }
    }
}
// cylinder between two points
static void mb_cyl_between(MeshBuilder* b, v3 a, v3 c, float r0, float r1, int seg, u32 col, bool caps = false) {
    v3 d = c - a;
    float h = len(d);
    if (h < 1e-5f) return;
    quat q = qfrom_to(V3(0, 1, 0), d / h);
    bool had = b->hasXf;
    m3 oR = b->R; v3 oT = b->T, oS = b->S;
    // compose: new geometry -> local cylinder -> world
    MeshBuilder tmp;
    mb_reset(&tmp);
    mb_cylinder(&tmp, V3(0, 0, 0), r0, r1, h, seg, col, caps, true);
    m3 R = m3_from_quat(q);
    for (int i = 0; i < tmp.v.count; i++) {
        Vtx vx = tmp.v[i];
        v3 p = m3_mul(R, vx.p) + a;
        v3 n = m3_mul(R, vx.n);
        if (had) {
            p = m3_mul(oR, p * oS) + oT;
            n = norm(m3_mul(oR, V3(n.x / oS.x, n.y / oS.y, n.z / oS.z)));
        }
        vx.p = p;
        vx.n = n;
        b->v.push(vx);
    }
    u32 base = (u32)(b->v.count - tmp.v.count);
    for (int i = 0; i < tmp.idx.count; i++) b->idx.push(tmp.idx[i] + base);
    mb_free(&tmp);
}
// low-poly sphere (uv sphere)
static void mb_sphere(MeshBuilder* b, v3 c, v3 r, int seg, int rings, u32 col) {
    u32 base = (u32)b->v.count;
    for (int j = 0; j <= rings; j++) {
        float t = PI * j / rings;
        for (int i = 0; i <= seg; i++) {
            float a = TAU * i / seg;
            v3 n = V3(sinf(t) * cosf(a), cosf(t), sinf(t) * sinf(a));
            mb_vert(b, c + n * r, norm(V3(n.x / r.x, n.y / r.y, n.z / r.z)), col, V2((float)i / seg, (float)j / rings));
        }
    }
    for (int j = 0; j < rings; j++)
        for (int i = 0; i < seg; i++) {
            u32 a = base + j * (seg + 1) + i, bb = a + 1, cc = a + seg + 1, d = cc + 1;
            mb_tri_idx(b, a, bb, d);
            mb_tri_idx(b, a, d, cc);
        }
}
// triangular prism roof: ridge along x, base rectangle he.x by he.z, height h, centered at c (base center)
static void mb_roof_prism(MeshBuilder* b, v3 c, v3 he, float h, u32 col) {
    v3 p0 = c + V3(-he.x, 0, -he.z), p1 = c + V3(he.x, 0, -he.z), p2 = c + V3(he.x, 0, he.z), p3 = c + V3(-he.x, 0, he.z);
    v3 r0 = c + V3(-he.x, h, 0), r1 = c + V3(he.x, h, 0);
    mb_quad(b, p3, p2, r1, r0, col);  // +z slope
    mb_quad(b, p1, p0, r0, r1, col);  // -z slope
    mb_tri(b, p0, p3, r0, col);       // -x gable
    mb_tri(b, p2, p1, r1, col);       // +x gable
}

static Mesh mb_build(MeshBuilder* b) {
    return mesh_create(b->v.data, b->v.count, b->idx.data, b->idx.count);
}

// ---------------------------------------------------------------------
//  Frame uniform block (std140) - keep in sync with GLSL preamble
// ---------------------------------------------------------------------
struct FrameUniforms {
    m4 view;
    m4 proj;
    m4 viewProj;
    m4 invViewProj;
    m4 shadowMat0;
    m4 shadowMat1;
    v4 camPos;        // w = time
    v4 sunDir;        // w = sun visibility
    v4 sunColor;      // w = cloud shadow strength
    v4 moonDir;
    v4 moonColor;
    v4 skyAmbient;    // w = night factor
    v4 groundAmbient;
    v4 fogParams;     // x density, y height falloff, z max, w = in-cloud fog
    v4 wind;          // xy dir, z strength, w = wetness
    v4 screen;        // w h 1/w 1/h
    v4 clouds;        // x coverage, y darkness, z offset x, w offset z
    v4 misc;          // x rain, y lightning, z shadows enabled, w exposure
    v4 misc2;         // x cloud base height, y cloud thickness, z = water level, w = unused
    v4 cloudSun;      // rgb: sunlight reaching the cloud layer (stays lit after sunset)
};

static GLuint g_frameUbo;
static FrameUniforms g_frame;

static void frame_ubo_init() {
    glGenBuffers(1, &g_frameUbo);
    glBindBuffer(GL_UNIFORM_BUFFER, g_frameUbo);
    glBufferData(GL_UNIFORM_BUFFER, sizeof(FrameUniforms), 0, GL_DYNAMIC_DRAW);
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, g_frameUbo);
}
static void frame_ubo_upload() {
    glBindBuffer(GL_UNIFORM_BUFFER, g_frameUbo);
    glBufferData(GL_UNIFORM_BUFFER, sizeof(FrameUniforms), &g_frame, GL_DYNAMIC_DRAW);
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, g_frameUbo);
}

// fullscreen triangle VAO (no attributes; uses gl_VertexID)
static GLuint g_emptyVao;
static void draw_fullscreen() {
    glBindVertexArray(g_emptyVao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

// ---------------------------------------------------------------------
//  Frustum culling
// ---------------------------------------------------------------------
struct Frustum { v4 planes[6]; };
static Frustum frustum_from(const m4& vp) {
    Frustum f;
    const float* m = vp.m;
    // rows of the matrix
    v4 r0 = V4(m[0], m[4], m[8], m[12]);
    v4 r1 = V4(m[1], m[5], m[9], m[13]);
    v4 r2 = V4(m[2], m[6], m[10], m[14]);
    v4 r3 = V4(m[3], m[7], m[11], m[15]);
    v4 p[6] = {
        V4(r3.x + r0.x, r3.y + r0.y, r3.z + r0.z, r3.w + r0.w),
        V4(r3.x - r0.x, r3.y - r0.y, r3.z - r0.z, r3.w - r0.w),
        V4(r3.x + r1.x, r3.y + r1.y, r3.z + r1.z, r3.w + r1.w),
        V4(r3.x - r1.x, r3.y - r1.y, r3.z - r1.z, r3.w - r1.w),
        V4(r3.x + r2.x, r3.y + r2.y, r3.z + r2.z, r3.w + r2.w),
        V4(r3.x - r2.x, r3.y - r2.y, r3.z - r2.z, r3.w - r2.w),
    };
    for (int i = 0; i < 6; i++) {
        float l = sqrtf(p[i].x * p[i].x + p[i].y * p[i].y + p[i].z * p[i].z);
        f.planes[i] = V4(p[i].x / l, p[i].y / l, p[i].z / l, p[i].w / l);
    }
    return f;
}
static bool frustum_aabb(const Frustum& f, v3 mn, v3 mx) {
    for (int i = 0; i < 6; i++) {
        const v4& p = f.planes[i];
        v3 v = V3(p.x > 0 ? mx.x : mn.x, p.y > 0 ? mx.y : mn.y, p.z > 0 ? mx.z : mn.z);
        if (p.x * v.x + p.y * v.y + p.z * v.z + p.w < 0) return false;
    }
    return true;
}
static bool frustum_sphere(const Frustum& f, v3 c, float r) {
    for (int i = 0; i < 6; i++) {
        const v4& p = f.planes[i];
        if (p.x * c.x + p.y * c.y + p.z * c.z + p.w < -r) return false;
    }
    return true;
}
