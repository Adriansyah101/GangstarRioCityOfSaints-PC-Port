#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "compat.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>

#include "drawlog.h"
#include "fxgl.h"
#include "gles2.h"
#include "ns.h"
#include "postfx.h"
#include "pvrtc.h"
#include "scenefx.h"

#define PROGS 4096
#define REFL_FAR 6000.0
#define REFL_STRENGTH 1.0f
#define REFL_DISTORT 0.04f
#define CLIP_BIAS 2.0
#define SHADOW_LO 2500.0
#define SHADOW_HI 3500.0
#define SHADOW_DEPTH 20000.0
#define SHADOW_MAX 0.5
#define SHADOW_BIAS 1.5
#define SHADOW_GAIN 0.55
#define SHADOW_MIN 0.02
#define SHADOW_RISE_LO 0.08
#define SHADOW_RISE_SPAN 0.22
#define SHADOW_MAP_LO 1024
#define SHADOW_MAP_HI 2048
#define SHADOW_TAPS_LO 8
#define SHADOW_TAPS_HI 16
#define SHADOW_SOFT_LO 1.8f
#define SHADOW_SOFT_HI 2.5f
#define SHADOW_FADE_LO 0.85f
#define SHADOW_FADE_HI 0.7f
#define SHADOW_AHEAD 0.5
#define SHADOW_NORMAL 1.5
#define LIGHT_STEEP 0.99
#define LUMA_R 0.2126
#define LUMA_G 0.7152
#define LUMA_B 0.0722
#define BLOB_KEEP 0.8
#define SUN_QUAD 1.6f
#define SUN_DISC 0.21f
#define MOON_DISC 0.4f

enum { TX_SUN, TX_MOON, TX_ALPHAS, TX_COUNT };
enum { PR_DEPTH, PR_MASK, PR_SUN, PR_COUNT };

typedef struct {
    GLuint fb, tex, depth;
    int w, h;
    GLenum fmt;
} Target;

typedef struct {
    double l[3], cam[3], lm[16], strength, texel, range;
    int size;
} LightBasis;

typedef struct {
    u16 refl_on, ssr_on, ssr_proj, ssr_vp, ssr_scr, refl_s, ssr_col, ssr_dep;
} PInfo;

static const char *const tx_name[TX_COUNT] = {"add-sun.tga", "add-moon.tga", "alphas.tga"};
static const u32 tx_side[TX_COUNT] = {128, 256, 512};
static const u32 tx_bytes[TX_COUNT] = {8192, 32768, 512u * 512u * 4u};
static volatile LONG tx_id[TX_COUNT];
static u8 *tx_file[TX_COUNT];
static u32 tx_len[TX_COUNT];
static SRWLOCK tx_lock = SRWLOCK_INIT;
static volatile LONG want[SFX_SETTINGS];
static int loaded, ready, broken;
static SDL_GLContext ctx;
static FxProg progs[PR_COUNT];
static PInfo pinfo[PROGS];
static Target refl, ssr, smap, sdep;
static u32 frame;
static int planar, cars, cars_hi, shadows, shadow_hi, sun_moon;
static int water_done, ssr_done, ssr_ok, shadow_done, shadow_live, vp_ok[2], light_ok, col_ok;
static double vp[2][16], vpinv[2][16], view_k[16], view_rinv[16], light_vp[16], mirror_h;
static float vpf[2][16];
static float light[3], light_col[4], shadow_range;

static const char vs_quad[] = "#version 120\n"
                              "void main() { gl_Position = vec4(gl_Vertex.xy, 0.0, 1.0); }\n";

static const char vs_depth[] = "#version 120\n"
                               "attribute vec4 pc_pos;\n"
                               "uniform mat4 m;\n"
                               "void main() { gl_Position = m * vec4(pc_pos.xyz, 1.0); }\n";

static const char fs_depth[] = "#version 120\n"
                               "void main() { gl_FragColor = vec4(1.0); }\n";

static const char fs_mask[] =
    "#version 120\n"
    "uniform sampler2D dep;\n"
    "uniform sampler2DShadow sm;\n"
    "uniform mat4 inv, lm;\n"
    "uniform vec4 vpm, par, par2;\n"
    "uniform vec3 ldir;\n"
    "uniform vec2 scr;\n"
    "void main() {\n"
    "  vec2 t = gl_FragCoord.xy * scr;\n"
    "  float d = texture2D(dep, t).r;\n"
    "  if (d >= par.x) discard;\n"
    "  vec4 h = inv * vec4((t - vpm.xy) / vpm.zw * 2.0 - 1.0, 2.0 * d / par.x - 1.0, 1.0);\n"
    "  vec3 p = h.xyz / h.w;\n"
    "  vec3 n = normalize(cross(dFdx(p), dFdy(p)));\n"
    "  if (dot(n, p) > 0.0) n = -n;\n"
    "  float ndl = dot(n, ldir);\n"
    "  float lit = smoothstep(0.02, 0.2, ndl);\n"
    "  if (lit <= 0.0) discard;\n"
    "  vec4 s = lm * vec4(p + n * par2.y * (1.0 - ndl), 1.0);\n"
    "  vec3 c = s.xyz * 0.5 + 0.5;\n"
    "  float edge = max(abs(s.x), abs(s.y));\n"
    "  if (edge >= 1.0) discard;\n"
    "  c.z -= par2.z;\n"
    "  float a = par.w > 8.5 ? 6.2831853 * fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, "
    "0.00583715)))) : 0.7853982 * mod(floor(gl_FragCoord.x) + floor(gl_FragCoord.y), 2.0);\n"
    "  float v = 0.0;\n"
    "  for (int i = 0; i < 16; i++) {\n"
    "    if (float(i) >= par.w) break;\n"
    "    float r = sqrt((float(i) + 0.5) / par.w), th = float(i) * 2.3999632 + a;\n"
    "    v += shadow2D(sm, vec3(c.xy + vec2(cos(th), sin(th)) * r * par.z, c.z)).r;\n"
    "  }\n"
    "  v /= par.w;\n"
    "  float k = 1.0 - par.y * (1.0 - v) * lit * (1.0 - smoothstep(par2.x, 1.0, edge));\n"
    "  gl_FragColor = vec4(k, k, k, 1.0);\n"
    "}\n";

static const char vs_sun[] = "#version 120\n"
                             "uniform mat4 m;\n"
                             "uniform vec3 c, ax, ay;\n"
                             "varying vec2 uv;\n"
                             "void main() { uv = gl_Vertex.xy; gl_Position = m * vec4(c + ax * gl_Vertex.x + ay * "
                             "gl_Vertex.y, 1.0); }\n";

