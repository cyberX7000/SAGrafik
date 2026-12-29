#include "gfx.h"
#include <stdio.h>
#include <string.h>

#define LEVELS 4
#define X_SAMPLER_BINDING        0x8919
#define X_VAO_BINDING            0x85B5
#define X_PIXEL_UNPACK_BUFFER    0x88EC
#define X_PIXEL_UNPACK_BINDING   0x88EF
#define X_RASTERIZER_DISCARD     0x8C89
#define X_READ_FRAMEBUFFER       0x8CA8
#define X_DRAW_FRAMEBUFFER       0x8CA9
#define X_READ_FB_BINDING        0x8CAA

typedef void (*PFN_GenVAO)(GLsizei, GLuint*);
typedef void (*PFN_BindVAO)(GLuint);
typedef void (*PFN_BindSampler)(GLuint, GLuint);

bool g_forceNoVAO = false;
bool g_gfxFailed  = false;

namespace {
EGLContext ctx = EGL_NO_CONTEXT;
bool es3 = false;
PFN_GenVAO genVAO; PFN_BindVAO bindVAO; PFN_BindSampler bindSampler;
GLuint vbo, vao, sceneTex, lvTex[LEVELS], lvFbo[LEVELS];
int lvW[LEVELS], lvH[LEVELS], W, H;
GLuint pPre, pDown, pUp, pComp;
struct { GLint texel, ambang, hud1, hud2; } uPre;
struct { GLint texel; } uDown, uUp;
struct { GLint texel, bloom, sharp, split, hasBloom, hud1, hud2; } uComp;

const char* VS =
"attribute vec2 aPos;\n"
"varying vec2 vUv;\n"
"void main(){ vUv = aPos*0.5+0.5; gl_Position = vec4(aPos,0.0,1.0); }\n";

#define PREC "#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#else\nprecision mediump float;\n#endif\n" \
             "varying vec2 vUv;\nuniform sampler2D uTex;\nuniform vec2 uTexel;\n"

// Bright-pass "selektif": hanya piksel terang atau warna lampu yang jenuh.
const char* FS_PRE = PREC
"uniform float uAmbang;\n"
"uniform vec4 uHud1;\nuniform vec4 uHud2;\n"
"float inside(vec4 r, vec2 p){ return step(r.x,p.x)*step(p.x,r.z)*step(r.y,p.y)*step(p.y,r.w); }\n"
"vec3 pick(vec2 uv){\n"
"  vec2 top = vec2(uv.x, 1.0-uv.y);\n"
"  if (inside(uHud1,top)+inside(uHud2,top) > 0.0) return vec3(0.0);\n"
"  vec3 c = texture2D(uTex,uv).rgb;\n"
"  float lum = dot(c, vec3(0.2126,0.7152,0.0722));\n"
"  return c * smoothstep(uAmbang, uAmbang+0.15, lum);\n"
"}\n"
"void main(){\n"
"  vec3 s = pick(vUv+uTexel*vec2(-1.0,-1.0)) + pick(vUv+uTexel*vec2(1.0,-1.0))\n"
"         + pick(vUv+uTexel*vec2(-1.0, 1.0)) + pick(vUv+uTexel*vec2(1.0, 1.0));\n"
"  gl_FragColor = vec4(s*0.25, 1.0);\n"
"}\n";

const char* FS_DOWN = PREC
"void main(){\n"
"  vec3 s = texture2D(uTex,vUv).rgb*4.0;\n"
"  s += texture2D(uTex,vUv+uTexel*vec2(-1.0,-1.0)).rgb;\n"
"  s += texture2D(uTex,vUv+uTexel*vec2( 1.0,-1.0)).rgb;\n"
"  s += texture2D(uTex,vUv+uTexel*vec2(-1.0, 1.0)).rgb;\n"
"  s += texture2D(uTex,vUv+uTexel*vec2( 1.0, 1.0)).rgb;\n"
"  gl_FragColor = vec4(s/8.0, 1.0);\n"
"}\n";

const char* FS_UP = PREC
"void main(){\n"
"  vec2 t = uTexel;\n"
"  vec3 s = texture2D(uTex,vUv).rgb*4.0;\n"
"  s += (texture2D(uTex,vUv+vec2(t.x,0.0)).rgb + texture2D(uTex,vUv-vec2(t.x,0.0)).rgb\n"
"      + texture2D(uTex,vUv+vec2(0.0,t.y)).rgb + texture2D(uTex,vUv-vec2(0.0,t.y)).rgb)*2.0;\n"
"  s += texture2D(uTex,vUv+t).rgb + texture2D(uTex,vUv-t).rgb\n"
"     + texture2D(uTex,vUv+vec2(t.x,-t.y)).rgb + texture2D(uTex,vUv+vec2(-t.x,t.y)).rgb;\n"
"  gl_FragColor = vec4(s/16.0, 1.0);\n"
"}\n";

// Sharpening RCAS (pass penajaman dari FSR 1.0, AMD, lisensi MIT) + gabung bloom.
const char* FS_COMP = PREC
"uniform sampler2D uBloomTex;\n"
"uniform float uBloom;\nuniform float uSharp;\nuniform float uSplit;\nuniform float uHasBloom;\n"
"uniform vec4 uHud1;\nuniform vec4 uHud2;\n"
"float insideHud(vec4 r, vec2 p){ return step(r.x,p.x)*step(p.x,r.z)*step(r.y,p.y)*step(p.y,r.w); }\n"
"void main(){\n"
"  vec3 e = texture2D(uTex,vUv).rgb;\n"
"  vec2 top = vec2(vUv.x,1.0-vUv.y);\n"
"  if (insideHud(uHud1,top)+insideHud(uHud2,top) > 0.0) { gl_FragColor=vec4(e,1.0); return; }\n"
"  if (vUv.x < uSplit) { gl_FragColor = vec4(e,1.0); return; }\n"
"  vec3 col = e;\n"
"  if (uSharp > 0.0) {\n"
"    vec3 b = texture2D(uTex,vUv+vec2(0.0,uTexel.y)).rgb;\n"
"    vec3 h = texture2D(uTex,vUv-vec2(0.0,uTexel.y)).rgb;\n"
"    vec3 d = texture2D(uTex,vUv-vec2(uTexel.x,0.0)).rgb;\n"
"    vec3 f = texture2D(uTex,vUv+vec2(uTexel.x,0.0)).rgb;\n"
"    vec3 mn4 = min(min(b,d),min(f,h));\n"
"    vec3 mx4 = max(max(b,d),max(f,h));\n"
"    vec3 hitMin = min(mn4,e) / max(4.0*mx4, vec3(0.0001));\n"
"    vec3 hitMax = (vec3(1.0)-max(mx4,e)) / min(4.0*mn4-4.0, vec3(-0.0001));\n"
"    vec3 l3 = max(-hitMin, hitMax);\n"
"    float lobe = max(-0.1875, min(max(l3.r,max(l3.g,l3.b)), 0.0)) * uSharp;\n"
"    col = (lobe*(b+d+f+h) + e) / (4.0*lobe + 1.0);\n"
"  }\n"
"  if (uHasBloom > 0.5) {\n"
"    vec3 g = clamp(texture2D(uBloomTex,vUv).rgb * uBloom, 0.0, 1.0);\n"
"    col = vec3(1.0) - (vec3(1.0)-clamp(col,0.0,1.0))*(vec3(1.0)-g);\n"
"  }\n"
"  if (uSplit > 0.0 && abs(vUv.x-uSplit) < uTexel.x*1.5) col = vec3(1.0,1.0,0.0);\n"
"  gl_FragColor = vec4(col,1.0);\n"
"}\n";

GLuint compile(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) { char log[512] = ""; glGetShaderInfoLog(s, sizeof log, nullptr, log); Log("shader gagal: %s", log); glDeleteShader(s); return 0; }
    return s;
}
GLuint link(const char* fs) {
    GLuint v = compile(GL_VERTEX_SHADER, VS), f = compile(GL_FRAGMENT_SHADER, fs);
    if (!v || !f) return 0;
    GLuint p = glCreateProgram();
    glAttachShader(p, v); glAttachShader(p, f);
    glBindAttribLocation(p, 0, "aPos");
    glLinkProgram(p);
    glDeleteShader(v); glDeleteShader(f);
    GLint ok = 0; glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) { Log("link gagal"); glDeleteProgram(p); return 0; }
    return p;
}

