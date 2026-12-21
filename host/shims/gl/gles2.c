#include <ctype.h>
#include <emmintrin.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "compat.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>

#include "eagl.h"
#include "fxgl.h"
#include "gles2.h"
#include "pvrtc.h"
#include "ui.h"

#define GL_FUNCS(X) \
    X(void, glActiveTexture, (GLenum)) X(void, glAttachShader, (GLuint, GLuint)) \
    X(void, glBindBuffer, (GLenum, GLuint)) X(void, glBindFramebuffer, (GLenum, GLuint)) \
    X(void, glBindRenderbuffer, (GLenum, GLuint)) X(void, glBindTexture, (GLenum, GLuint)) \
    X(void, glBlendColor, (GLfloat, GLfloat, GLfloat, GLfloat)) X(void, glBlendEquation, (GLenum)) \
    X(void, glBlendFunc, (GLenum, GLenum)) X(void, glBufferData, (GLenum, GLsizeiptr, const void *, GLenum)) \
    X(void, glBufferSubData, (GLenum, GLintptr, GLsizeiptr, const void *)) \
    X(GLenum, glCheckFramebufferStatus, (GLenum)) X(void, glClear, (GLbitfield)) \
    X(void, glClearColor, (GLfloat, GLfloat, GLfloat, GLfloat)) X(void, glClearDepth, (GLdouble)) \
    X(void, glClearStencil, (GLint)) X(void, glColorMask, (GLboolean, GLboolean, GLboolean, GLboolean)) \
    X(void, glCompileShader, (GLuint)) \
    X(void, glCompressedTexImage2D, (GLenum, GLint, GLenum, GLsizei, GLsizei, GLint, GLsizei, const void *)) \
    X(void, glCompressedTexSubImage2D, (GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLsizei, const void *)) \
    X(void, glCopyTexSubImage2D, (GLenum, GLint, GLint, GLint, GLint, GLint, GLsizei, GLsizei)) \
    X(GLuint, glCreateProgram, (void)) X(GLuint, glCreateShader, (GLenum)) X(void, glCullFace, (GLenum)) \
    X(void, glDeleteBuffers, (GLsizei, const GLuint *)) X(void, glDeleteFramebuffers, (GLsizei, const GLuint *)) \
    X(void, glDeleteProgram, (GLuint)) X(void, glDeleteRenderbuffers, (GLsizei, const GLuint *)) \
    X(void, glDeleteShader, (GLuint)) X(void, glDeleteTextures, (GLsizei, const GLuint *)) \
    X(void, glDepthFunc, (GLenum)) X(void, glDepthMask, (GLboolean)) X(void, glDepthRange, (GLdouble, GLdouble)) \
    X(void, glDisable, (GLenum)) X(void, glDisableVertexAttribArray, (GLuint)) \
    X(void, glDrawArrays, (GLenum, GLint, GLsizei)) X(void, glDrawElements, (GLenum, GLsizei, GLenum, const void *)) \
    X(void, glEnable, (GLenum)) X(void, glEnableVertexAttribArray, (GLuint)) X(void, glFinish, (void)) \
    X(void, glFlush, (void)) X(void, glFramebufferRenderbuffer, (GLenum, GLenum, GLenum, GLuint)) \
    X(void, glFramebufferTexture2D, (GLenum, GLenum, GLenum, GLuint, GLint)) X(void, glFrontFace, (GLenum)) \
    X(void, glGenBuffers, (GLsizei, GLuint *)) X(void, glGenFramebuffers, (GLsizei, GLuint *)) \
    X(void, glGenRenderbuffers, (GLsizei, GLuint *)) X(void, glGenTextures, (GLsizei, GLuint *)) \
    X(void, glGenerateMipmap, (GLenum)) \
    X(void, glGetActiveAttrib, (GLuint, GLuint, GLsizei, GLsizei *, GLint *, GLenum *, GLchar *)) \
    X(void, glGetActiveUniform, (GLuint, GLuint, GLsizei, GLsizei *, GLint *, GLenum *, GLchar *)) \
    X(GLint, glGetAttribLocation, (GLuint, const GLchar *)) X(GLenum, glGetError, (void)) \
    X(void, glGetFloatv, (GLenum, GLfloat *)) X(void, glGetIntegerv, (GLenum, GLint *)) \
    X(void, glGetProgramInfoLog, (GLuint, GLsizei, GLsizei *, GLchar *)) \
    X(void, glGetProgramiv, (GLuint, GLenum, GLint *)) \
    X(void, glGetRenderbufferParameteriv, (GLenum, GLenum, GLint *)) \
    X(void, glGetShaderInfoLog, (GLuint, GLsizei, GLsizei *, GLchar *)) \
    X(void, glGetShaderSource, (GLuint, GLsizei, GLsizei *, GLchar *)) \
    X(void, glGetShaderiv, (GLuint, GLenum, GLint *)) X(const GLubyte *, glGetString, (GLenum)) \
    X(GLint, glGetUniformLocation, (GLuint, const GLchar *)) X(void, glLineWidth, (GLfloat)) \
    X(void, glLinkProgram, (GLuint)) X(void *, glMapBuffer, (GLenum, GLenum)) X(void, glPixelStorei, (GLenum, GLint)) \
    X(void, glPolygonOffset, (GLfloat, GLfloat)) \
    X(void, glReadPixels, (GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *)) \
    X(void, glRenderbufferStorage, (GLenum, GLenum, GLsizei, GLsizei)) \
    X(void, glRenderbufferStorageMultisample, (GLenum, GLsizei, GLenum, GLsizei, GLsizei)) \
    X(void, glBlitFramebuffer, (GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum)) \
    X(void, glSampleCoverage, (GLfloat, GLboolean)) X(void, glScissor, (GLint, GLint, GLsizei, GLsizei)) \
    X(void, glShaderSource, (GLuint, GLsizei, const GLchar *const *, const GLint *)) \
    X(void, glStencilFunc, (GLenum, GLint, GLuint)) X(void, glStencilMask, (GLuint)) \
    X(void, glStencilOp, (GLenum, GLenum, GLenum)) \
    X(void, glTexImage2D, (GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *)) \
    X(void, glTexParameterf, (GLenum, GLenum, GLfloat)) X(void, glTexParameteri, (GLenum, GLenum, GLint)) \
    X(void, glTexSubImage2D, (GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void *)) \
    X(void, glUniform1f, (GLint, GLfloat)) X(void, glUniform1fv, (GLint, GLsizei, const GLfloat *)) \
    X(void, glUniform1i, (GLint, GLint)) X(void, glUniform1iv, (GLint, GLsizei, const GLint *)) \
    X(void, glUniform2fv, (GLint, GLsizei, const GLfloat *)) X(void, glUniform2iv, (GLint, GLsizei, const GLint *)) \
    X(void, glUniform3fv, (GLint, GLsizei, const GLfloat *)) X(void, glUniform3iv, (GLint, GLsizei, const GLint *)) \
    X(void, glUniform4fv, (GLint, GLsizei, const GLfloat *)) X(void, glUniform4iv, (GLint, GLsizei, const GLint *)) \
    X(void, glUniformMatrix4fv, (GLint, GLsizei, GLboolean, const GLfloat *)) X(GLboolean, glUnmapBuffer, (GLenum)) \
    X(void, glUseProgram, (GLuint)) X(void, glVertexAttrib4f, (GLuint, GLfloat, GLfloat, GLfloat, GLfloat)) \
    X(void, glVertexAttribPointer, (GLuint, GLint, GLenum, GLboolean, GLsizei, const void *)) \
    X(void, glViewport, (GLint, GLint, GLsizei, GLsizei)) \
    X(void, glGetFramebufferAttachmentParameteriv, (GLenum, GLenum, GLenum, GLint *)) \
    X(void, glGetTexLevelParameteriv, (GLenum, GLint, GLenum, GLint *))

#define DECL(ret, name, params) static ret(APIENTRY *p_##name) params;
GL_FUNCS(DECL)
#undef DECL

#define GL_PROGRAM_BINARY_RETRIEVABLE_HINT 0x8257
#define GL_PROGRAM_BINARY_LENGTH 0x8741
#define GL_NUM_PROGRAM_BINARY_FORMATS 0x87FE
#define PB_MAGIC 0x31425047u
#define FNV_SEED 0xcbf29ce484222325ull
#define PB_MAX_BYTES (16u << 20)
#define GL_NAMES 4096
#define PROG_SHADERS 4
#define ALPHA_SHADOWS 4
#define ALPHA_SHADOW_MIN (256u * 256u)
#define ALPHA_SHADOW_MAX 16384u
#define UPLOAD_FLUSH_BATCH 8u
#define MIP_CHAIN_MIN (256u * 256u)
#define GL_TEXTURE_MAX_ANISOTROPY 0x84FE
#define GL_MAX_TEXTURE_MAX_ANISOTROPY 0x84FF
#define MS_SHADOWS 8
#define ANISO_NAMES 16384
#define SCENES 8

static void(APIENTRY *p_glGetProgramBinary)(GLuint, GLsizei, GLsizei *, GLenum *, void *);
static void(APIENTRY *p_glProgramBinary)(GLuint, GLenum, const void *, GLsizei);
static void(APIENTRY *p_glProgramParameteri)(GLuint, GLenum, GLint);

typedef struct {
    u32 kind, len, owner;
    u8 *data;
} UniSlot;
enum { PK_BLOOM = 1, PK_CUTOUT = 2 };
enum { DRAW_FXAA = 2, DRAW_A2C = 3 };
typedef struct {
    u32 shader[PROG_SHADERS], nshaders, overflow, nuni;
    UniSlot *uni;
    u32 kind, wvp, bloom_factor, bloom_thr, a2c, pos, light_dir, light_col;
} Prog;
typedef struct {
    u64 hash;
    u32 pending, kind, type;
} Shader;
typedef struct {
    u32 fb, tex, depth, format, color;
    int w, h;
} Scene;
static Prog progs[GL_NAMES];
static Shader shaders[GL_NAMES];
static Scene scenes[SCENES];
static __thread GLint viewport[4];
static __thread float depth_near, depth_far = 1.0f;
static float bloom_factor[3];
static u64 pb_base;
static int pb_on;
static char pb_dir[MAX_PATH], pb_tag[16];