static const char fs_sun[] =
    "#version 120\n"
    "uniform vec4 par;\n"
    "varying vec2 uv;\n"
    "float hash(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }\n"
    "float noise(vec2 p) {\n"
    "  vec2 i = floor(p), f = fract(p);\n"
    "  f = f * f * (3.0 - 2.0 * f);\n"
    "  return mix(mix(hash(i), hash(i + vec2(1.0, 0.0)), f.x), mix(hash(i + vec2(0.0, 1.0)), hash(i + 1.0), f.x), "
    "f.y);\n"
    "}\n"
    "void main() {\n"
    "  vec2 q = uv / par.z;\n"
    "  float r = length(q), e = clamp(par.y, 0.0, 1.0);\n"
    "  float disc = 1.0 - smoothstep(0.93, 1.0, r), limb = sqrt(max(1.0 - r * r, 0.0));\n"
    "  vec3 c;\n"
    "  if (par.x < 0.5) {\n"
    "    float day = smoothstep(0.02, 0.35, e);\n"
    "    vec3 hot = mix(vec3(1.0, 0.6, 0.3), vec3(1.0, 0.97, 0.9), day);\n"
    "    vec3 halo = mix(vec3(1.0, 0.4, 0.1), vec3(1.0, 0.75, 0.42), day);\n"
    "    float g = 0.5 * exp(-1.8 * max(r - 1.0, 0.0)) + 0.22 / (1.0 + 0.5 * r * r);\n"
    "    c = hot * disc * mix(0.8, 1.0, limb) * 1.4 + halo * g * (1.0 - disc);\n"
    "  } else {\n"
    "    float m = noise(q * 2.6 + 7.0) * 0.6 + noise(q * 6.0 + 3.0) * 0.4;\n"
    "    vec3 base = mix(vec3(0.93, 0.95, 1.0), vec3(0.64, 0.68, 0.76), smoothstep(0.45, 0.7, m));\n"
    "    float g = 0.2 * exp(-1.5 * max(r - 1.0, 0.0));\n"
    "    c = base * disc * mix(0.7, 1.0, limb) + vec3(0.5, 0.68, 1.0) * g * (1.0 - disc);\n"
    "  }\n"
    "  float fade = 1.0 - smoothstep(0.55, 1.0, length(uv) / par.w);\n"
    "  gl_FragColor = vec4(c * fade, disc * fade);\n"
    "}\n";

static const char *const prog_vs[PR_COUNT] = {vs_depth, vs_quad, vs_sun};
static const char *const prog_fs[PR_COUNT] = {fs_depth, fs_mask, fs_sun};
static const char *const prog_name[PR_COUNT] = {"shadow depth", "shadow mask", "sun and moon"};
static const char *const uni_names[PR_COUNT][FX_UNIFORMS] = {
    {"m"}, {"dep", "sm", "inv", "lm", "vpm", "par", "par2", "ldir", "scr"}, {"m", "c", "ax", "ay", "par"}};

#define WATER_DECL                                                                                               \
    "uniform sampler2D pc_refl;\n"                                                                               \
    "uniform vec4 pc_refl_on;\n"                                                                                 \
    "vec3 pc_water(vec3 c, vec3 nm, vec3 n, vec3 v, vec3 sp) {\n"                                                \
    "  if (pc_refl_on.x <= 0.0) return c;\n"                                                                     \
    "  vec2 uv = clamp(0.5 * (sp.xy / sp.z + 1.0) + nm.xy * pc_refl_on.y, pc_refl_on.zw, 1.0 - pc_refl_on.zw);\n" \
    "  float f = 0.02 + 0.98 * pow(1.0 - clamp(dot(n, v), 0.0, 1.0), 5.0);\n"                                    \
    "  return mix(c, texture2D(pc_refl, uv).rgb, clamp(f * pc_refl_on.x, 0.0, 1.0));\n"                          \
    "}\n"
#define WATER_ANCHOR "color.rgb += WaterSpecColor * specPower;"
#define WATER_CALL "color.rgb = pc_water(color.rgb, NormalMap, normal, ViewDirection, vScreenPosition);\n"

#define CAR_DECL                                                                                                     \
    "varying vec3 pc_vn;\n"                                                                                          \
    "uniform sampler2D pc_ssr_col, pc_ssr_dep;\n"                                                                    \
    "uniform vec4 pc_ssr_on, pc_ssr_proj, pc_ssr_vp, pc_ssr_scr;\n"                                                  \
    "float pc_lin(vec2 t) {\n"                                                                                       \
    "  float d = texture2D(pc_ssr_dep, t).r;\n"                                                                      \
    "  return d < pc_ssr_on.w ? pc_ssr_proj.w / (2.0 * d / pc_ssr_on.w - 1.0 + pc_ssr_proj.z) : 1e9;\n"              \
    "}\n"                                                                                                            \
    "vec2 pc_uv(vec3 p) { return pc_ssr_vp.xy + (p.xy / (-p.z * pc_ssr_proj.xy) * 0.5 + 0.5) * pc_ssr_vp.zw; }\n"    \
    "vec3 pc_ssr(vec3 env) {\n"                                                                                      \
    "  if (pc_ssr_on.x <= 0.0) return env;\n"                                                                        \
    "  float z = 1.0 / gl_FragCoord.w;\n"                                                                            \
    "  vec2 ndc = (gl_FragCoord.xy * pc_ssr_scr.xy - pc_ssr_vp.xy) / pc_ssr_vp.zw * 2.0 - 1.0;\n"                    \
    "  vec3 p = vec3(ndc * pc_ssr_proj.xy * z, -z);\n"                                                               \
    "  vec3 n = normalize(pc_vn);\n"                                                                                 \
    "  vec3 r = reflect(normalize(p), n);\n"                                                                         \
    "  float face = 1.0 - smoothstep(0.1, 0.5, r.z);\n"                                                              \
    "  if (face <= 0.0) return env;\n"                                                                               \
    "  float st = pc_ssr_on.z * (1.0 + z * 0.004);\n"                                                                \
    "  float t = st * (0.5 + 0.5 * fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715)))));\n" \
    "  vec3 o = p + n * (2.0 + z * 0.002);\n"                                                                        \
    "  float hit = 0.0, prev = 0.0, fi = 0.0;\n"                                                                     \
    "  vec2 uv = vec2(0.0);\n"                                                                                       \
    "  for (int i = 0; i < 24; i++) {\n"                                                                             \
    "    if (float(i) >= pc_ssr_on.y) break;\n"                                                                      \
    "    vec3 s = o + r * t;\n"                                                                                      \
    "    if (s.z > -20.0) break;\n"                                                                                  \
    "    uv = pc_uv(s);\n"                                                                                           \
    "    if (any(lessThan(uv, pc_ssr_vp.xy)) || any(greaterThan(uv, pc_ssr_vp.xy + pc_ssr_vp.zw))) break;\n"         \
    "    float dz = -s.z - pc_lin(uv);\n"                                                                            \
    "    if (dz > 0.0 && dz < 2.0 * st + 0.02 * -s.z) { hit = 1.0; fi = float(i); break; }\n"                        \
    "    prev = t;\n"                                                                                                \
    "    t += st;\n"                                                                                                 \
    "    st *= pc_ssr_scr.w;\n"                                                                                      \
    "  }\n"                                                                                                          \
    "  if (hit <= 0.0) return env;\n"                                                                                \
    "  if (pc_ssr_scr.z > 0.5) {\n"                                                                                  \
    "    float a = prev, b = t;\n"                                                                                   \
    "    for (int k = 0; k < 4; k++) {\n"                                                                            \
    "      float m = 0.5 * (a + b);\n"                                                                               \
    "      vec3 s = o + r * m;\n"                                                                                    \
    "      if (-s.z > pc_lin(pc_uv(s))) b = m; else a = m;\n"                                                        \
    "    }\n"                                                                                                        \
    "    uv = pc_uv(o + r * b);\n"                                                                                   \
    "  }\n"                                                                                                          \
    "  vec2 e = min(uv - pc_ssr_vp.xy, pc_ssr_vp.xy + pc_ssr_vp.zw - uv) / pc_ssr_vp.zw;\n"                          \
    "  float w = face * smoothstep(0.0, 0.08, min(e.x, e.y)) * (1.0 - smoothstep(0.6, 1.0, fi / pc_ssr_on.y));\n"    \
    "  return mix(env, texture2D(pc_ssr_col, uv).rgb, w);\n"                                                         \
    "}\n"