// Simpan SEMUA state yang kita sentuh; renderer game meng-cache state di sisi CPU.
struct State {
    GLint program, activeTex, tex[2], sampler[2], abuf, vaoB, fbo, readFbo, vp[4], unpack;
    GLint bSrcRGB, bDstRGB, bSrcA, bDstA, eqRGB, eqA;
    GLfloat blendColor[4];
    GLboolean blend, cull, depth, scissor, stencil, dither, discard, mask[4];
    GLint aEnabled, aSize, aType, aNorm, aStride, aBuf; void* aPtr;

    void save() {
        glGetIntegerv(GL_CURRENT_PROGRAM, &program);
        glGetIntegerv(GL_ACTIVE_TEXTURE, &activeTex);
        for (int i = 0; i < 2; i++) {
            glActiveTexture(GL_TEXTURE0 + i);
            glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex[i]);
            if (bindSampler) { glGetIntegerv(X_SAMPLER_BINDING, &sampler[i]); bindSampler(i, 0); }
        }
        glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &abuf);
        glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fbo);
        if (es3) {
            glGetIntegerv(X_READ_FB_BINDING, &readFbo);
            glGetIntegerv(X_PIXEL_UNPACK_BINDING, &unpack);
            glBindBuffer(X_PIXEL_UNPACK_BUFFER, 0);
            discard = glIsEnabled(X_RASTERIZER_DISCARD);
            glDisable(X_RASTERIZER_DISCARD);
        }
        glGetIntegerv(GL_VIEWPORT, vp);
        glGetIntegerv(GL_BLEND_SRC_RGB, &bSrcRGB); glGetIntegerv(GL_BLEND_DST_RGB, &bDstRGB);
        glGetIntegerv(GL_BLEND_SRC_ALPHA, &bSrcA); glGetIntegerv(GL_BLEND_DST_ALPHA, &bDstA);
        glGetIntegerv(GL_BLEND_EQUATION_RGB, &eqRGB); glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &eqA);
        glGetFloatv(GL_BLEND_COLOR, blendColor);
        blend = glIsEnabled(GL_BLEND); cull = glIsEnabled(GL_CULL_FACE); depth = glIsEnabled(GL_DEPTH_TEST);
        scissor = glIsEnabled(GL_SCISSOR_TEST); stencil = glIsEnabled(GL_STENCIL_TEST); dither = glIsEnabled(GL_DITHER);
        glGetBooleanv(GL_COLOR_WRITEMASK, mask);
        if (bindVAO) glGetIntegerv(X_VAO_BINDING, &vaoB);
        else {
            glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &aEnabled);
            glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_SIZE, &aSize);
            glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_TYPE, &aType);
            glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_NORMALIZED, &aNorm);
            glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_STRIDE, &aStride);
            glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_BUFFER_BINDING, &aBuf);
            glGetVertexAttribPointerv(0, GL_VERTEX_ATTRIB_ARRAY_POINTER, &aPtr);
        }
    }
    static void set(GLenum cap, GLboolean on) { if (on) glEnable(cap); else glDisable(cap); }
    void restore() {
        if (bindVAO) bindVAO(vaoB);
        else {
            glBindBuffer(GL_ARRAY_BUFFER, aBuf);
            glVertexAttribPointer(0, aSize, aType, (GLboolean)aNorm, aStride, aPtr);
            if (aEnabled) glEnableVertexAttribArray(0); else glDisableVertexAttribArray(0);
        }
        glBindBuffer(GL_ARRAY_BUFFER, abuf);
        if (es3) {
            glBindFramebuffer(X_READ_FRAMEBUFFER, readFbo);
            glBindFramebuffer(X_DRAW_FRAMEBUFFER, fbo);
            glBindBuffer(X_PIXEL_UNPACK_BUFFER, unpack);
            set(X_RASTERIZER_DISCARD, discard);
        } else glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        for (int i = 0; i < 2; i++) {
            glActiveTexture(GL_TEXTURE0 + i);
            glBindTexture(GL_TEXTURE_2D, tex[i]);
            if (bindSampler) bindSampler(i, sampler[i]);
        }
        glActiveTexture(activeTex);
        glUseProgram(program);
        glViewport(vp[0], vp[1], vp[2], vp[3]);
        glBlendFuncSeparate(bSrcRGB, bDstRGB, bSrcA, bDstA);
        glBlendEquationSeparate(eqRGB, eqA);
        glBlendColor(blendColor[0], blendColor[1], blendColor[2], blendColor[3]);
        set(GL_BLEND, blend); set(GL_CULL_FACE, cull); set(GL_DEPTH_TEST, depth);
        set(GL_SCISSOR_TEST, scissor); set(GL_STENCIL_TEST, stencil); set(GL_DITHER, dither);
        glColorMask(mask[0], mask[1], mask[2], mask[3]);
    }
};