static u64 fnv64(u64 h, const void *p, size_t n)
{
    for (size_t i = 0; i < n; i++)
        h = (h ^ ((const u8 *)p)[i]) * 0x100000001b3ull;
    return h;
}

static void pb_prune(void)
{
    char path[MAX_PATH * 2];
    WIN32_FIND_DATAA fd;
    unsigned removed = 0;
    snprintf(path, sizeof path, "%s" RT_SEP "*.bin", pb_dir);
    HANDLE h = FindFirstFileA(path, &fd);
    if (h == INVALID_HANDLE_VALUE)
        return;
    do {
        size_t n = strlen(fd.cFileName);
        if (n < 4 || strcmp(fd.cFileName + n - 4, ".bin") || !strncmp(fd.cFileName, pb_tag, strlen(pb_tag)))
            continue;
        snprintf(path, sizeof path, "%s" RT_SEP "%s", pb_dir, fd.cFileName);
        removed += DeleteFileA(path) != 0;
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    if (removed)
        rt_log("[gl] %u program binaries of another driver removed\n", removed);
}

static void pb_init(void)
{
    GLint formats = 0;
    if (!rt_config_int("SHADER_CACHE")) {
        rt_log("[gl] SHADER_CACHE=0: shaders are compiled at every start\n");
        return;
    }
    p_glGetProgramBinary = (void(APIENTRY *)(GLuint, GLsizei, GLsizei *, GLenum *, void *))(void *)
        SDL_GL_GetProcAddress("glGetProgramBinary");
    p_glProgramBinary = (void(APIENTRY *)(GLuint, GLenum, const void *, GLsizei))(void *)
        SDL_GL_GetProcAddress("glProgramBinary");
    p_glProgramParameteri = (void(APIENTRY *)(GLuint, GLenum, GLint))(void *)
        SDL_GL_GetProcAddress("glProgramParameteri");
    if (SDL_GL_ExtensionSupported("GL_ARB_get_program_binary") && p_glGetProgramBinary && p_glProgramBinary &&
        p_glProgramParameteri)
        p_glGetIntegerv(GL_NUM_PROGRAM_BINARY_FORMATS, &formats);
    if (formats <= 0) {
        rt_log("[gl] no program binary formats: shaders are compiled at every start\n");
        return;
    }
    static const GLenum names[] = {GL_VENDOR, GL_RENDERER, GL_VERSION, 0x8B8C};
    pb_base = FNV_SEED;
    for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
        const char *s = (const char *)p_glGetString(names[i]);
        pb_base = fnv64(pb_base, s ? s : "", s ? strlen(s) + 1 : 1);
    }
    snprintf(pb_dir, sizeof pb_dir, "%s" RT_SEP "shaders", rt_cache_dir());
    snprintf(pb_tag, sizeof pb_tag, "%08x_", (u32)(pb_base ^ (pb_base >> 32)));
    CreateDirectoryA(pb_dir, NULL);
    pb_prune();
    pb_on = 1;
    rt_log("[gl] program binaries cached in cache" RT_SEP "shaders\n");
}

typedef struct {
    u32 fb, ms, color, depth, game_depth;
    int w, h, samples;
    SDL_GLContext ctx;
} MsShadow;
static MsShadow shadows[MS_SHADOWS];
static u8 fb_kind[GL_NAMES];
static __thread MsShadow *redirect;
static u8 aniso_tex[ANISO_NAMES];
enum { FB_UNKNOWN, FB_PLAIN, FB_SCENE };

static int loaded;
static volatile LONG msaa_want, aniso_want, aniso_dirty;
static int msaa_max, aniso_max;

void gles2_set_msaa(int samples) { InterlockedExchange(&msaa_want, samples > 1 ? samples : 0); }
void gles2_set_aniso(int level)
{
    InterlockedExchange(&aniso_want, level > 1 ? level : 0);
    InterlockedExchange(&aniso_dirty, 1);
}

static void quality_init(void)
{
    GLint v = 0;
    p_glGetIntegerv(GL_MAX_SAMPLES, &v);
    msaa_max = v;
    if (SDL_GL_ExtensionSupported("GL_EXT_texture_filter_anisotropic") ||
        SDL_GL_ExtensionSupported("GL_ARB_texture_filter_anisotropic")) {
        GLfloat f = 0;
        p_glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY, &f);
        aniso_max = (int)f;
    }
    InterlockedExchange(&aniso_dirty, 0);
    fx_gl_start();
    rt_log("[gl] multisampling up to %d samples, anisotropic filtering up to %dx\n", msaa_max, aniso_max);
}

void gles2_state_init(EaglState *s)
{
    s->blend_src = GL_ONE;
    s->blend_dst = GL_ZERO;
    s->blend_eq = GL_FUNC_ADD;
    s->depth_func = GL_LESS;
    s->depth_mask = 1;
    s->cull = GL_BACK;
    s->front = GL_CCW;
    s->clear_depth = 1.0f;
}