#define CAR_ANCHOR "vec4 frameBuffer = texture2D(FrameBuffer, vCoord2);"
#define CAR_CALL "\nframeBuffer.rgb = pc_ssr(frameBuffer.rgb);"

#define VS_TAIL "\nvoid main() { pc_vmain(); gl_ClipVertex = gl_Position; }\n"
#define VS_CAR_TAIL \
    "\nvarying vec3 pc_vn;\nvoid main() { pc_vmain(); gl_ClipVertex = gl_Position; pc_vn = (WorldViewIT * vec4(Normal, 0.0)).xyz; }\n"

static void mat_mul(double *o, const double *a, const double *b)
{
    double t[16];
    for (int c = 0; c < 4; c++)
        for (int r = 0; r < 4; r++)
            t[c * 4 + r] = a[r] * b[c * 4] + a[4 + r] * b[c * 4 + 1] + a[8 + r] * b[c * 4 + 2] + a[12 + r] * b[c * 4 + 3];
    memcpy(o, t, sizeof t);
}

static int mat_inv(double *o, const double *m)
{
    double a[4][8];
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++) {
            a[r][c] = m[c * 4 + r];
            a[r][4 + c] = r == c;
        }
    for (int c = 0; c < 4; c++) {
        int p = c;
        for (int r = c + 1; r < 4; r++)
            if (fabs(a[r][c]) > fabs(a[p][c]))
                p = r;
        if (fabs(a[p][c]) < 1e-30)
            return 0;
        for (int k = 0; k < 8; k++) {
            double t = a[c][k];
            a[c][k] = a[p][k];
            a[p][k] = t;
        }
        double inv = 1.0 / a[c][c];
        for (int k = 0; k < 8; k++)
            a[c][k] *= inv;
        for (int r = 0; r < 4; r++)
            if (r != c) {
                double f = a[r][c];
                for (int k = 0; k < 8; k++)
                    a[r][k] -= f * a[c][k];
            }
    }
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++)
            o[c * 4 + r] = a[r][4 + c];
    return 1;
}

static void mat_in(double *o, const float *f)
{
    for (int i = 0; i < 16; i++)
        o[i] = f[i];
}

static void mat_out(float *o, const double *d)
{
    for (int i = 0; i < 16; i++)
        o[i] = (float)d[i];
}

static void mat_point(double *o, const double *m, double x, double y, double z, double w)
{
    double v[4];
    for (int r = 0; r < 4; r++)
        v[r] = m[r] * x + m[4 + r] * y + m[8 + r] * z + m[12 + r] * w;
    o[0] = v[0] / v[3], o[1] = v[1] / v[3], o[2] = v[2] / v[3];
}

static void row_mul(double *o, const double *v, const double *m)
{
    double t[4];
    for (int c = 0; c < 4; c++)
        t[c] = v[0] * m[c * 4] + v[1] * m[c * 4 + 1] + v[2] * m[c * 4 + 2] + v[3] * m[c * 4 + 3];
    memcpy(o, t, sizeof t);
}

static void normalize3(double *v)
{
    double l = sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (l > 0)
        v[0] /= l, v[1] /= l, v[2] /= l;
}