void makeTex(GLuint* t, GLenum fmt, int w, int h) {
    glGenTextures(1, t);
    glBindTexture(GL_TEXTURE_2D, *t);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, fmt, w, h, 0, fmt, GL_UNSIGNED_BYTE, nullptr);
}

void forget() {   // konteks baru: id lama sudah tidak sah, jangan di-delete
    vbo = vao = sceneTex = pPre = pDown = pUp = pComp = 0;
    memset(lvTex, 0, sizeof lvTex); memset(lvFbo, 0, sizeof lvFbo);
    W = H = 0;
}

void initContext(EGLContext c) {
    forget();
    ctx = c;
    const char* ver = (const char*)glGetString(GL_VERSION);
    const char* ext = (const char*)glGetString(GL_EXTENSIONS);
    es3 = ver && strstr(ver, "OpenGL ES 3");
    genVAO = nullptr; bindVAO = nullptr; bindSampler = nullptr;
    if (es3) {
        genVAO      = (PFN_GenVAO)eglGetProcAddress("glGenVertexArrays");
        bindVAO     = (PFN_BindVAO)eglGetProcAddress("glBindVertexArray");
        bindSampler = (PFN_BindSampler)eglGetProcAddress("glBindSampler");
    } else if (ext && strstr(ext, "GL_OES_vertex_array_object")) {
        genVAO  = (PFN_GenVAO)eglGetProcAddress("glGenVertexArraysOES");
        bindVAO = (PFN_BindVAO)eglGetProcAddress("glBindVertexArrayOES");
    }
    if (g_forceNoVAO || !genVAO || !bindVAO) { genVAO = nullptr; bindVAO = nullptr; }
    Log("GL: %s | %s", ver ? ver : "?", (const char*)glGetString(GL_RENDERER));
}