void gles2_load(void)
{
    if (loaded)
        return;
#define LOAD(ret, name, params)                                                   \
    p_##name = (ret(APIENTRY *) params)(void *)SDL_GL_GetProcAddress(#name);      \
    if (!p_##name)                                                                \
        rt_fatal("OpenGL: %s missing (needs GL 2.1 with ARB_framebuffer_object)", #name);
    GL_FUNCS(LOAD)
#undef LOAD
    loaded = 1;
    rt_log("[gl] %s / %s / %s\n", (const char *)p_glGetString(GL_VENDOR), (const char *)p_glGetString(GL_RENDERER),
           (const char *)p_glGetString(GL_VERSION));
    quality_init();
    pb_init();
}

#define P(a) ((void *)(uintptr_t)(a))

u32 h_glGetString(u32 name)
{
    switch (name) {
    case GL_VENDOR: return GA("Imagination Technologies");
    case GL_RENDERER: return GA("PowerVR SGX 543");
    case GL_VERSION: return GA("OpenGL ES 2.0 IMGSGX543-73.1");
    case 0x8B8C: return GA("OpenGL ES GLSL ES 1.00");
    case GL_EXTENSIONS:
        return GA("GL_APPLE_framebuffer_multisample GL_APPLE_rgb_422 GL_APPLE_texture_format_BGRA8888 "
                  "GL_APPLE_texture_max_level GL_EXT_blend_minmax GL_EXT_debug_label GL_EXT_debug_marker "
                  "GL_EXT_discard_framebuffer GL_EXT_read_format_bgra GL_EXT_separate_shader_objects "
                  "GL_EXT_shader_texture_lod GL_EXT_texture_filter_anisotropic GL_IMG_read_format "
                  "GL_IMG_texture_compression_pvrtc GL_OES_depth24 GL_OES_depth_texture GL_OES_element_index_uint "
                  "GL_OES_fbo_render_mipmap GL_OES_mapbuffer GL_OES_packed_depth_stencil GL_OES_rgb8_rgba8 "
                  "GL_OES_standard_derivatives GL_OES_texture_float GL_OES_texture_half_float "
                  "GL_OES_vertex_array_object");
    }
    rt_log("[gl] glGetString(0x%x): not a GLES 2 name\n", name);
    return 0;
}

void h_glGetIntegerv(u32 pname, u32 out)
{
    GLint v = 0;
    switch (pname) {
    case 0x8DFB: p_glGetIntegerv(GL_MAX_VERTEX_UNIFORM_COMPONENTS, &v); v /= 4; break;
    case 0x8DFC: p_glGetIntegerv(GL_MAX_VARYING_FLOATS, &v); v /= 4; break;
    case 0x8DFD: p_glGetIntegerv(GL_MAX_FRAGMENT_UNIFORM_COMPONENTS, &v); v /= 4; break;
    case 0x8B9A: v = GL_UNSIGNED_BYTE; break;
    case 0x8B9B: v = GL_RGBA; break;
    case 0x8DF9: v = 0; break;
    case GL_FRAMEBUFFER_BINDING:
        if (!redirect) {
            p_glGetIntegerv(pname, P(out));
            return;
        }
        v = (GLint)redirect->fb;
        break;
    default: p_glGetIntegerv(pname, P(out)); return;
    }
    wr32(out, (u32)v);
}

#define SLIGHT_UNION "struct SLight { vec3 direction; vec3 directionOS; vec4 ambientcolor; vec4 diffusecolor; " \
                     "vec4 position; }"

static int word_at(const char *src, const char *p, const char *w, size_t n)
{
    return !strncmp(p, w, n) && (p == src || !(p[-1] == '_' || isalnum((unsigned char)p[-1]))) &&
           !(p[n] == '_' || isalnum((unsigned char)p[n]));
}

static char *glsl_desktop(const char *src)
{
    static const char head[] = "#version 120\n#define lowp\n#define mediump\n#define highp\n";
    size_t n = strlen(src);
    char *out = malloc(sizeof head + n + sizeof SLIGHT_UNION), *o = out;
    if (!out)
        rt_fatal("out of memory (shader)");
    memcpy(o, head, sizeof head - 1);
    o += sizeof head - 1;
    int slight = 0;
    for (const char *p = src; *p;) {
        if (!slight && word_at(src, p, "struct", 6)) {
            const char *q = p + 6;
            while (*q == ' ' || *q == '\t' || *q == '\r' || *q == '\n')
                q++;
            const char *e = word_at(src, q, "SLight", 6) ? strchr(q, '}') : NULL;
            if (e) {
                memcpy(o, SLIGHT_UNION, sizeof SLIGHT_UNION - 1);
                o += sizeof SLIGHT_UNION - 1;
                p = e + 1;
                slight = 1;
                continue;
            }
        }
        const char *q = p;
        while (*q == ' ' || *q == '\t')
            q++;
        if (!strncmp(q, "#version", 8)) {
            while (*p && *p != '\n')
                p++;
            continue;
        }
        if (!strncmp(p, "precision", 9) && (p == src || !(p[-1] == '_' || isalnum((unsigned char)p[-1]))) &&
            (p[9] == ' ' || p[9] == '\t')) {
            const char *e = strchr(p, ';');
            if (e) {
                p = e + 1;
                continue;
            }
        }
        *o++ = *p++;
    }
    *o = 0;
    return out;
}

#define A2C_EDITS 16
#define A2C_HEAD "float pc_a = 1.0, pc_ref = -2.0;\nuniform float pc_a2c;\n"
#define A2C_TAIL                                                                                      \
    "\nvoid main() { pc_main(); if (pc_a2c > 0.5 && pc_ref > -1.0) gl_FragColor.a = clamp((pc_a - pc_ref) / " \
    "max(fwidth(pc_a), 0.0001) + 0.5, 0.0, 1.0); }\n"

typedef struct {
    size_t pos, a, al, b, bl;
} A2cEdit;

static int is_space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

static int alpha_test(const char *d, size_t at, A2cEdit *e)
{
    size_t i = at;
    while (i > 0 && (is_space(d[i - 1]) || d[i - 1] == '{'))
        i--;
    if (i == 0 || d[i - 1] != ')')
        return 0;
    size_t close = --i;
    int depth = 0;
    for (;;) {
        if (d[i] == ')')
            depth++;
        else if (d[i] == '(' && --depth == 0)
            break;
        if (i == 0)
            return 0;
        i--;
    }
    size_t open = i;
    while (i > 0 && is_space(d[i - 1]))
        i--;
    if (i < 2 || !word_at(d, d + i - 2, "if", 2))
        return 0;
    size_t lt = 0;
    for (size_t k = open + 1; k < close; k++)
        if (d[k] == '<' && d[k + 1] != '<' && d[k - 1] != '<') {
            if (lt)
                return 0;
            lt = k;
        }
    if (!lt)
        return 0;
    size_t b = lt + 1 + (d[lt + 1] == '=');
    *e = (A2cEdit){i - 2, open + 1, lt - open - 1, b, close - b};
    return e->al && e->bl;
}

static char *a2c_rewrite(char *d)
{
    size_t n = strlen(d), m = 0, v = 0;
    for (size_t i = 0; i + 4 <= n && !m; i++) {
        if (!word_at(d, d + i, "main", 4))
            continue;
        size_t k = i + 4, j = i;
        while (is_space(d[k]))
            k++;
        while (j > 0 && is_space(d[j - 1]))
            j--;
        if (d[k] == '(' && j >= 4 && word_at(d, d + j - 4, "void", 4)) {
            m = i;
            v = j - 4;
        }
    }
    A2cEdit ed[A2C_EDITS];
    int ne = 0;
    for (size_t i = m; m && i + 7 <= n && ne < A2C_EDITS; i++)
        if (word_at(d, d + i, "discard", 7) && alpha_test(d, i, &ed[ne]))
            ne++;
    if (!ne)
        return d;
    size_t cap = 2 * n + sizeof A2C_HEAD + sizeof A2C_TAIL + 32 * (size_t)ne + 8;
    char *out = malloc(cap), *o = out;
    if (!out)
        rt_fatal("out of memory (shader)");
    int k = 0;
    for (size_t i = 0; i <= n; i++) {
        if (i == v) {
            memcpy(o, A2C_HEAD, sizeof A2C_HEAD - 1);
            o += sizeof A2C_HEAD - 1;
        }
        if (i == m) {
            memcpy(o, "pc_", 3);
            o += 3;
        }
        if (k < ne && i == ed[k].pos) {
            o += sprintf(o, "pc_a = (%.*s); pc_ref = (%.*s); ", (int)ed[k].al, d + ed[k].a, (int)ed[k].bl, d + ed[k].b);
            k++;
        }
        if (i < n)
            *o++ = d[i];
    }
    memcpy(o, A2C_TAIL, sizeof A2C_TAIL);
    free(d);
    return out;
}

void h_glShaderSource(u32 shader, u32 count, u32 strings, u32 lengths)
{
    size_t total = 1;
    for (u32 i = 0; i < count; i++) {
        const char *s = P(rd32(strings + 4 * i));
        total += lengths && (s32)rd32(lengths + 4 * i) >= 0 ? rd32(lengths + 4 * i) : strlen(s);
    }
    char *all = malloc(total), *a = all;
    if (!all)
        rt_fatal("out of memory (shader)");
    for (u32 i = 0; i < count; i++) {
        const char *s = P(rd32(strings + 4 * i));
        size_t n = lengths && (s32)rd32(lengths + 4 * i) >= 0 ? rd32(lengths + 4 * i) : strlen(s);
        memcpy(a, s, n);
        a += n;
    }
    *a = 0;
    char *d = glsl_desktop(all);
    if (strstr(d, "discard"))
        d = a2c_rewrite(d);
    u32 fx_kind = 0;
    d = fx_shader(d, all, shader < GL_NAMES && shaders[shader].type == GL_VERTEX_SHADER, &fx_kind);
    const GLchar *one = d;
    p_glShaderSource(shader, 1, &one, NULL);
    if (shader < GL_NAMES) {
        shaders[shader].hash = fnv64(FNV_SEED, d, strlen(d));
        shaders[shader].kind = (strstr(all, "bloomThreshold") && strstr(all, "sceneFactor") ? PK_BLOOM : 0) |
                               (strstr(all, "discard") ? PK_CUTOUT : 0) | fx_kind;
    }
    free(d);
    free(all);
}

void h_glClearDepthf(float d)
{
    EaglState *s = eagl_state();
    if (s)
        s->clear_depth = d;
    p_glClearDepth(d);
}
void h_glDepthRangef(float n, float f)
{
    depth_near = n;
    depth_far = f;
    p_glDepthRange(n, f);
}
static void buffer_changed(u32 t)
{
    EaglState *s = eagl_state();
    if (s)
        fx_buffer_changed(t == GL_ELEMENT_ARRAY_BUFFER ? s->element_buffer
                          : t == GL_ARRAY_BUFFER       ? s->array_buffer
                                                       : 0);
}
u32 h_glMapBufferOES(u32 target, u32 access)
{
    buffer_changed(target);
    return GA(p_glMapBuffer(target, access));
}
u32 h_glUnmapBufferOES(u32 target) { return p_glUnmapBuffer(target); }
static void drawn(void)
{
    EaglState *s = eagl_state();
    if (s)
        s->draws++;
}

void h_glDiscardFramebufferEXT(u32 target, u32 n, u32 list) { (void)target, (void)n, (void)list; }
void h_glRenderbufferStorageMultisampleAPPLE(u32 t, u32 samples, u32 fmt, u32 w, u32 h)
{
    p_glRenderbufferStorageMultisample(t, (GLsizei)samples, fmt, (GLsizei)w, (GLsizei)h);
}

static void color_size(GLenum target, GLint *w, GLint *h)
{
    GLint type = 0, name = 0;
    *w = *h = 0;
    p_glGetFramebufferAttachmentParameteriv(target, GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE, &type);
    p_glGetFramebufferAttachmentParameteriv(target, GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME, &name);
    if (type != GL_RENDERBUFFER)
        return;
    GLint old = 0;
    p_glGetIntegerv(GL_RENDERBUFFER_BINDING, &old);
    p_glBindRenderbuffer(GL_RENDERBUFFER, (GLuint)name);
    p_glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_WIDTH, w);
    p_glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_HEIGHT, h);
    p_glBindRenderbuffer(GL_RENDERBUFFER, (GLuint)old);
}

void h_glResolveMultisampleFramebufferAPPLE(void)
{
    GLint w, h;
    color_size(GL_READ_FRAMEBUFFER, &w, &h);
    p_glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    drawn();
}

void h_glBindBuffer(u32 target, u32 b)
{
    EaglState *s = eagl_state();
    if (s && target == GL_ARRAY_BUFFER)
        s->array_buffer = b;
    else if (s && target == GL_ELEMENT_ARRAY_BUFFER)
        s->element_buffer = b;
    p_glBindBuffer(target, b);
}
static void ms_free(MsShadow *m)
{
    p_glDeleteFramebuffers(1, &m->ms);
    p_glDeleteRenderbuffers(1, &m->color);
    p_glDeleteRenderbuffers(1, &m->depth);
    if (redirect == m)
        redirect = NULL;
    memset(m, 0, sizeof *m);
}

static void ms_drop_fb(u32 fb)
{
    SDL_GLContext ctx = SDL_GL_GetCurrentContext();
    for (int i = 0; i < MS_SHADOWS; i++)
        if (shadows[i].fb == fb && shadows[i].ctx == ctx)
            ms_free(&shadows[i]);
    if (fb < GL_NAMES)
        fb_kind[fb] = FB_UNKNOWN;
}

static void ms_resolve(const MsShadow *m)
{
    EaglState *s = eagl_state();
    int scissor = s && s->scissor_test, masked = s && s->color_mask_off;
    if (scissor)
        p_glDisable(GL_SCISSOR_TEST);
    if (masked)
        p_glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    p_glBindFramebuffer(GL_READ_FRAMEBUFFER, m->ms);
    p_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, m->fb);
    p_glBlitFramebuffer(0, 0, m->w, m->h, 0, 0, m->w, m->h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    if (scissor)
        p_glEnable(GL_SCISSOR_TEST);
    if (masked)
        p_glColorMask(!(s->color_mask_off & 1), !(s->color_mask_off & 2), !(s->color_mask_off & 4),
                      !(s->color_mask_off & 8));
}

static int ms_kind(u32 fb, GLint *tex, GLint *depth)
{
    GLint ctype = 0, dtype = 0;
    p_glBindFramebuffer(GL_FRAMEBUFFER, fb);
    p_glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE,
                                            &ctype);
    if (ctype == GL_NONE)
        return FB_UNKNOWN;
    p_glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE,
                                            &dtype);
    if (ctype != GL_TEXTURE || dtype != GL_RENDERBUFFER)
        return FB_PLAIN;
    p_glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME,
                                            tex);
    p_glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME,
                                            depth);
    return FB_SCENE;
}