static double dot3(const double *a, const double *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

void sfx_set(int what, int v)
{
    if (what >= 0 && what < SFX_SETTINGS)
        InterlockedExchange(&want[what], v);
}

void sfx_init(void)
{
    if (!fx_load()) {
        broken = 1;
        return;
    }
    loaded = 1;
}

u32 sfx_shader_kind(const char *src)
{
    return (strstr(src, "WaterNormalTiling") ? SFX_K_WATER : 0) | (strstr(src, "FRAME_BUFFER_REFLECTION") ? SFX_K_CAR : 0) |
           (strstr(src, "cubeMapFresnelPower") ? SFX_K_WORLD : 0);
}

static char *splice(char *src, size_t at, size_t cut, const char *a, const char *b, size_t bat)
{
    size_t n = strlen(src), na = strlen(a), nb = b ? strlen(b) : 0;
    char *o = malloc(n + na + nb + 1);
    if (!o)
        rt_fatal("out of memory (shader)");
    if (b && bat < at) {
        memcpy(o, src, bat);
        memcpy(o + bat, b, nb);
        memcpy(o + bat + nb, src + bat, at - bat);
        memcpy(o + at + nb, a, na);
        memcpy(o + at + nb + na, src + at + cut, n - at - cut + 1);
    } else {
        memcpy(o, src, at);
        memcpy(o + at, a, na);
        memcpy(o + at + na, src + at + cut, n - at - cut + 1);
    }
    free(src);
    return o;
}

static char *main_def(char *src)
{
    char *m = strstr(src, "void pc_main");
    return m ? m : strstr(src, "void main");
}

char *sfx_rewrite(char *src, int vertex)
{
    if (vertex) {
        char *m = strstr(src, "void main");
        if (!m)
            return src;
        size_t at = (size_t)(m - src) + 5, n = strlen(src);
        int car = strstr(src, "WorldViewIT") && strstr(src, "FRAME_BUFFER_REFLECTION");
        const char *tail = car ? VS_CAR_TAIL : VS_TAIL;
        size_t nt = strlen(tail);
        char *o = malloc(n + 5 + nt + 1);
        if (!o)
            rt_fatal("out of memory (shader)");
        memcpy(o, src, at);
        memcpy(o + at, "pc_v", 4);
        memcpy(o + at + 4, src + at, n - at);
        memcpy(o + n + 4, tail, nt + 1);
        free(src);
        return o;
    }
    const char *anchor = strstr(src, WATER_ANCHOR) ? WATER_ANCHOR : strstr(src, CAR_ANCHOR) ? CAR_ANCHOR : NULL;
    char *m = main_def(src);
    if (!anchor || !m)
        return src;
    size_t def = (size_t)(m - src), at = (size_t)(strstr(src, anchor) - src);
    if (anchor[0] == 'c')
        return splice(src, at, 0, WATER_CALL, WATER_DECL, def);
    return splice(src, at + strlen(anchor), 0, CAR_CALL, CAR_DECL, def);
}

static int setup(void)
{
    if (ready && ctx == SDL_GL_GetCurrentContext())
        return !broken;
    if (broken || !loaded)
        return 0;
    if (ready) {
        rt_log("[sfx] GL context changed; scene effects off\n");
        broken = 1;
        return 0;
    }
    ready = 1;
    ctx = SDL_GL_GetCurrentContext();
    if (!fx_units("sfx", FX_UNITS)) {
        broken = 1;
        return 0;
    }
    if (!dl_init()) {
        broken = 1;
        return 0;
    }
    for (int i = 0; i < PR_COUNT; i++)
        if (!fx_build(&progs[i], prog_vs[i], prog_fs[i], "pc_pos", uni_names[i], "sfx", prog_name[i])) {
            broken = 1;
            return 0;
        }
    rt_log("[sfx] water reflection, car reflection, shadow and sun passes ready\n");
    return 1;
}

static int depth_format(GLenum ifmt, GLenum *fmt, GLenum *type)
{
    *fmt = GL_DEPTH_COMPONENT;
    *type = ifmt == GL_DEPTH_COMPONENT16 ? GL_UNSIGNED_SHORT : GL_UNSIGNED_INT;
    if (ifmt == GL_DEPTH24_STENCIL8)
        *fmt = GL_DEPTH_STENCIL, *type = GL_UNSIGNED_INT_24_8;
    return ifmt == GL_DEPTH_COMPONENT16 || ifmt == GL_DEPTH_COMPONENT24 || ifmt == GL_DEPTH_COMPONENT32 ||
           ifmt == GL_DEPTH24_STENCIL8;
}

static int target(Target *t, const char *what, int w, int h, GLenum cfmt, GLenum dfmt, int compare)
{
    w = w > 1 ? w : 1;
    h = h > 1 ? h : 1;
    if (t->fb && t->w == w && t->h == h && t->fmt == dfmt)
        return 1;
    GLenum fmt, type;
    q_glActiveTexture(GL_TEXTURE0);
    if (!t->fb)
        q_glGenFramebuffers(1, &t->fb);
    q_glBindFramebuffer(GL_FRAMEBUFFER, t->fb);
    if (cfmt) {
        fx_tex(&t->tex, cfmt, cfmt == GL_RGB8 ? GL_RGB : GL_RGBA, GL_UNSIGNED_BYTE, w, h, GL_LINEAR, GL_LINEAR);
        q_glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t->tex, 0);
    }
    if (dfmt && !depth_format(dfmt, &fmt, &type)) {
        rt_log("[sfx] depth format 0x%x not handled; scene effects off\n", dfmt);
        broken = 1;
        return 0;
    }
    if (dfmt) {
        GLenum filter = compare ? GL_LINEAR : GL_NEAREST;
        fx_tex(&t->depth, dfmt, fmt, type, w, h, filter, filter);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, compare ? GL_COMPARE_R_TO_TEXTURE : GL_NONE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
        q_glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, t->depth, 0);
    }
    if (!cfmt) {
        glDrawBuffer(GL_NONE);
        glReadBuffer(GL_NONE);
    }
    t->w = w, t->h = h, t->fmt = dfmt;
    if (fx_fb_check("sfx", what, cfmt ? cfmt : dfmt, w, h))
        return 1;
    broken = 1;
    return 0;
}

static void restore(const FxDraw *d)
{
    const EaglState *st = d->st;
    q_glUseProgram(st->program);
    for (u32 u = 0; u < EAGL_UNITS; u++) {
        q_glActiveTexture(GL_TEXTURE0 + u);
        glBindTexture(GL_TEXTURE_2D, st->tex2d[u]);
        glBindTexture(GL_TEXTURE_CUBE_MAP, st->texcube[u]);
    }
    q_glActiveTexture(st->active_texture ? st->active_texture : GL_TEXTURE0);
    for (u32 i = 0; i < EAGL_ATTRIBS; i++) {
        const EaglAttrib *a = &st->attrib[i];
        if (a->size) {
            q_glBindBuffer(GL_ARRAY_BUFFER, a->buffer);
            q_glVertexAttribPointer(i, (GLint)a->size, a->type, (GLboolean)a->normalized, (GLsizei)a->stride,
                                    (const void *)(uintptr_t)a->pointer);
        }
        if (a->enabled)
            q_glEnableVertexAttribArray(i);
        else
            q_glDisableVertexAttribArray(i);
    }
    q_glBindBuffer(GL_ARRAY_BUFFER, st->array_buffer);
    q_glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, st->element_buffer);
    fx_cap(GL_BLEND, st->caps & FX_CAP_BLEND);
    fx_cap(GL_DEPTH_TEST, st->caps & FX_CAP_DEPTH);
    fx_cap(GL_CULL_FACE, st->caps & FX_CAP_CULL);
    fx_cap(GL_STENCIL_TEST, st->caps & FX_CAP_STENCIL);
    fx_cap(GL_SCISSOR_TEST, (int)st->scissor_test);
    glBlendFunc(st->blend_src, st->blend_dst);
    q_glBlendEquation(st->blend_eq);
    glDepthFunc(st->depth_func);
    glDepthMask((GLboolean)st->depth_mask);
    glCullFace(st->cull);
    glFrontFace(st->front);
    glColorMask(!(st->color_mask_off & 1), !(st->color_mask_off & 2), !(st->color_mask_off & 4),
                !(st->color_mask_off & 8));
    glClearColor(st->clear_color[0], st->clear_color[1], st->clear_color[2], st->clear_color[3]);
    glClearDepth(st->clear_depth);
    glDepthRange(d->dr[0], d->dr[1]);
    glViewport(d->vp[0], d->vp[1], d->vp[2], d->vp[3]);
    gles2_bind_game_fb();
}