bool createObjects() {
    pPre = link(FS_PRE); pDown = link(FS_DOWN); pUp = link(FS_UP); pComp = link(FS_COMP);
    if (!pPre || !pDown || !pUp || !pComp) return false;
    uPre  = { glGetUniformLocation(pPre, "uTexel"), glGetUniformLocation(pPre, "uAmbang"),
              glGetUniformLocation(pPre, "uHud1"),  glGetUniformLocation(pPre, "uHud2") };
    uDown = { glGetUniformLocation(pDown, "uTexel") };
    uUp   = { glGetUniformLocation(pUp, "uTexel") };
    uComp = { glGetUniformLocation(pComp, "uTexel"), glGetUniformLocation(pComp, "uBloom"),
              glGetUniformLocation(pComp, "uSharp"), glGetUniformLocation(pComp, "uSplit"),
              glGetUniformLocation(pComp, "uHasBloom"), glGetUniformLocation(pComp, "uHud1"),
              glGetUniformLocation(pComp, "uHud2") };
    glUseProgram(pComp);
    glUniform1i(glGetUniformLocation(pComp, "uTex"), 0);
    glUniform1i(glGetUniformLocation(pComp, "uBloomTex"), 1);

    static const GLfloat tri[] = { -1,-1,  3,-1,  -1,3 };
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof tri, tri, GL_STATIC_DRAW);
    return true;
}