static MsShadow *ms_new(u32 fb, int samples, GLint tex, GLint game_depth)
{
    MsShadow *m = NULL;
    for (int i = 0; i < MS_SHADOWS && !m; i++)
        if (!shadows[i].fb)
            m = &shadows[i];
    if (!m)
        return NULL;
    EaglState *s = eagl_state();
    GLint w = 0, h = 0, dfmt = 0, cfmt = 0, old_tex = 0;
    p_glBindRenderbuffer(GL_RENDERBUFFER, (GLuint)game_depth);
    p_glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_WIDTH, &w);
    p_glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_HEIGHT, &h);
    p_glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_INTERNAL_FORMAT, &dfmt);
    p_glGetIntegerv(GL_TEXTURE_BINDING_2D, &old_tex);
    p_glBindTexture(GL_TEXTURE_2D, (GLuint)tex);
    p_glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_INTERNAL_FORMAT, &cfmt);
    p_glBindTexture(GL_TEXTURE_2D, (GLuint)old_tex);
    *m = (MsShadow){fb, 0, 0, 0, (u32)game_depth, w, h, samples, SDL_GL_GetCurrentContext()};
    p_glGenRenderbuffers(1, &m->color);
    p_glBindRenderbuffer(GL_RENDERBUFFER, m->color);
    p_glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, cfmt == GL_RGB || cfmt == GL_RGB8 ? GL_RGB8 : GL_RGBA8,
                                       w, h);
    p_glGenRenderbuffers(1, &m->depth);
    p_glBindRenderbuffer(GL_RENDERBUFFER, m->depth);
    p_glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, (GLenum)dfmt, w, h);
    p_glBindRenderbuffer(GL_RENDERBUFFER, s ? s->renderbuffer : 0);
    p_glGenFramebuffers(1, &m->ms);
    p_glBindFramebuffer(GL_FRAMEBUFFER, m->ms);
    p_glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, m->color);
    p_glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, m->depth);
    if (dfmt == GL_DEPTH24_STENCIL8 || dfmt == GL_DEPTH_STENCIL)
        p_glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, m->depth);
    GLenum st = p_glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (st != GL_FRAMEBUFFER_COMPLETE || w <= 0 || h <= 0) {
        rt_log("[gl] %dx multisampling refused for framebuffer %u (%dx%d, color 0x%x, depth 0x%x): status 0x%x\n",
               samples, fb, w, h, cfmt, dfmt, st);
        ms_free(m);
        fb_kind[fb] = FB_PLAIN;
        return NULL;
    }
    rt_log("[gl] framebuffer %u (%dx%d scene target) drawn with %dx multisampling\n", fb, w, h, samples);
    return m;
}

static int ms_samples(void) { return (int)msaa_want < msaa_max ? (int)msaa_want : msaa_max; }

static const Scene *scene_of(u32 fb, u32 tex)
{
    for (int i = 0; i < SCENES; i++)
        if (scenes[i].fb && (fb ? scenes[i].fb == fb : scenes[i].tex == tex) && fb_kind[scenes[i].fb] == FB_SCENE)
            return &scenes[i];
    return NULL;
}

static int in_scene(void)
{
    EaglState *s = eagl_state();
    return s && s->framebuffer < GL_NAMES && fb_kind[s->framebuffer] == FB_SCENE;
}

static u32 cap_bit(u32 c)
{
    return c == GL_BLEND          ? FX_CAP_BLEND
           : c == GL_DEPTH_TEST   ? FX_CAP_DEPTH
           : c == GL_CULL_FACE    ? FX_CAP_CULL
           : c == GL_STENCIL_TEST ? FX_CAP_STENCIL
                                  : 0;
}

static void scene_note(u32 fb, GLint tex, GLint depth)
{
    EaglState *s = eagl_state();
    Scene *sc = NULL;
    for (int i = 0; i < SCENES && !sc; i++)
        if (scenes[i].fb == fb || fb_kind[scenes[i].fb] != FB_SCENE)
            sc = &scenes[i];
    if (!sc)
        return;
    GLint w = 0, h = 0, fmt = 0, cfmt = 0, old_tex = 0;
    p_glBindRenderbuffer(GL_RENDERBUFFER, (GLuint)depth);
    p_glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_WIDTH, &w);
    p_glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_HEIGHT, &h);
    p_glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_INTERNAL_FORMAT, &fmt);
    p_glBindRenderbuffer(GL_RENDERBUFFER, s ? s->renderbuffer : 0);
    p_glGetIntegerv(GL_TEXTURE_BINDING_2D, &old_tex);
    p_glBindTexture(GL_TEXTURE_2D, (GLuint)tex);
    p_glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_INTERNAL_FORMAT, &cfmt);
    p_glBindTexture(GL_TEXTURE_2D, (GLuint)old_tex);
    *sc = (Scene){fb, (u32)tex, (u32)depth, (u32)fmt, cfmt == GL_RGB || cfmt == GL_RGB8 ? GL_RGB8 : GL_RGBA8, w, h};
}

static MsShadow *ms_for(u32 fb)
{
    int samples = ms_samples();
    SDL_GLContext ctx = SDL_GL_GetCurrentContext();
    for (int i = 0; i < MS_SHADOWS; i++)
        if (shadows[i].fb && shadows[i].ctx == ctx && shadows[i].samples != samples)
            ms_free(&shadows[i]);
    if (!fb || fb >= GL_NAMES || fb_kind[fb] == FB_PLAIN)
        return NULL;
    if (fb_kind[fb] == FB_UNKNOWN) {
        GLint tex = 0, depth = 0;
        fb_kind[fb] = (u8)ms_kind(fb, &tex, &depth);
        if (fb_kind[fb] == FB_SCENE)
            scene_note(fb, tex, depth);
    }
    const Scene *sc = scene_of(fb, 0);
    if (samples < 2 || !sc)
        return NULL;
    for (int i = 0; i < MS_SHADOWS; i++)
        if (shadows[i].fb == fb && shadows[i].ctx == ctx)
            return &shadows[i];
    return ms_new(fb, samples, (GLint)sc->tex, (GLint)sc->depth);
}

static void aniso_apply(GLenum target, u32 tex)
{
    int want = (int)aniso_want;
    if (!aniso_max)
        return;
    if (tex && tex < ANISO_NAMES)
        aniso_tex[tex] = 1;
    p_glTexParameterf(target, GL_TEXTURE_MAX_ANISOTROPY, (GLfloat)(want < 1 ? 1 : want > aniso_max ? aniso_max : want));
}

static void aniso_refresh(void)
{
    GLint old = 0;
    if (!InterlockedExchange(&aniso_dirty, 0) || !aniso_max)
        return;
    p_glGetIntegerv(GL_TEXTURE_BINDING_2D, &old);
    int n = 0;
    for (u32 t = 1; t < ANISO_NAMES; t++)
        if (aniso_tex[t]) {
            p_glBindTexture(GL_TEXTURE_2D, t);
            aniso_apply(GL_TEXTURE_2D, t);
            n++;
        }
    p_glBindTexture(GL_TEXTURE_2D, (GLuint)old);
    rt_log("[gl] anisotropic filtering %dx on %d textures\n", (int)aniso_want, n);
}

void gles2_bind_game_fb(void)
{
    EaglState *s = eagl_state();
    p_glBindFramebuffer(GL_FRAMEBUFFER, redirect ? redirect->ms : s ? s->framebuffer : 0);
}

int gles2_scene_read(u32 *fb, int *w, int *h, u32 *depth_format, u32 *color_format)
{
    EaglState *s = eagl_state();
    const Scene *sc = s && s->framebuffer < GL_NAMES ? scene_of(s->framebuffer, 0) : NULL;
    if (!sc)
        return 0;
    *fb = redirect ? redirect->ms : sc->fb;
    *w = sc->w, *h = sc->h, *depth_format = sc->format, *color_format = sc->color;
    return 1;
}

void h_glBindFramebuffer(u32 target, u32 fb)
{
    EaglState *s = eagl_state();
    if (s)
        s->framebuffer = fb;
    aniso_refresh();
    if (redirect && (redirect->fb != fb || redirect->samples != ms_samples()))
        ms_resolve(redirect);
    redirect = ms_for(fb);
    p_glBindFramebuffer(target, redirect ? redirect->ms : fb);
}
void h_glBindRenderbuffer(u32 target, u32 rb)
{
    EaglState *s = eagl_state();
    if (s)
        s->renderbuffer = rb;
    p_glBindRenderbuffer(target, rb);
}
void h_glUseProgram(u32 p)
{
    EaglState *s = eagl_state();
    if (s)
        s->program = p;
    p_glUseProgram(p);
}
static __thread u32 chain_w, chain_h, chain_ifmt;

void h_glActiveTexture(u32 t)
{
    EaglState *s = eagl_state();
    if (s)
        s->active_texture = t;
    chain_w = 0;
    p_glActiveTexture(t);
}
void h_glEnableVertexAttribArray(u32 i)
{
    EaglState *s = eagl_state();
    if (s && i < EAGL_ATTRIBS)
        s->attrib[i].enabled = 1;
    p_glEnableVertexAttribArray(i);
}
void h_glDisableVertexAttribArray(u32 i)
{
    EaglState *s = eagl_state();
    if (s && i < EAGL_ATTRIBS)
        s->attrib[i].enabled = 0;
    p_glDisableVertexAttribArray(i);
}
void h_glVertexAttribPointer(u32 i, u32 size, u32 type, u32 norm, u32 stride, u32 ptr)
{
    EaglState *s = eagl_state();
    if (s && i < EAGL_ATTRIBS)
        s->attrib[i] = (EaglAttrib){s->attrib[i].enabled, size, type, norm & 0xff, stride, ptr, s->array_buffer};
    p_glVertexAttribPointer(i, (GLint)size, type, (GLboolean)norm, (GLsizei)stride, P(ptr));
}

static __thread u32 unflushed;

static u32 mip_side(u32 v, u32 lv) { return v >> lv ? v >> lv : 1u; }

static void tex_image(u32 t, u32 lv, u32 ifmt, u32 w, u32 h, u32 border, u32 fmt, u32 type, const void *pix)
{
    int rgba = t == GL_TEXTURE_2D && !border && pix && fmt == GL_RGBA && type == GL_UNSIGNED_BYTE;
    if (rgba && chain_w && lv && ifmt == chain_ifmt && w == mip_side(chain_w, lv) && h == mip_side(chain_h, lv)) {
        p_glTexSubImage2D(t, (GLint)lv, 0, 0, (GLsizei)w, (GLsizei)h, fmt, type, pix);
        return;
    }
    chain_w = 0;
    if (rgba && !lv && w * h >= MIP_CHAIN_MIN && !ui_is_main_thread()) {
        u32 n = 1;
        while ((w >> n) || (h >> n))
            n++;
        for (u32 k = n - 1; k > 0; k--)
            p_glTexImage2D(t, (GLint)k, (GLint)ifmt, (GLsizei)mip_side(w, k), (GLsizei)mip_side(h, k), 0, fmt, type, NULL);
        chain_w = w, chain_h = h, chain_ifmt = ifmt;
    }
    p_glTexImage2D(t, (GLint)lv, (GLint)ifmt, (GLsizei)w, (GLsizei)h, (GLint)border, fmt, type, pix);
}