static void sun_draw(const EaglState *st, const float *m, const float *q, int kind, double elev)
{
    const FxProg *p = &progs[PR_SUN];
    float c[3], ax[3], ay[3];
    for (int k = 0; k < 3; k++) {
        c[k] = (q[k] + q[3 + k] + q[6 + k] + q[9 + k]) * 0.25f;
        ax[k] = (q[3 + k] - q[k]) * 0.5f;
        ay[k] = (q[6 + k] - q[k]) * 0.5f;
    }
    q_glUseProgram(p->id);
    q_glUniformMatrix4fv(p->u[0], 1, GL_FALSE, m);
    q_glUniform3f(p->u[1], c[0], c[1], c[2]);
    q_glUniform3f(p->u[2], ax[0], ax[1], ax[2]);
    q_glUniform3f(p->u[3], ay[0], ay[1], ay[2]);
    q_glUniform4f(p->u[4], kind == 2 ? 1.0f : 0.0f, (float)elev, kind == 2 ? MOON_DISC : SUN_DISC, SUN_QUAD);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    q_glBlendEquation(GL_FUNC_ADD);
    glDepthMask(GL_FALSE);
    glBegin(GL_TRIANGLE_STRIP);
    glVertex2f(-SUN_QUAD, -SUN_QUAD);
    glVertex2f(SUN_QUAD, -SUN_QUAD);
    glVertex2f(-SUN_QUAD, SUN_QUAD);
    glVertex2f(SUN_QUAD, SUN_QUAD);
    glEnd();
    q_glUseProgram(st->program);
    fx_cap(GL_CULL_FACE, st->caps & FX_CAP_CULL);
    fx_cap(GL_BLEND, st->caps & FX_CAP_BLEND);
    glBlendFunc(st->blend_src, st->blend_dst);
    q_glBlendEquation(st->blend_eq);
    glDepthMask((GLboolean)st->depth_mask);
}

static double sun_elevation(const float *q)
{
    int pass = vp_ok[1] ? 1 : vp_ok[0] ? 0 : -1;
    if (pass < 0)
        return 0.5;
    double cam[3], dir[3];
    mat_point(cam, vpinv[pass], 0, 0, 1, 0);
    for (int k = 0; k < 3; k++)
        dir[k] = (q[k] + q[3 + k] + q[6 + k] + q[9 + k]) * 0.25 - cam[k];
    normalize3(dir);
    return dir[2];
}

static int sun_kind(const FxDraw *d)
{
    u32 t = d->st->tex2d[0];
    if (!t || d->elements || d->mode != GL_TRIANGLE_STRIP || d->count != 4 || !d->wvp)
        return 0;
    return t == (u32)tx_id[TX_SUN] ? 1 : t == (u32)tx_id[TX_MOON] ? 2 : 0;
}

static int sun_quad(const FxDraw *d, float *q)
{
    for (u32 i = 0; i < 4; i++)
        if (!dl_vertex(d, i, q + 3 * i))
            return 0;
    return 1;
}

static void record(const FxDraw *d, int pass, int sun, const float *quad)
{
    const EaglState *st = d->st;
    if (pass < 0 || (st->color_mask_off & 7) || !d->wvp_loc || !d->wvp)
        return;
    if (d->kind & (SFX_K_CAR | SFX_K_WATER))
        return;
    int world = (d->kind & SFX_K_WORLD) || (vp_ok[pass] && !memcmp(d->wvp, vpf[pass], sizeof vpf[pass]));
    if (!sun && pass == 0 && !world && (dl_client_attribs(st) || d->wvp[15] > REFL_FAR))
        return;
    if (sun)
        dl_mark(d, (u32)sun, quad);
    else
        dl_record(d);
}

static void persp(const double *m, double *p, double *pinv)
{
    double w2 = m[3] * m[3] + m[7] * m[7] + m[11] * m[11];
    double a = -(m[2] * m[3] + m[6] * m[7] + m[10] * m[11]) / w2, b = m[14] + a * m[15], wl = sqrt(w2);
    double fx = sqrt(m[0] * m[0] + m[4] * m[4] + m[8] * m[8]) / wl, fy = sqrt(m[1] * m[1] + m[5] * m[5] + m[9] * m[9]) / wl;
    memset(p, 0, 16 * sizeof *p);
    memset(pinv, 0, 16 * sizeof *pinv);
    p[0] = fx, p[5] = fy, p[10] = a, p[11] = -1, p[14] = b;
    pinv[0] = 1 / fx, pinv[5] = 1 / fy, pinv[11] = 1 / b, pinv[14] = -1, pinv[15] = a / b;
}

static int mirror_view(double h)
{
    double p[16], pinv[16], v[16], vinv[16], t[16];
    double r[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, -1, 0, 0, 0, 2 * h, 1};
    persp(vp[0], p, pinv);
    mat_mul(v, pinv, vp[0]);
    if (!mat_inv(vinv, v))
        return 0;
    mat_mul(t, v, r);
    mat_mul(view_k, t, vinv);
    mat_mul(view_rinv, r, vinv);
    mirror_h = h;
    return 1;
}

static void mirrored(const float *wvp, float *out)
{
    double w[16], p[16], pinv[16], t[16], pl[4] = {0, 0, 1, -(mirror_h - CLIP_BIAS)};
    mat_in(w, wvp);
    persp(w, p, pinv);
    mat_mul(t, pinv, w);
    mat_mul(t, view_k, t);
    mat_mul(t, p, t);
    mat_out(out, t);
    row_mul(pl, pl, view_rinv);
    row_mul(pl, pl, pinv);
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadIdentity();
    glClipPlane(GL_CLIP_PLANE0, pl);
    glPopMatrix();
}