bool resize(int w, int h) {
    if (sceneTex) { glDeleteTextures(1, &sceneTex); glDeleteTextures(LEVELS, lvTex); glDeleteFramebuffers(LEVELS, lvFbo); }
    W = w; H = h;
    glActiveTexture(GL_TEXTURE0);
    makeTex(&sceneTex, GL_RGB, w, h);
    for (int i = 0; i < LEVELS; i++) {
        lvW[i] = w >> (i + 2); if (lvW[i] < 1) lvW[i] = 1;
        lvH[i] = h >> (i + 2); if (lvH[i] < 1) lvH[i] = 1;
        makeTex(&lvTex[i], GL_RGBA, lvW[i], lvH[i]);
        glGenFramebuffers(1, &lvFbo[i]);
        glBindFramebuffer(GL_FRAMEBUFFER, lvFbo[i]);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, lvTex[i], 0);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) { Log("FBO %d tidak lengkap", i); return false; }
    }
    Log("ukuran layar %dx%d", w, h);
    return true;
}

void pass(GLuint fbo, int w, int h, GLuint tex, bool clear = true) {
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    if (clear) glClear(GL_COLOR_BUFFER_BIT);   // GPU tile tak perlu memuat isi lama
    glViewport(0, 0, w, h);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}
} // namespace