void gles2_flush_uploads(void)
{
    if (unflushed) {
        unflushed = 0;
        p_glFlush();
    }
}

static void uploaded(void)
{
    if (!ui_is_main_thread() && ++unflushed >= UPLOAD_FLUSH_BATCH)
        gles2_flush_uploads();
}

typedef struct {
    u32 tex, w, h;
    u8 *pix;
} AlphaShadow;
static AlphaShadow alpha_shadows[ALPHA_SHADOWS];
static volatile LONG alpha_live;
static SRWLOCK alpha_lock = SRWLOCK_INIT;

static u32 bound_texture(void)
{
    GLint t = 0;
    p_glGetIntegerv(GL_TEXTURE_BINDING_2D, &t);
    return (u32)t;
}

static AlphaShadow *alpha_find(u32 tex)
{
    for (int i = 0; tex && i < ALPHA_SHADOWS; i++)
        if (alpha_shadows[i].tex == tex)
            return &alpha_shadows[i];
    return NULL;
}

static void alpha_drop(AlphaShadow *a)
{
    if (!a)
        return;
    free(a->pix);
    *a = (AlphaShadow){0};
    alpha_live--;
}

static void alpha_new(u32 tex, u32 w, u32 h, u32 p)
{
    AlphaShadow *a = NULL;
    for (int i = 0; tex && !a && i < ALPHA_SHADOWS; i++)
        if (!alpha_shadows[i].tex)
            a = &alpha_shadows[i];
    if (!a)
        return;
    *a = (AlphaShadow){tex, w, h, p ? malloc((size_t)w * h) : NULL};
    if (a->pix)
        memcpy(a->pix, GP(p), (size_t)w * h);
    alpha_live++;
}

static int alpha_kind(u32 fmt, u32 type, u32 w, u32 h)
{
    return fmt == GL_ALPHA && type == GL_UNSIGNED_BYTE && w % 16 == 0 && w <= ALPHA_SHADOW_MAX &&
           h <= ALPHA_SHADOW_MAX && w * h >= ALPHA_SHADOW_MIN;
}

static int row_same(const u8 *a, const u8 *b, u32 n)
{
    __m128i acc = _mm_setzero_si128();
    for (u32 i = 0; i < n; i += 16)
        acc = _mm_or_si128(acc, _mm_xor_si128(_mm_loadu_si128((const __m128i *)(a + i)),
                                              _mm_loadu_si128((const __m128i *)(b + i))));
    return _mm_movemask_epi8(_mm_cmpeq_epi8(acc, _mm_setzero_si128())) == 0xffff;
}

static void alpha_rows(AlphaShadow *a, u32 x, u32 y, u32 w, u32 h, const u8 *src)
{
    u8 *dst = a->pix + (size_t)y * a->w + x;
    u32 top = 0, end = h;
    while (top < h && row_same(dst + (size_t)top * a->w, src + (size_t)top * w, w))
        top++;
    while (end > top && row_same(dst + (size_t)(end - 1) * a->w, src + (size_t)(end - 1) * w, w))
        end--;
    for (u32 r = top; r < end; r++)
        memcpy(dst + (size_t)r * a->w, src + (size_t)r * w, w);
    if (end > top)
        p_glTexSubImage2D(GL_TEXTURE_2D, 0, (GLint)x, (GLint)(y + top), (GLsizei)w, (GLsizei)(end - top), GL_ALPHA,
                          GL_UNSIGNED_BYTE, src + (size_t)top * w);
}

static void alpha_forget_bound(u32 t, u32 lv)
{
    if (!alpha_live || t != GL_TEXTURE_2D || lv)
        return;
    AcquireSRWLockExclusive(&alpha_lock);
    alpha_drop(alpha_find(bound_texture()));
    ReleaseSRWLockExclusive(&alpha_lock);
}