static void sun_mark(const FxDraw *d, u32 tag, const float *wvp, const float *dr, const float *quad)
{
    float m[16];
    mirrored(wvp, m);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthRange(dr[0], dr[1]);
    sun_draw(d->st, m, quad, (int)tag, sun_elevation(quad));
}

static void water_reflect(const FxDraw *d)
{
    static int said;
    float xyz[3];
    double h = dl_vertex(d, 0, xyz) && fabsf(xyz[2]) < 1e5f ? xyz[2] : 0.0;
    water_done = 1;
    if (!dl_records() || !vp_ok[0] || !mirror_view(h))
        return;
    if (!target(&refl, "water reflection", d->vp[2] / 2, d->vp[3] / 2, GL_RGBA8, GL_DEPTH_COMPONENT24, 0)) {
        restore(d);
        return;
    }
    if (!said++)
        rt_log("[sfx] planar water reflection %dx%d at height %.1f\n", refl.w, refl.h, h);
    q_glBindFramebuffer(GL_FRAMEBUFFER, refl.fb);
    glViewport(0, 0, refl.w, refl.h);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_STENCIL_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthMask(GL_TRUE);
    glClearColor(d->st->clear_color[0], d->st->clear_color[1], d->st->clear_color[2], 1.0f);
    glClearDepth(1.0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_CLIP_PLANE0);
    glEnable(GL_DEPTH_CLAMP);
    dl_replay(d, mirrored, sun_mark);
    glDisable(GL_CLIP_PLANE0);
    glDisable(GL_DEPTH_CLAMP);
    restore(d);
    q_glActiveTexture(GL_TEXTURE0 + FX_UNIT_REFL);
    glBindTexture(GL_TEXTURE_2D, refl.tex);
    q_glActiveTexture(d->st->active_texture ? d->st->active_texture : GL_TEXTURE0);
}

static void water_bind(const FxDraw *d)
{
    const PInfo *pi = &pinfo[d->prog];
    if (!pi->refl_on)
        return;
    if (pi->refl_s)
        q_glUniform1i(pi->refl_s - 1, FX_UNIT_REFL);
    int on = planar && water_done && refl.fb && dl_records();
    q_glUniform4f(pi->refl_on - 1, on ? REFL_STRENGTH : 0.0f, REFL_DISTORT, on ? 0.5f / (float)refl.w : 0.0f,
                  on ? 0.5f / (float)refl.h : 0.0f);
}

static void projection(const float *m, float *out)
{
    double w2 = (double)m[3] * m[3] + (double)m[7] * m[7] + (double)m[11] * m[11];
    double a = -((double)m[2] * m[3] + (double)m[6] * m[7] + (double)m[10] * m[11]) / w2;
    double wl = sqrt(w2), xs = sqrt((double)m[0] * m[0] + (double)m[4] * m[4] + (double)m[8] * m[8]),
           ys = sqrt((double)m[1] * m[1] + (double)m[5] * m[5] + (double)m[9] * m[9]);
    out[0] = (float)(wl / xs);
    out[1] = (float)(wl / ys);
    out[2] = (float)a;
    out[3] = (float)((m[14] + a * m[15]) / wl);
}

static int ssr_snapshot(const FxDraw *d)
{
    static int said;
    const EaglState *st = d->st;
    u32 fb, dfmt, cfmt;
    int w, h;
    if (!gles2_scene_read(&fb, &w, &h, &dfmt, &cfmt))
        return 0;
    if (!target(&ssr, "car reflection", w, h, cfmt, dfmt, 0)) {
        restore(d);
        return 0;
    }
    if (!said++)
        rt_log("[sfx] car screen-space reflection %dx%d\n", w, h);
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    q_glBindFramebuffer(GL_READ_FRAMEBUFFER, fb);
    q_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, ssr.fb);
    q_glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT, GL_NEAREST);
    fx_cap(GL_SCISSOR_TEST, (int)st->scissor_test);
    glColorMask(!(st->color_mask_off & 1), !(st->color_mask_off & 2), !(st->color_mask_off & 4),
                !(st->color_mask_off & 8));
    gles2_bind_game_fb();
    q_glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, st->tex2d[0]);
    q_glActiveTexture(GL_TEXTURE0 + FX_UNIT_SSR_COL);
    glBindTexture(GL_TEXTURE_2D, ssr.tex);
    q_glActiveTexture(GL_TEXTURE0 + FX_UNIT_SSR_DEP);
    glBindTexture(GL_TEXTURE_2D, ssr.depth);
    q_glActiveTexture(st->active_texture ? st->active_texture : GL_TEXTURE0);
    return 1;
}

static void car_bind(const FxDraw *d)
{
    const PInfo *pi = &pinfo[d->prog];
    if (!pi->ssr_on)
        return;
    if (pi->ssr_col)
        q_glUniform1i(pi->ssr_col - 1, FX_UNIT_SSR_COL);
    if (pi->ssr_dep)
        q_glUniform1i(pi->ssr_dep - 1, FX_UNIT_SSR_DEP);
    if (cars && d->wvp && !ssr_done) {
        ssr_done = 1;
        ssr_ok = ssr_snapshot(d);
    }
    if (!cars || !ssr_ok || !d->wvp || d->dr[1] >= 1.0f) {
        q_glUniform4f(pi->ssr_on - 1, 0, 0, 0, 0);
        return;
    }
    float pr[4];
    projection(d->wvp, pr);
    q_glUniform4f(pi->ssr_on - 1, 1.0f, cars_hi ? 24.0f : 12.0f, cars_hi ? 25.0f : 40.0f, d->dr[1]);
    q_glUniform4f(pi->ssr_proj - 1, pr[0], pr[1], pr[2], pr[3]);
    q_glUniform4f(pi->ssr_vp - 1, (float)d->vp[0] / (float)ssr.w, (float)d->vp[1] / (float)ssr.h,
                  (float)d->vp[2] / (float)ssr.w, (float)d->vp[3] / (float)ssr.h);
    q_glUniform4f(pi->ssr_scr - 1, 1.0f / (float)ssr.w, 1.0f / (float)ssr.h, cars_hi ? 1.0f : 0.0f,
                  cars_hi ? 1.13f : 1.25f);
}