void GfxFrame(EGLDisplay dpy, EGLSurface surf, const Settings& s) {
    if (!s.aktif || g_gfxFailed) return;
    if (!s.bloom && !s.sharpen && !s.banding) return;
    EGLContext c = eglGetCurrentContext();
    if (c == EGL_NO_CONTEXT || surf != eglGetCurrentSurface(EGL_DRAW)) return;
    EGLint w = 0, h = 0;
    if (!eglQuerySurface(dpy, surf, EGL_WIDTH, &w) || !eglQuerySurface(dpy, surf, EGL_HEIGHT, &h)) return;
    if (w < 64 || h < 64) return;
    if (c != ctx || (pComp && (!glIsProgram(pComp) || glGetUniformLocation(pComp, "uHasBloom") < 0)))
        initContext(c);

    State st;
    memset(&st, 0, sizeof st);
    st.save();
    if (bindVAO) { if (!vao) genVAO(1, &vao); bindVAO(vao); }

    bool fresh = false, ok = true;
    if (!pComp) { while (glGetError() != GL_NO_ERROR) {} ok = createObjects(); fresh = true; }
    if (ok && (w != W || h != H)) { if (!fresh) while (glGetError() != GL_NO_ERROR) {} ok = resize(w, h); fresh = true; }

    if (ok) {
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
        glEnableVertexAttribArray(0);

        glDisable(GL_BLEND); glDisable(GL_CULL_FACE); glDisable(GL_DEPTH_TEST);
        glDisable(GL_SCISSOR_TEST); glDisable(GL_STENCIL_TEST); glDisable(GL_DITHER);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);

        // Salin backbuffer (frame jadi dari game)
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, sceneTex);
        glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, W, H);
        if (fresh && glGetError() != GL_NO_ERROR) { Log("tidak bisa menyalin backbuffer"); ok = false; }
    }
    if (ok) {
        const bool bloom = s.bloom && s.bloomIntensitas > 0.0f;
        if (bloom) {
            glUseProgram(pPre);
            glUniform2f(uPre.texel, 1.0f / W, 1.0f / H);
            glUniform1f(uPre.ambang, s.bloomAmbang);
            const Rect4 none = {2, 2, 2, 2};
            const Rect4 &a = s.lindungiHud ? s.hudKanan : none, &b = s.lindungiHud ? s.hudRadar : none;
            glUniform4f(uPre.hud1, a.x0, a.y0, a.x1, a.y1);
            glUniform4f(uPre.hud2, b.x0, b.y0, b.x1, b.y1);
            pass(lvFbo[0], lvW[0], lvH[0], sceneTex);

            glUseProgram(pDown);
            for (int i = 1; i < LEVELS; i++) {
                glUniform2f(uDown.texel, 1.0f / lvW[i-1], 1.0f / lvH[i-1]);
                pass(lvFbo[i], lvW[i], lvH[i], lvTex[i-1]);
            }
            glUseProgram(pUp);
            glEnable(GL_BLEND);
            glBlendEquation(GL_FUNC_ADD);
            glBlendColor(0, 0, 0, s.bloomSebaran);
            glBlendFunc(GL_CONSTANT_ALPHA, GL_ONE_MINUS_CONSTANT_ALPHA);
            for (int i = LEVELS - 2; i >= 0; i--) {
                glUniform2f(uUp.texel, 1.0f / lvW[i+1], 1.0f / lvH[i+1]);
                pass(lvFbo[i], lvW[i], lvH[i], lvTex[i+1], false);
            }
            glDisable(GL_BLEND);
        }
        glUseProgram(pComp);
        glUniform2f(uComp.texel, 1.0f / W, 1.0f / H);
        glUniform1f(uComp.bloom, s.bloomIntensitas);
        glUniform1f(uComp.sharp, s.sharpen ? s.sharpenKekuatan : 0.0f);
        glUniform1f(uComp.split, s.banding ? 0.5f : 0.0f);
        glUniform1f(uComp.hasBloom, bloom ? 1.0f : 0.0f);
        const Rect4 none = {2, 2, 2, 2};
        const Rect4 &ha = s.lindungiHud ? s.hudKanan : none, &hb = s.lindungiHud ? s.hudRadar : none;
        glUniform4f(uComp.hud1, ha.x0, ha.y0, ha.x1, ha.y1);
        glUniform4f(uComp.hud2, hb.x0, hb.y0, hb.x1, hb.y1);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, lvTex[0]);
        pass(0, W, H, sceneTex);
    }
    st.restore();

    if (!ok) { g_gfxFailed = true; Log("efek dimatikan; game tetap jalan normal"); return; }
}

void GfxDumpShaders(const char* path) {
    static unsigned char seen[4096];
    static EGLContext seenCtx = EGL_NO_CONTEXT;
    static bool opened = false;
    static long total = 0;
    static char src[16384];
    EGLContext c = eglGetCurrentContext();
    if (c == EGL_NO_CONTEXT) return;
    if (c != seenCtx) { memset(seen, 0, sizeof seen); seenCtx = c; }
    FILE* f = nullptr;
    for (GLuint id = 1; id < 4096 && total < 2 * 1024 * 1024; id++) {
        if (seen[id] || !glIsProgram(id)) continue;
        seen[id] = 1;
        if (id == pPre || id == pDown || id == pUp || id == pComp) continue;
        GLuint sh[4]; GLsizei n = 0;
        glGetAttachedShaders(id, 4, &n, sh);
        if (!n) continue;
        if (!f) { f = fopen(path, opened ? "a" : "w"); if (!f) return; opened = true; }
        for (GLsizei i = 0; i < n; i++) {
            GLint type = 0; GLsizei len = 0;
            glGetShaderiv(sh[i], GL_SHADER_TYPE, &type);
            glGetShaderSource(sh[i], sizeof src, &len, src);
            fprintf(f, "\n//===== program %u %s =====\n", id, type == GL_VERTEX_SHADER ? "VERTEX" : "FRAGMENT");
            fwrite(src, 1, len, f);
            total += len;
        }
    }
    if (f) fclose(f);
}