static int pvrtc(u32 fmt) { return fmt >= 0x8C00 && fmt <= 0x8C03; }
static u8 *pvrtc_level(const char *call, u32 fmt, u32 w, u32 h, u32 size, u32 data)
{
    u8 *rgba = data ? pvrtc_rgba(GP(data), size, (int)(fmt & 1), w, h) : NULL;
    if (!rgba)
        rt_log("[gl] %s: PVRTC 0x%x %ux%u with %u bytes at 0x%08x not decoded (needs %u bytes, power-of-two size)\n",
               call, fmt, w, h, size, data, pvrtc_size((int)(fmt & 1), w, h));
    return rgba;
}
void h_glCompressedTexImage2D(u32 t, u32 lv, u32 fmt, u32 w, u32 h, u32 border, u32 size, u32 data)
{
    alpha_forget_bound(t, lv);
    if (t == GL_TEXTURE_2D && !lv && data)
        fx_texture(w, h, GP(data), size);
    if (pvrtc(fmt)) {
        u8 *rgba = pvrtc_level("glCompressedTexImage2D", fmt, w, h, size, data);
        if (rgba)
            tex_image(t, lv, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
        free(rgba);
    } else {
        p_glCompressedTexImage2D(t, (GLint)lv, fmt, (GLsizei)w, (GLsizei)h, (GLint)border, (GLsizei)size, P(data));
    }
    uploaded();
}
void h_glCompressedTexSubImage2D(u32 t, u32 lv, u32 x, u32 y, u32 w, u32 h, u32 fmt, u32 size, u32 data)
{
    if (pvrtc(fmt)) {
        u8 *rgba = x || y ? NULL : pvrtc_level("glCompressedTexSubImage2D", fmt, w, h, size, data);
        if (x || y)
            rt_log("[gl] glCompressedTexSubImage2D: PVRTC at offset %u,%u (GL_INVALID_VALUE on GLES)\n", x, y);
        if (rgba)
            p_glTexSubImage2D(t, (GLint)lv, 0, 0, (GLsizei)w, (GLsizei)h, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
        free(rgba);
    } else {
        p_glCompressedTexSubImage2D(t, (GLint)lv, (GLint)x, (GLint)y, (GLsizei)w, (GLsizei)h, fmt, (GLsizei)size,
                                    P(data));
    }
    uploaded();
}

static void uni_reset(u32 p)
{
    if (p >= GL_NAMES)
        return;
    for (u32 i = 0; i < progs[p].nuni; i++)
        free(progs[p].uni[i].data);
    free(progs[p].uni);
    progs[p].uni = NULL;
    progs[p].nuni = 0;
}

static UniSlot *uni_slot(u32 p, u32 loc)
{
    Prog *g = &progs[p];
    if (loc >= g->nuni) {
        u32 n = loc + 16;
        UniSlot *u = realloc(g->uni, n * sizeof *u);
        if (!u)
            return NULL;
        memset(u + g->nuni, 0, (n - g->nuni) * sizeof *u);
        g->uni = u;
        g->nuni = n;
    }
    return &g->uni[loc];
}

static int uni_same(u32 kind, u32 loc, u32 count, const void *v, u32 len)
{
    EaglState *s = eagl_state();
    u32 p = s ? s->program : 0;
    if (!p || p >= GL_NAMES || !count || loc >= GL_NAMES || count > GL_NAMES - loc)
        return 0;
    if (!uni_slot(p, loc + count - 1))
        return 0;
    UniSlot *u = &progs[p].uni[loc];
    if (u->owner) {
        progs[p].uni[u->owner - 1].len = 0;
        u->owner = 0;
    }
    if (u->kind == kind && u->len == len && !memcmp(u->data, v, len))
        return 1;
    if (u->len != len) {
        u8 *d = realloc(u->data, len);
        if (!d) {
            u->len = 0;
            return 0;
        }
        u->data = d;
    }
    memcpy(u->data, v, len);
    u->kind = kind;
    u->len = len;
    for (u32 i = 1; i < count; i++) {
        UniSlot *e = &progs[p].uni[loc + i];
        e->len = 0;
        e->owner = loc + 1;
    }
    return 0;
}

u32 gles2_uniform_slots(u32 prog) { return prog < GL_NAMES ? progs[prog].nuni : 0; }

const void *gles2_uniform_value(u32 prog, u32 loc, u32 *kind, u32 *len)
{
    if (prog >= GL_NAMES || loc >= progs[prog].nuni || !progs[prog].uni[loc].len)
        return NULL;
    *kind = progs[prog].uni[loc].kind;
    *len = progs[prog].uni[loc].len;
    return progs[prog].uni[loc].data;
}

void gles2_uniform_apply(u32 kind, u32 loc, const void *v, u32 len)
{
    GLint l = (GLint)loc;
    switch (kind) {
    case 1:
    case 3: p_glUniform1fv(l, (GLsizei)(len / 4), v); break;
    case 2:
    case 4: p_glUniform1iv(l, (GLsizei)(len / 4), v); break;
    case 5: p_glUniform2fv(l, (GLsizei)(len / 8), v); break;
    case 6: p_glUniform2iv(l, (GLsizei)(len / 8), v); break;
    case 7: p_glUniform3fv(l, (GLsizei)(len / 12), v); break;
    case 8: p_glUniform3iv(l, (GLsizei)(len / 12), v); break;
    case 9: p_glUniform4fv(l, (GLsizei)(len / 16), v); break;
    case 10: p_glUniform4iv(l, (GLsizei)(len / 16), v); break;
    case 13:
    case 14: p_glUniformMatrix4fv(l, (GLsizei)(len / 64), kind == 14, v); break;
    }
}

static void compile_now(u32 s)
{
    if (s < GL_NAMES)
        shaders[s].pending = 0;
    p_glCompileShader(s);
    GLint ok = 0, n = 0;
    p_glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (ok)
        return;
    char log[2048] = "", src[4096] = "";
    p_glGetShaderInfoLog(s, sizeof log, NULL, log);
    p_glGetShaderSource(s, sizeof src, &n, src);
    rt_unimpl("GLSL ES shader the desktop compiler refuses", rt_cpu()->r[14]);
    rt_log("[gl] shader %u does not compile:\n%s\n--- source ---\n%s\n---\n", s, log, src);
}

static void compile_pending(u32 s)
{
    if (s < GL_NAMES && shaders[s].pending)
        compile_now(s);
}

static void pb_path(u64 key, char *out, size_t n)
{
    snprintf(out, n, "%s" RT_SEP "%s%016llx.bin", pb_dir, pb_tag, (unsigned long long)key);
}

static int pb_load(u32 p, u64 key)
{
    char path[MAX_PATH * 2];
    u32 head[4];
    u8 *data = NULL;
    int ok = 0;
    pb_path(key, path, sizeof path);
    FILE *f = fopen(path, "rb");
    if (!f)
        return 0;
    if (fread(head, sizeof head, 1, f) != 1 || head[0] != PB_MAGIC || !head[2] || head[2] > PB_MAX_BYTES)
        goto cleanup;
    data = malloc(head[2]);
    if (!data || fread(data, 1, head[2], f) != head[2] || (u32)fnv64(FNV_SEED, data, head[2]) != head[3])
        goto cleanup;
    p_glProgramBinary(p, head[1], data, (GLsizei)head[2]);
    GLint linked = 0;
    p_glGetProgramiv(p, GL_LINK_STATUS, &linked);
    ok = linked != 0;
cleanup:
    fclose(f);
    free(data);
    return ok;
}

static void pb_save(u32 p, u64 key)
{
    GLint len = 0;
    GLenum fmt = 0;
    u8 *data = NULL;
    char path[MAX_PATH * 2], tmp[MAX_PATH * 2 + 16];
    p_glGetProgramiv(p, GL_PROGRAM_BINARY_LENGTH, &len);
    if (len <= 0 || (u32)len > PB_MAX_BYTES || !(data = malloc((size_t)len)))
        goto cleanup;
    p_glGetProgramBinary(p, len, &len, &fmt, data);
    if (len <= 0)
        goto cleanup;
    u32 head[4] = {PB_MAGIC, fmt, (u32)len, (u32)fnv64(FNV_SEED, data, (size_t)len)};
    pb_path(key, path, sizeof path);
    snprintf(tmp, sizeof tmp, "%s.%lu", path, GetCurrentThreadId());
    FILE *f = fopen(tmp, "wb");
    if (!f)
        goto cleanup;
    int ok = fwrite(head, sizeof head, 1, f) == 1 && fwrite(data, 1, (size_t)len, f) == (size_t)len;
    ok &= !fclose(f);
    if (!ok || !MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileA(tmp);
        static int said;
        if (!said++)
            rt_log("[gl] program binary %s not written\n", path);
    }
cleanup:
    free(data);
}

void h_glAttachShader(u32 p, u32 s)
{
    if (p < GL_NAMES && progs[p].nshaders < PROG_SHADERS)
        progs[p].shader[progs[p].nshaders++] = s;
    else if (p < GL_NAMES)
        progs[p].overflow = 1;
    if (p >= GL_NAMES || progs[p].overflow)
        compile_pending(s);
    p_glAttachShader(p, s);
}
void h_glBindTexture(u32 t, u32 x)
{
    EaglState *s = eagl_state();
    if (s && t == GL_TEXTURE_2D && (s->active_texture == GL_TEXTURE0 || !s->active_texture))
        s->tex0 = x;
    u32 unit = s && s->active_texture ? s->active_texture - GL_TEXTURE0 : 0;
    if (s && unit < EAGL_UNITS && t == GL_TEXTURE_2D)
        s->tex2d[unit] = x;
    else if (s && unit < EAGL_UNITS && t == GL_TEXTURE_CUBE_MAP)
        s->texcube[unit] = x;
    chain_w = 0;
    p_glBindTexture(t, x);
}
void h_glBlendColor(float r, float g, float b, float a) { p_glBlendColor(r, g, b, a); }
void h_glBlendEquation(u32 m)
{
    EaglState *s = eagl_state();
    if (s)
        s->blend_eq = m;
    p_glBlendEquation(m);
}
void h_glBlendFunc(u32 sf, u32 df)
{
    EaglState *s = eagl_state();
    if (s)
        s->blend_src = sf, s->blend_dst = df;
    p_glBlendFunc(sf, df);
}
void h_glBufferData(u32 t, u32 n, u32 d, u32 u)
{
    buffer_changed(t);
    p_glBufferData(t, (GLsizeiptr)n, P(d), u);
}
void h_glBufferSubData(u32 t, u32 o, u32 n, u32 d)
{
    buffer_changed(t);
    p_glBufferSubData(t, (GLintptr)o, (GLsizeiptr)n, P(d));
}
u32 h_glCheckFramebufferStatus(u32 t) { return p_glCheckFramebufferStatus(t); }
void h_glClear(u32 m) { p_glClear(m); drawn(); }
void h_glClearColor(float r, float g, float b, float a)
{
    EaglState *s = eagl_state();
    if (s)
        s->clear_color[0] = r, s->clear_color[1] = g, s->clear_color[2] = b, s->clear_color[3] = a;
    p_glClearColor(r, g, b, a);
}
void h_glClearStencil(u32 s) { p_glClearStencil((GLint)s); }
void h_glColorMask(u32 r, u32 g, u32 b, u32 a)
{
    EaglState *s = eagl_state();
    if (s)
        s->color_mask_off = !(r & 0xff) | !(g & 0xff) << 1 | !(b & 0xff) << 2 | !(a & 0xff) << 3;
    p_glColorMask((GLboolean)r, (GLboolean)g, (GLboolean)b, (GLboolean)a);
}
void h_glCompileShader(u32 s)
{
    if (pb_on && s < GL_NAMES)
        shaders[s].pending = 1;
    else
        compile_now(s);
}
static void ms_read_begin(void)
{
    if (!redirect)
        return;
    ms_resolve(redirect);
    p_glBindFramebuffer(GL_FRAMEBUFFER, redirect->fb);
}

static void ms_read_end(void)
{
    if (redirect)
        p_glBindFramebuffer(GL_FRAMEBUFFER, redirect->ms);
}

void h_glCopyTexSubImage2D(u32 t, u32 lv, u32 xo, u32 yo, u32 x, u32 y, u32 w, u32 h)
{
    ms_read_begin();
    alpha_forget_bound(t, lv);
    p_glCopyTexSubImage2D(t, (GLint)lv, (GLint)xo, (GLint)yo, (GLint)x, (GLint)y, (GLsizei)w, (GLsizei)h);
    ms_read_end();
}
u32 h_glCreateProgram(void)
{
    u32 p = p_glCreateProgram();
    uni_reset(p);
    if (p < GL_NAMES)
        progs[p].nshaders = progs[p].overflow = 0;
    return p;
}
u32 h_glCreateShader(u32 t)
{
    u32 s = p_glCreateShader(t);
    if (s < GL_NAMES)
        shaders[s] = (Shader){0, 0, 0, t};
    return s;
}
void h_glCullFace(u32 m)
{
    EaglState *s = eagl_state();
    if (s)
        s->cull = m;
    p_glCullFace(m);
}
void h_glDeleteBuffers(u32 n, u32 p)
{
    for (u32 i = 0; i < n; i++)
        fx_buffer_changed(rd32(p + i * 4));
    p_glDeleteBuffers((GLsizei)n, P(p));
}
void h_glDeleteFramebuffers(u32 n, u32 p)
{
    for (u32 i = 0; i < n; i++) {
        u32 fb = rd32(p + i * 4);
        if (redirect && redirect->fb == fb)
            p_glBindFramebuffer(GL_FRAMEBUFFER, 0);
        ms_drop_fb(fb);
    }
    p_glDeleteFramebuffers((GLsizei)n, P(p));
}
void h_glDeleteProgram(u32 p)
{
    uni_reset(p);
    p_glDeleteProgram(p);
}
void h_glDeleteRenderbuffers(u32 n, u32 p) { p_glDeleteRenderbuffers((GLsizei)n, P(p)); }
void h_glDeleteShader(u32 s) { p_glDeleteShader(s); }
void h_glDeleteTextures(u32 n, u32 p)
{
    for (u32 i = 0; i < n; i++) {
        u32 t = rd32(p + i * 4);
        if (t < ANISO_NAMES)
            aniso_tex[t] = 0;
        fx_texture_deleted(t);
    }
    if (alpha_live) {
        AcquireSRWLockExclusive(&alpha_lock);
        for (u32 i = 0; i < n && i < GL_NAMES; i++)
            alpha_drop(alpha_find(rd32(p + i * 4)));
        ReleaseSRWLockExclusive(&alpha_lock);
    }
    p_glDeleteTextures((GLsizei)n, P(p));
}
void h_glDepthFunc(u32 f)
{
    EaglState *s = eagl_state();
    if (s)
        s->depth_func = f;
    p_glDepthFunc(f);
}
void h_glDepthMask(u32 m)
{
    EaglState *s = eagl_state();
    if (s)
        s->depth_mask = (m & 0xff) != 0;
    p_glDepthMask((GLboolean)m);
}
void h_glDisable(u32 c)
{
    EaglState *s = eagl_state();
    if (s && c == GL_SCISSOR_TEST)
        s->scissor_test = 0;
    if (s)
        s->caps &= ~cap_bit(c);
    p_glDisable(c);
}
static int draw_begin(FxFrame *f)
{
    EaglState *s = eagl_state();
    u32 p = s ? s->program : 0;
    if (!s || p >= GL_NAMES || !progs[p].kind)
        return 0;
    if (progs[p].kind & PK_CUTOUT) {
        if (!redirect || (s->caps & FX_CAP_BLEND) || s->color_mask_off)
            return 0;
        p_glUniform1f((GLint)progs[p].a2c - 1, 1.0f);
        p_glEnable(GL_SAMPLE_ALPHA_TO_COVERAGE);
        return DRAW_A2C;
    }
    const Scene *sc = redirect || s->color_mask_off ? NULL : scene_of(0, s->tex0);
    if (!sc)
        return 0;
    MsShadow *m = NULL;
    SDL_GLContext ctx = SDL_GL_GetCurrentContext();
    for (int i = 0; i < MS_SHADOWS && !m; i++)
        if (shadows[i].fb == sc->fb && shadows[i].ctx == ctx)
            m = &shadows[i];
    *f = (FxFrame){sc->tex, m ? m->ms : sc->fb, sc->format, s->framebuffer, p,
                   s->caps | (s->scissor_test ? FX_CAP_SCISSOR : 0),
                   s->active_texture ? s->active_texture : GL_TEXTURE0, progs[p].bloom_factor, sc->w, sc->h,
                   {viewport[0], viewport[1], viewport[2], viewport[3]}, bloom_factor};
    return fx_frame_begin(f);
}

static void draw_end(int mode, const FxFrame *f)
{
    if (mode == DRAW_A2C) {
        EaglState *s = eagl_state();
        p_glUniform1f((GLint)progs[s->program].a2c - 1, 0.0f);
        p_glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);
        return;
    }
    fx_frame_end(f, mode);
}

static const float *uni_floats(u32 p, u32 loc, u32 bytes)
{
    u32 kind = 0, len = 0;
    const void *v = loc ? gles2_uniform_value(p, loc - 1, &kind, &len) : NULL;
    return v && len == bytes ? v : NULL;
}

static int scene_draw(int elements, u32 m, u32 n, u32 t, u32 at)
{
    EaglState *s = eagl_state();
    u32 p = s ? s->program : 0;
    if (!s || !p || p >= GL_NAMES)
        return FX_DRAW;
    const Prog *g = &progs[p];
    FxDraw d = {s, uni_floats(p, g->wvp, 64), uni_floats(p, g->light_dir, 12), uni_floats(p, g->light_col, 16),
                 p, g->kind, g->wvp, g->pos, (u32)elements, m, n, t, at,
                 s->framebuffer < GL_NAMES && fb_kind[s->framebuffer] == FB_SCENE,
                 {viewport[0], viewport[1], viewport[2], viewport[3]}, {depth_near, depth_far}};
    return fx_draw(&d);
}

void h_glDrawArrays(u32 m, u32 f, u32 n)
{
    int fx = scene_draw(0, m, n, 0, f);
    if (fx == FX_SKIP) {
        drawn();
        return;
    }
    FxFrame pf;
    int mode = fx == FX_FRAME ? draw_begin(&pf) : 0;
    p_glDrawArrays(m, (GLint)f, (GLsizei)n);
    if (mode)
        draw_end(mode, &pf);
    drawn();
}
void h_glDrawElements(u32 m, u32 n, u32 t, u32 i)
{
    int fx = scene_draw(1, m, n, t, i);
    if (fx == FX_SKIP) {
        drawn();
        return;
    }
    FxFrame pf;
    int mode = fx == FX_FRAME ? draw_begin(&pf) : 0;
    p_glDrawElements(m, (GLsizei)n, t, P(i));
    if (mode)
        draw_end(mode, &pf);
    drawn();
}
void h_glEnable(u32 c)
{
    EaglState *s = eagl_state();
    if (s && c == GL_SCISSOR_TEST)
        s->scissor_test = 1;
    if (s)
        s->caps |= cap_bit(c);
    p_glEnable(c);
}
void h_glFinish(void)
{
    unflushed = 0;
    p_glFinish();
}
void h_glFlush(void)
{
    unflushed = 0;
    p_glFlush();
}
static void ms_attach_begin(void)
{
    EaglState *s = eagl_state();
    u32 fb = redirect ? redirect->fb : s ? s->framebuffer : 0;
    if (redirect)
        p_glBindFramebuffer(GL_FRAMEBUFFER, fb);
    ms_drop_fb(fb);
}
void h_glFramebufferRenderbuffer(u32 t, u32 a, u32 rt, u32 rb)
{
    ms_attach_begin();
    p_glFramebufferRenderbuffer(t, a, rt, rb);
}
void h_glFramebufferTexture2D(u32 t, u32 a, u32 tt, u32 tex, u32 lv)
{
    ms_attach_begin();
    p_glFramebufferTexture2D(t, a, tt, tex, (GLint)lv);
}
void h_glFrontFace(u32 m)
{
    EaglState *s = eagl_state();
    if (s)
        s->front = m;
    p_glFrontFace(m);
}
void h_glGenBuffers(u32 n, u32 p) { p_glGenBuffers((GLsizei)n, P(p)); }
void h_glGenFramebuffers(u32 n, u32 p) { p_glGenFramebuffers((GLsizei)n, P(p)); }
void h_glGenRenderbuffers(u32 n, u32 p) { p_glGenRenderbuffers((GLsizei)n, P(p)); }
void h_glGenTextures(u32 n, u32 p) { p_glGenTextures((GLsizei)n, P(p)); }
void h_glGenerateMipmap(u32 t) { p_glGenerateMipmap(t); }
void h_glGetActiveAttrib(u32 p, u32 i, u32 bs, u32 len, u32 size, u32 type, u32 name)
{
    p_glGetActiveAttrib(p, i, (GLsizei)bs, P(len), P(size), P(type), P(name));
}
void h_glGetActiveUniform(u32 p, u32 i, u32 bs, u32 len, u32 size, u32 type, u32 name)
{
    p_glGetActiveUniform(p, i, (GLsizei)bs, P(len), P(size), P(type), P(name));
}
u32 h_glGetAttribLocation(u32 p, u32 name) { return (u32)p_glGetAttribLocation(p, P(name)); }
u32 h_glGetError(void) { return p_glGetError(); }
void h_glGetFloatv(u32 pname, u32 out) { p_glGetFloatv(pname, P(out)); }
void h_glGetProgramInfoLog(u32 p, u32 bs, u32 len, u32 log) { p_glGetProgramInfoLog(p, (GLsizei)bs, P(len), P(log)); }
void h_glGetProgramiv(u32 p, u32 pname, u32 out) { p_glGetProgramiv(p, pname, P(out)); }
void h_glGetRenderbufferParameteriv(u32 t, u32 pname, u32 out) { p_glGetRenderbufferParameteriv(t, pname, P(out)); }
void h_glGetShaderInfoLog(u32 s, u32 bs, u32 len, u32 log) { compile_pending(s); p_glGetShaderInfoLog(s, (GLsizei)bs, P(len), P(log)); }
void h_glGetShaderSource(u32 s, u32 bs, u32 len, u32 src) { p_glGetShaderSource(s, (GLsizei)bs, P(len), P(src)); }
void h_glGetShaderiv(u32 s, u32 pname, u32 out) { compile_pending(s); p_glGetShaderiv(s, pname, P(out)); }
u32 h_glGetUniformLocation(u32 p, u32 name)
{
    GLint loc = p_glGetUniformLocation(p, P(name));
    const char *n = P(name);
    if (p < GL_NAMES && loc >= 0) {
        if (!strcmp(n, "matWorldViewProjection") || !strcmp(n, "WorldViewProjectionMatrix"))
            progs[p].wvp = (u32)loc + 1;
        else if (!strcmp(n, "light[0].directionOS"))
            progs[p].light_dir = (u32)loc + 1;
        else if (!strcmp(n, "light[0].diffusecolor"))
            progs[p].light_col = (u32)loc + 1;
        else if (!strcmp(n, "bloomFactor"))
            progs[p].bloom_factor = (u32)loc + 1;
        else if (!strcmp(n, "bloomThreshold"))
            progs[p].bloom_thr = (u32)loc + 1;
    }
    return (u32)loc;
}
void h_glLineWidth(float w) { p_glLineWidth(w); }
static void linked(u32 p)
{
    if (p >= GL_NAMES)
        return;
    GLint pos = p_glGetAttribLocation(p, "Vertex");
    if (pos < 0)
        pos = p_glGetAttribLocation(p, "Position");
    progs[p].pos = pos >= 0 ? (u32)pos + 1 : 0;
    fx_program_linked(p, progs[p].kind);
    if (!(progs[p].kind & PK_CUTOUT))
        return;
    GLint loc = p_glGetUniformLocation(p, "pc_a2c");
    progs[p].a2c = loc >= 0 ? (u32)loc + 1 : 0;
    if (!progs[p].a2c)
        progs[p].kind &= ~PK_CUTOUT;
}

void h_glLinkProgram(u32 p)
{
    uni_reset(p);
    if (p < GL_NAMES) {
        progs[p].kind = progs[p].wvp = progs[p].bloom_factor = progs[p].bloom_thr = progs[p].a2c = 0;
        progs[p].pos = progs[p].light_dir = progs[p].light_col = 0;
        for (u32 i = 0; i < progs[p].nshaders; i++)
            progs[p].kind |= progs[p].shader[i] < GL_NAMES ? shaders[progs[p].shader[i]].kind : 0;
    }
    int cached = pb_on && p < GL_NAMES && !progs[p].overflow;
    u64 key = pb_base;
    for (u32 i = 0; cached && i < progs[p].nshaders; i++) {
        u32 s = progs[p].shader[i];
        cached = s < GL_NAMES;
        key = cached ? fnv64(key, &shaders[s].hash, sizeof shaders[s].hash) : key;
    }
    if (cached && pb_load(p, key)) {
        linked(p);
        return;
    }
    for (u32 i = 0; p < GL_NAMES && i < progs[p].nshaders; i++)
        compile_pending(progs[p].shader[i]);
    if (cached)
        p_glProgramParameteri(p, GL_PROGRAM_BINARY_RETRIEVABLE_HINT, GL_TRUE);
    p_glLinkProgram(p);
    GLint ok = 0;
    p_glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (ok && cached)
        pb_save(p, key);
    if (ok) {
        linked(p);
        return;
    }
    char log[2048] = "";
    p_glGetProgramInfoLog(p, sizeof log, NULL, log);
    rt_unimpl("GLSL program the desktop linker refuses", rt_cpu()->r[14]);
    rt_log("[gl] program %u does not link:\n%s\n", p, log);
}
void h_glPixelStorei(u32 pname, u32 v) { p_glPixelStorei(pname, (GLint)v); }
void h_glPolygonOffset(float f, float u) { p_glPolygonOffset(f, u); }
void h_glReadPixels(u32 x, u32 y, u32 w, u32 h, u32 fmt, u32 type, u32 p)
{
    ms_read_begin();
    p_glReadPixels((GLint)x, (GLint)y, (GLsizei)w, (GLsizei)h, fmt, type, P(p));
    ms_read_end();
}
void h_glRenderbufferStorage(u32 t, u32 fmt, u32 w, u32 h)
{
    EaglState *s = eagl_state();
    for (int i = 0; s && i < MS_SHADOWS; i++)
        if (shadows[i].fb && shadows[i].game_depth == s->renderbuffer)
            ms_drop_fb(shadows[i].fb);
    p_glRenderbufferStorage(t, fmt, (GLsizei)w, (GLsizei)h);
}
void h_glSampleCoverage(float v, u32 inv) { p_glSampleCoverage(v, (GLboolean)inv); }
void h_glScissor(u32 x, u32 y, u32 w, u32 h) { p_glScissor((GLint)x, (GLint)y, (GLsizei)w, (GLsizei)h); }
void h_glStencilFunc(u32 f, u32 ref, u32 mask) { p_glStencilFunc(f, (GLint)ref, mask); }
void h_glStencilMask(u32 m) { p_glStencilMask(m); }
void h_glStencilOp(u32 a, u32 b, u32 d) { p_glStencilOp(a, b, d); }
static void clear_errors(void)
{
    for (int i = 0; i < 8 && p_glGetError(); i++)
        ;
}
static GLenum tex_check(const char *call, u32 ifmt, u32 fmt, u32 type)
{
    static u32 seen[32][3];
    static volatile unsigned nseen;
    GLenum e = p_glGetError();
    if (!e)
        return 0;
    unsigned n = nseen;
    for (unsigned i = 0; i < n && i < 32; i++)
        if (seen[i][0] == ifmt && seen[i][1] == fmt && seen[i][2] == type)
            return e;
    if (n < 32) {
        seen[n][0] = ifmt, seen[n][1] = fmt, seen[n][2] = type;
        nseen = n + 1;
    }
    rt_unimpl("GL texture format", rt_cpu()->r[14]);
    rt_log("[gl] %s internal 0x%x format 0x%x type 0x%x: GL error 0x%x\n", call, ifmt, fmt, type, e);
    return e;
}

static void alpha_image(u32 w, u32 h, u32 p)
{
    AcquireSRWLockExclusive(&alpha_lock);
    u32 tex = bound_texture();
    AlphaShadow *a = alpha_find(tex);
    if (p && a && a->pix && a->w == w && a->h == h) {
        alpha_rows(a, 0, 0, w, h, GP(p));
    } else {
        alpha_drop(a);
        clear_errors();
        p_glTexImage2D(GL_TEXTURE_2D, 0, GL_ALPHA, (GLsizei)w, (GLsizei)h, 0, GL_ALPHA, GL_UNSIGNED_BYTE, P(p));
        if (!tex_check("glTexImage2D", GL_ALPHA, GL_ALPHA, GL_UNSIGNED_BYTE))
            alpha_new(tex, w, h, p);
    }
    ReleaseSRWLockExclusive(&alpha_lock);
    uploaded();
}

static int alpha_sub(u32 x, u32 y, u32 w, u32 h, u32 fmt, u32 type, u32 p)
{
    AcquireSRWLockExclusive(&alpha_lock);
    AlphaShadow *a = alpha_find(bound_texture());
    int fits = a && p && fmt == GL_ALPHA && type == GL_UNSIGNED_BYTE && w % 16 == 0 && x <= a->w &&
               w <= a->w - x && y <= a->h && h <= a->h - y;
    int full = fits && !x && !y && w == a->w && h == a->h;
    if (a && !fits) {
        alpha_drop(a);
    } else if (fits && a->pix) {
        alpha_rows(a, x, y, w, h, GP(p));
    } else if (full && (a->pix = malloc((size_t)w * h))) {
        memcpy(a->pix, GP(p), (size_t)w * h);
        p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, (GLsizei)w, (GLsizei)h, GL_ALPHA, GL_UNSIGNED_BYTE, P(p));
    } else {
        fits = 0;
    }
    ReleaseSRWLockExclusive(&alpha_lock);
    if (fits)
        uploaded();
    return fits;
}