static void caster(const FxDraw *d)
{
    const EaglState *st = d->st;
    if ((st->color_mask_off & 7) || !st->depth_mask || (st->caps & FX_CAP_BLEND) ||
        (d->kind & (SFX_K_WORLD | SFX_K_WATER | SFX_K_CUTOUT)))
        return;
    dl_caster(d);
}

static int light_basis(LightBasis *L)
{
    double *l = L->l, *cam = L->cam;
    l[0] = light[0], l[1] = light[1], l[2] = light[2];
    normalize3(l);
    double lum = col_ok ? LUMA_R * light_col[0] + LUMA_G * light_col[1] + LUMA_B * light_col[2] : 1.0;
    double rise = (l[2] - SHADOW_RISE_LO) / SHADOW_RISE_SPAN, strength = lum * SHADOW_GAIN;
    rise = rise < 0 ? 0 : rise > 1 ? 1 : rise;
    L->strength = (strength > SHADOW_MAX ? SHADOW_MAX : strength) * rise * rise * (3 - 2 * rise);
    if (!vp_ok[0] || !light_ok || L->strength < SHADOW_MIN)
        return 0;
    double R = L->range = shadow_hi ? SHADOW_HI : SHADOW_LO, D = SHADOW_DEPTH, ahead[3], c[3];
    L->size = shadow_hi ? SHADOW_MAP_HI : SHADOW_MAP_LO;
    mat_point(cam, vpinv[0], 0, 0, 1, 0);
    mat_point(ahead, vpinv[0], 0, 0, 0, 1);
    double f[3] = {ahead[0] - cam[0], ahead[1] - cam[1], ahead[2] - cam[2]};
    normalize3(f);
    for (int k = 0; k < 3; k++)
        c[k] = cam[k] + f[k] * R * SHADOW_AHEAD;
    double up[3] = {0, 0, 1}, x[3], y[3];
    if (fabs(l[2]) > LIGHT_STEEP)
        up[1] = 1, up[2] = 0;
    x[0] = up[1] * l[2] - up[2] * l[1], x[1] = up[2] * l[0] - up[0] * l[2], x[2] = up[0] * l[1] - up[1] * l[0];
    normalize3(x);
    y[0] = l[1] * x[2] - l[2] * x[1], y[1] = l[2] * x[0] - l[0] * x[2], y[2] = l[0] * x[1] - l[1] * x[0];
    double texel = L->texel = 2 * R / L->size, cx = dot3(c, x), cy = dot3(c, y);
    double dx = floor(cx / texel) * texel - cx, dy = floor(cy / texel) * texel - cy;
    for (int k = 0; k < 3; k++)
        c[k] += x[k] * dx + y[k] * dy;
    double lm[16] = {x[0] / R, y[0] / R, -l[0] / D, 0, x[1] / R, y[1] / R, -l[1] / D, 0,
                     x[2] / R, y[2] / R, -l[2] / D, 0, -dot3(x, c) / R, -dot3(y, c) / R, dot3(l, c) / D, 1};
    memcpy(L->lm, lm, sizeof lm);
    return 1;
}

static void caster_view(const float *wvp, float *out)
{
    double w[16], m[16];
    mat_in(w, wvp);
    mat_mul(m, light_vp, w);
    mat_out(out, m);
}

static void shadow_render(const LightBasis *L)
{
    mat_mul(light_vp, L->lm, vpinv[0]);
    q_glBindFramebuffer(GL_FRAMEBUFFER, smap.fb);
    glViewport(0, 0, L->size, L->size);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glDepthRange(0.0, 1.0);
    glClearDepth(1.0);
    glClear(GL_DEPTH_BUFFER_BIT);
    q_glUseProgram(progs[PR_DEPTH].id);
    for (u32 i = 1; i < EAGL_ATTRIBS; i++)
        q_glDisableVertexAttribArray(i);
    q_glEnableVertexAttribArray(0);
    dl_draw_casters(caster_view, progs[PR_DEPTH].u[0]);
}

static void shadow_mask(const FxDraw *d, const LightBasis *L, u32 sfb, int sw, int sh)
{
    const double *l = L->l;
    double toc[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, L->cam[0], L->cam[1], L->cam[2], 1}, t[16], inv_rel[16],
           lm_rel[16];
    float m[16];
    q_glBindFramebuffer(GL_READ_FRAMEBUFFER, sfb);
    q_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, sdep.fb);
    q_glBlitFramebuffer(0, 0, sw, sh, 0, 0, sw, sh, GL_DEPTH_BUFFER_BIT, GL_NEAREST);
    gles2_bind_game_fb();
    glViewport(d->vp[0], d->vp[1], d->vp[2], d->vp[3]);
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ZERO, GL_SRC_COLOR);
    q_glBlendEquation(GL_FUNC_ADD);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
    mat_mul(t, vp[0], toc);
    mat_inv(inv_rel, t);
    mat_mul(lm_rel, L->lm, toc);
    const FxProg *p = &progs[PR_MASK];
    q_glUseProgram(p->id);
    q_glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, sdep.depth);
    q_glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, smap.depth);
    q_glUniform1i(p->u[0], 0);
    q_glUniform1i(p->u[1], 1);
    mat_out(m, inv_rel);
    q_glUniformMatrix4fv(p->u[2], 1, GL_FALSE, m);
    mat_out(m, lm_rel);
    q_glUniformMatrix4fv(p->u[3], 1, GL_FALSE, m);
    q_glUniform4f(p->u[4], (float)d->vp[0] / (float)sw, (float)d->vp[1] / (float)sh, (float)d->vp[2] / (float)sw,
                  (float)d->vp[3] / (float)sh);
    q_glUniform4f(p->u[5], d->dr[0] > 0.0f ? d->dr[0] : d->dr[1], (float)L->strength,
                  (shadow_hi ? SHADOW_SOFT_HI : SHADOW_SOFT_LO) / (float)L->size,
                  (float)(shadow_hi ? SHADOW_TAPS_HI : SHADOW_TAPS_LO));
    q_glUniform4f(p->u[6], shadow_hi ? SHADOW_FADE_HI : SHADOW_FADE_LO, (float)(L->texel * SHADOW_NORMAL),
                  (float)(SHADOW_BIAS / SHADOW_DEPTH), 0);
    q_glUniform3f(p->u[7], (float)l[0], (float)l[1], (float)l[2]);
    q_glUniform2f(p->u[8], 1.0f / (float)sw, 1.0f / (float)sh);
    glBegin(GL_TRIANGLE_STRIP);
    glVertex2f(-1, -1);
    glVertex2f(1, -1);
    glVertex2f(-1, 1);
    glVertex2f(1, 1);
    glEnd();
}

static void shadow_apply(const FxDraw *d)
{
    static int said;
    LightBasis L;
    u32 sfb, dfmt, cfmt;
    int sw, sh;
    shadow_done = 1;
    if (!light_basis(&L) || !gles2_scene_read(&sfb, &sw, &sh, &dfmt, &cfmt))
        return;
    if (!target(&smap, "shadow map", L.size, L.size, 0, GL_DEPTH_COMPONENT24, 1) ||
        !target(&sdep, "shadow depth", sw, sh, 0, dfmt, 0)) {
        restore(d);
        return;
    }
    if (!said++)
        rt_log("[sfx] dynamic shadows %dx%d, %d taps\n", L.size, L.size, shadow_hi ? SHADOW_TAPS_HI : SHADOW_TAPS_LO);
    shadow_range = L.range;
    shadow_render(&L);
    shadow_mask(d, &L, sfb, sw, sh);
    restore(d);
    shadow_live = 1;
}

static int blob_near(const FxDraw *d)
{
    float v[3];
    if (!d->wvp || !dl_vertex(d, 0, v))
        return 1;
    return d->wvp[3] * v[0] + d->wvp[7] * v[1] + d->wvp[11] * v[2] + d->wvp[15] < shadow_range * BLOB_KEEP;
}

static void frame_begin(u32 f)
{
    int high = post_gpu_high(), q = (int)want[SFX_REFLECT], sq = (int)want[SFX_SHADOW_Q];
    frame = f;
    dl_reset();
    water_done = ssr_done = ssr_ok = shadow_done = shadow_live = vp_ok[0] = vp_ok[1] = light_ok = col_ok = 0;
    if (q == 3)
        q = high ? 2 : 1;
    planar = q >= 2 && want[SFX_WATER];
    cars = q >= 1 && want[SFX_CARS];
    cars_hi = q >= 2;
    shadows = (int)want[SFX_SHADOWS];
    shadow_hi = sq == 2 || (sq != 1 && high);
    sun_moon = (int)want[SFX_SUN_MOON];
}

int sfx_draw(const FxDraw *d)
{
    if (broken || !d->scene || !setup())
        return FX_DRAW;
    u32 f = eagl_frames();
    if (f != frame)
        frame_begin(f);
    int pass = d->dr[0] > 0.0f ? 1 : d->dr[1] < 1.0f ? 0 : -1;
    if ((d->kind & SFX_K_WORLD) && d->light_dir) {
        memcpy(light, d->light_dir, sizeof light);
        light_ok = 1;
    }
    if ((d->kind & SFX_K_WORLD) && d->light_col) {
        memcpy(light_col, d->light_col, sizeof light_col);
        col_ok = 1;
    }
    if ((d->kind & SFX_K_WORLD) && d->wvp && pass >= 0 && !vp_ok[pass]) {
        memcpy(vpf[pass], d->wvp, sizeof vpf[pass]);
        mat_in(vp[pass], d->wvp);
        vp_ok[pass] = mat_inv(vpinv[pass], vp[pass]);
    }
    if (shadows && !shadow_done && dl_casters() && (pass == 1 || (d->kind & SFX_K_WATER)))
        shadow_apply(d);
    int sun = sun_moon ? sun_kind(d) : 0;
    float quad[12];
    if (sun && sun_quad(d, quad)) {
        sun_draw(d->st, d->wvp, quad, sun, sun_elevation(quad));
        if (planar && !water_done)
            record(d, pass, sun, quad);
        return FX_SKIP;
    }
    if (shadow_live && d->st->tex2d[0] && d->st->tex2d[0] == (u32)tx_id[TX_ALPHAS] && blob_near(d))
        return FX_SKIP;
    if (d->kind & SFX_K_WATER) {
        if (planar && !water_done)
            water_reflect(d);
        water_bind(d);
        return FX_DRAW;
    }
    if (d->kind & SFX_K_CAR)
        car_bind(d);
    if (planar && !water_done)
        record(d, pass, 0, NULL);
    if (shadows && !shadow_done && pass == 0)
        caster(d);
    return FX_DRAW;
}

void sfx_linked(u32 prog, u32 kind)
{
    if (prog >= PROGS || broken || !loaded)
        return;
    PInfo *pi = &pinfo[prog];
    memset(pi, 0, sizeof *pi);
    if (!(kind & (SFX_K_WATER | SFX_K_CAR)))
        return;
    static const char *const names[8] = {"pc_refl_on", "pc_ssr_on", "pc_ssr_proj", "pc_ssr_vp",
                                         "pc_ssr_scr", "pc_refl",   "pc_ssr_col",  "pc_ssr_dep"};
    u16 *slot[8] = {&pi->refl_on, &pi->ssr_on, &pi->ssr_proj, &pi->ssr_vp,
                    &pi->ssr_scr, &pi->refl_s, &pi->ssr_col,  &pi->ssr_dep};
    for (int i = 0; i < 8; i++) {
        GLint l = q_glGetUniformLocation(prog, names[i]);
        *slot[i] = l >= 0 ? (u16)(l + 1) : 0;
    }
}

int sfx_texture_wanted(u32 w, u32 h, u32 bytes)
{
    for (int i = 0; i < TX_COUNT; i++)
        if (w == tx_side[i] && h == tx_side[i] && bytes == tx_bytes[i])
            return 1;
    return 0;
}

void sfx_texture(u32 tex, u32 w, u32 h, const void *data, u32 bytes)
{
    char path[MAX_PATH];
    PvrImage im;
    AcquireSRWLockExclusive(&tx_lock);
    for (int i = 0; i < TX_COUNT; i++) {
        if (w != tx_side[i] || h != tx_side[i] || bytes != tx_bytes[i])
            continue;
        if (!tx_file[i]) {
            snprintf(path, sizeof path, "%s/_packIos/%s", rt_guest_bundle, tx_name[i]);
            tx_file[i] = rt_read_file(path, &tx_len[i]);
        }
        if (pvr_read(tx_file[i], tx_len[i], &im) && im.size >= bytes && !memcmp(im.data, data, bytes))
            InterlockedExchange(&tx_id[i], (LONG)tex);
    }
    ReleaseSRWLockExclusive(&tx_lock);
}

void sfx_texture_deleted(u32 tex)
{
    for (int i = 0; tex && i < TX_COUNT; i++)
        InterlockedCompareExchange(&tx_id[i], 0, (LONG)tex);
}