void h_glTexImage2D(u32 t, u32 lv, u32 ifmt, u32 w, u32 h, u32 border, u32 fmt, u32 type, u32 p)
{
    if (t == GL_TEXTURE_2D && !lv && ifmt == GL_ALPHA && !border && alpha_kind(fmt, type, w, h)) {
        alpha_image(w, h, p);
        return;
    }
    alpha_forget_bound(t, lv);
    if (t == GL_TEXTURE_2D && !lv && p && fmt == GL_RGBA && type == GL_UNSIGNED_BYTE)
        fx_texture(w, h, GP(p), w * h * 4);
    clear_errors();
    tex_image(t, lv, ifmt, w, h, border, fmt, type, P(p));
    tex_check("glTexImage2D", ifmt, fmt, type);
    uploaded();
}
void h_glTexParameterf(u32 t, u32 pname, float v)
{
    if (pname == GL_TEXTURE_MAX_ANISOTROPY && aniso_max)
        aniso_apply(t, t == GL_TEXTURE_2D ? bound_texture() : 0);
    else
        p_glTexParameterf(t, pname, v);
}
void h_glTexParameteri(u32 t, u32 pname, u32 v)
{
    p_glTexParameteri(t, pname, (GLint)v);
    if (pname == GL_TEXTURE_MAX_ANISOTROPY && aniso_max)
        aniso_apply(t, t == GL_TEXTURE_2D ? bound_texture() : 0);
    else if (pname == GL_TEXTURE_MIN_FILTER && v >= GL_NEAREST_MIPMAP_NEAREST && v <= GL_LINEAR_MIPMAP_LINEAR &&
             aniso_max)
        aniso_apply(t, t == GL_TEXTURE_2D ? bound_texture() : 0);
}
void h_glTexSubImage2D(u32 t, u32 lv, u32 x, u32 y, u32 w, u32 h, u32 fmt, u32 type, u32 p)
{
    if (alpha_live && t == GL_TEXTURE_2D && !lv && alpha_sub(x, y, w, h, fmt, type, p))
        return;
    clear_errors();
    p_glTexSubImage2D(t, (GLint)lv, (GLint)x, (GLint)y, (GLsizei)w, (GLsizei)h, fmt, type, P(p));
    tex_check("glTexSubImage2D", 0, fmt, type);
    uploaded();
}
void h_glUniform1f(u32 l, float v)
{
    if (!uni_same(1, l, 1, &v, 4))
        p_glUniform1f((GLint)l, v);
}
void h_glUniform1fv(u32 l, u32 n, u32 p)
{
    if (n > GL_NAMES || !uni_same(3, l, n, P(p), n * 4))
        p_glUniform1fv((GLint)l, (GLsizei)n, P(p));
}
void h_glUniform1i(u32 l, u32 v)
{
    if (!uni_same(2, l, 1, &v, 4))
        p_glUniform1i((GLint)l, (GLint)v);
}
void h_glUniform1iv(u32 l, u32 n, u32 p)
{
    if (n > GL_NAMES || !uni_same(4, l, n, P(p), n * 4))
        p_glUniform1iv((GLint)l, (GLsizei)n, P(p));
}
void h_glUniform2fv(u32 l, u32 n, u32 p)
{
    if (n > GL_NAMES || !uni_same(5, l, n, P(p), n * 8))
        p_glUniform2fv((GLint)l, (GLsizei)n, P(p));
}
void h_glUniform2iv(u32 l, u32 n, u32 p)
{
    if (n > GL_NAMES || !uni_same(6, l, n, P(p), n * 8))
        p_glUniform2iv((GLint)l, (GLsizei)n, P(p));
}
void h_glUniform3fv(u32 l, u32 n, u32 p)
{
    EaglState *s = eagl_state();
    u32 pr = s ? s->program : 0;
    if (n == 1 && pr < GL_NAMES && (progs[pr].kind & PK_BLOOM)) {
        if (progs[pr].bloom_factor == l + 1) {
            memcpy(bloom_factor, P(p), sizeof bloom_factor);
            fx_bloom(bloom_factor, NULL);
        } else if (progs[pr].bloom_thr == l + 1) {
            fx_bloom(NULL, P(p));
        }
    }
    if (n > GL_NAMES || !uni_same(7, l, n, P(p), n * 12))
        p_glUniform3fv((GLint)l, (GLsizei)n, P(p));
}
void h_glUniform3iv(u32 l, u32 n, u32 p)
{
    if (n > GL_NAMES || !uni_same(8, l, n, P(p), n * 12))
        p_glUniform3iv((GLint)l, (GLsizei)n, P(p));
}
void h_glUniform4fv(u32 l, u32 n, u32 p)
{
    if (n > GL_NAMES || !uni_same(9, l, n, P(p), n * 16))
        p_glUniform4fv((GLint)l, (GLsizei)n, P(p));
}
void h_glUniform4iv(u32 l, u32 n, u32 p)
{
    if (n > GL_NAMES || !uni_same(10, l, n, P(p), n * 16))
        p_glUniform4iv((GLint)l, (GLsizei)n, P(p));
}
void h_glUniformMatrix4fv(u32 l, u32 n, u32 tr, u32 p)
{
    EaglState *s = eagl_state();
    u32 pr = s ? s->program : 0;
    if (n == 1 && !tr && in_scene() && pr < GL_NAMES && progs[pr].wvp == l + 1 && depth_near == 0 &&
        depth_far < 1.0f)
        fx_projection(P(p), depth_far);
    if (n > GL_NAMES || !uni_same(tr ? 14 : 13, l, n, P(p), n * 64))
        p_glUniformMatrix4fv((GLint)l, (GLsizei)n, (GLboolean)tr, P(p));
}
void h_glVertexAttrib4f(u32 i, float x, float y, float z, float w) { p_glVertexAttrib4f(i, x, y, z, w); }
void h_glViewport(u32 x, u32 y, u32 w, u32 h)
{
    viewport[0] = (GLint)x, viewport[1] = (GLint)y, viewport[2] = (GLint)w, viewport[3] = (GLint)h;
    p_glViewport((GLint)x, (GLint)y, (GLsizei)w, (GLsizei)h);
}

u32 gles2_drawable_storage(int w, int h)
{
    GLint bound = 0;
    p_glGetIntegerv(GL_RENDERBUFFER_BINDING, &bound);
    if (bound)
        p_glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, w, h);
    return (u32)bound;
}
