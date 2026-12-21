#include <math.h>
#include <stdio.h>
#include <string.h>
#include "compat.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>

#include "eagl.h"
#include "fxgl.h"
#include "postfx.h"

#define AO_RADIUS 90.0f
#define AO_INTENSITY 2.6f
#define AO_RADIUS_MAX 0.06f
#define AO_RANGE 30000.0f
#define AO_STRENGTH 0.85f
#define BLOOM_DIV 4
#define BLOOM_GAIN 0.6f
#define BLOOM_LIFT 0.15f
#define ROLL_KNEE 0.8f

enum { P_AO, P_BLUR, P_DOWN, P_BRIGHT, P_GAUSS, P_COMBINE, P_FXAA, P_COUNT };
enum { T_DEPTH, T_AO1, T_AO2, T_DOWN, T_B1, T_B2, T_SCENE, T_FXAA, T_COUNT };

typedef struct {
    GLuint tex, fb;
    int w, h;
} Target;

static volatile LONG want[POST_SETTINGS];
static int ready, broken, high, igpu, shown_high = -1;
static SDL_GLContext ctx;
static FxProg progs[P_COUNT];
static Target tg[T_COUNT];
static float proj_a, proj_b, proj_fx, proj_fy, proj_hi;
static u32 proj_frame;
static float bloom_factor[3] = {0.7f, 0.55f, 0.5f}, bloom_thr[3] = {0.5f, 0.5f, 0.5f};

static const char vs_quad[] = "#version 120\n"
                              "varying vec2 uv;\n"
                              "void main() { uv = gl_Vertex.xy * 0.5 + 0.5; gl_Position = vec4(gl_Vertex.xy, 0.0, 1.0); }\n";

#define DEPTH_HELPERS                                                                                              \
    "uniform sampler2D dep;\n"                                                                                     \
    "uniform vec4 proj;\n"                                                                                         \
    "uniform vec2 foc;\n"                                                                                          \
    "float lin(vec2 t) { float d = texture2D(dep, t).r; return d < proj.z ? proj.y / (2.0 * d / proj.z - 1.0 + " \
    "proj.x) : 1e9; }\n"                                                                                           \
    "vec3 pos(vec2 t, float z) { return vec3((t * 2.0 - 1.0) * foc * z, -z); }\n"

static const char fs_ao[] =
    "#version 120\n" DEPTH_HELPERS
    "uniform vec4 par;\n"
    "uniform vec2 px;\n"
    "varying vec2 uv;\n"
    "void main() {\n"
    "  float z = lin(uv);\n"
    "  if (z > proj.w) { gl_FragColor = vec4(1.0); return; }\n"
    "  vec3 p = pos(uv, z);\n"
    "  vec2 ox = vec2(px.x, 0.0), oy = vec2(0.0, px.y);\n"
    "  vec3 pr = pos(uv + ox, lin(uv + ox)) - p, pl = p - pos(uv - ox, lin(uv - ox));\n"
    "  vec3 pu = pos(uv + oy, lin(uv + oy)) - p, pd = p - pos(uv - oy, lin(uv - oy));\n"
    "  vec3 n = normalize(cross(abs(pr.z) < abs(pl.z) ? pr : pl, abs(pu.z) < abs(pd.z) ? pu : pd));\n"
    "  if (dot(n, p) > 0.0) n = -n;\n"
    "  float r = min(par.x / (2.0 * z * foc.y), par.y);\n"
    "  vec2 sx = vec2(r * foc.y / foc.x, r);\n"
    "  float rot = 6.2831853 * fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));\n"
    "  float occ = 0.0, r2 = par.x * par.x;\n"
    "  for (int i = 0; i < 12; i++) {\n"
    "    float a = (float(i) + 0.5) / 12.0, ang = a * 21.99 + rot;\n"
    "    vec2 t = uv + vec2(cos(ang), sin(ang)) * sx * a;\n"
    "    vec3 v = pos(t, lin(t)) - p;\n"
    "    float vv = dot(v, v);\n"
    "    occ += max(0.0, dot(v, n) - 0.004 * z) / (vv + 0.02 * r2) * clamp(1.0 - vv / (4.0 * r2), 0.0, 1.0);\n"
    "  }\n"
    "  gl_FragColor = vec4(vec3(clamp(1.0 - par.z * occ * par.x / 12.0, 0.0, 1.0)), 1.0);\n"
    "}\n";

static const char fs_blur[] = "#version 120\n" DEPTH_HELPERS
                              "uniform sampler2D src;\n"
                              "uniform vec2 dir;\n"
                              "varying vec2 uv;\n"
                              "void main() {\n"
                              "  float z = lin(uv), s = 0.0, w = 0.0;\n"
                              "  for (int i = -4; i <= 4; i++) {\n"
                              "    vec2 t = uv + dir * float(i);\n"
                              "    float k = exp(-float(i * i) / 8.0) * exp(-abs(lin(t) - z) / (0.03 * z + 1.0));\n"
                              "    s += texture2D(src, t).r * k;\n"
                              "    w += k;\n"
                              "  }\n"
                              "  gl_FragColor = vec4(vec3(s / w), 1.0);\n"
                              "}\n";

static const char fs_down[] = "#version 120\n"
                              "uniform sampler2D src;\n"
                              "uniform vec2 px;\n"
                              "varying vec2 uv;\n"
                              "void main() {\n"
                              "  vec3 c = texture2D(src, uv + vec2(-px.x, -px.y)).rgb + texture2D(src, uv + vec2(px.x, "
                              "-px.y)).rgb\n"
                              "         + texture2D(src, uv + vec2(-px.x, px.y)).rgb + texture2D(src, uv + px).rgb;\n"
                              "  gl_FragColor = vec4(c * 0.25, 1.0);\n"
                              "}\n";

static const char fs_bright[] = "#version 120\n"
                                "uniform sampler2D src;\n"
                                "uniform float thr;\n"
                                "varying vec2 uv;\n"
                                "void main() {\n"
                                "  vec3 avg = texture2D(src, vec2(0.5), 16.0).rgb;\n"
                                "  float la = dot(avg, vec3(0.2126, 0.7152, 0.0722));\n"
                                "  float t = thr + 0.22 * smoothstep(0.25, 0.6, la) - 0.18 * (1.0 - smoothstep(0.06, "
                                "0.22, la));\n"
                                "  vec3 c = texture2D(src, uv, -16.0).rgb;\n"
                                "  float l = dot(c, vec3(0.2126, 0.7152, 0.0722));\n"
                                "  gl_FragColor = vec4(c * (max(l - t, 0.0) / max(l, 0.001)), 1.0);\n"
                                "}\n";

static const char fs_gauss[] = "#version 120\n"
                               "uniform sampler2D src;\n"
                               "uniform vec2 dir;\n"
                               "varying vec2 uv;\n"
                               "void main() {\n"
                               "  vec3 c = texture2D(src, uv).rgb * 0.2270270;\n"
                               "  c += (texture2D(src, uv + dir * 1.3846154).rgb + texture2D(src, uv - dir * "
                               "1.3846154).rgb) * 0.3162162;\n"
                               "  c += (texture2D(src, uv + dir * 3.2307692).rgb + texture2D(src, uv - dir * "
                               "3.2307692).rgb) * 0.0702703;\n"
                               "  gl_FragColor = vec4(c, 1.0);\n"
                               "}\n";

static const char fs_combine[] = "#version 120\n"
                                 "uniform sampler2D scene, ao, glow;\n"
                                 "uniform vec4 opt;\n"
                                 "uniform vec3 tint, thr;\n"
                                 "varying vec2 uv;\n"
                                 "void main() {\n"
                                 "  vec4 s = texture2D(scene, uv);\n"
                                 "  vec3 c = s.rgb;\n"
                                 "  if (opt.x > 0.0) c *= mix(1.0, texture2D(ao, uv).r, opt.x);\n"
                                 "  if (opt.y > 0.0) {\n"
                                 "    c += max(c - thr, 0.0) * tint + texture2D(glow, uv).rgb * tint * opt.y;\n"
                                 "    float m = max(c.r, max(c.g, c.b));\n"
                                 "    if (m > opt.z) c *= (opt.z + (1.0 - opt.z) * (1.0 - exp(-(m - opt.z) / (1.0 - "
                                 "opt.z)))) / m;\n"
                                 "  }\n"
                                 "  gl_FragColor = vec4(c, s.a);\n"
                                 "}\n";

static const char fs_fxaa[] =
    "#version 120\n"
    "uniform sampler2D src;\n"
    "uniform vec2 rcp;\n"
    "varying vec2 uv;\n"
    "float lum(vec2 t) { return dot(texture2D(src, t).rgb, vec3(0.2126, 0.7152, 0.0722)); }\n"
    "void main() {\n"
    "  vec4 m = texture2D(src, uv);\n"
    "  float lM = dot(m.rgb, vec3(0.2126, 0.7152, 0.0722));\n"
    "  float lN = lum(uv + vec2(0.0, rcp.y)), lS = lum(uv - vec2(0.0, rcp.y));\n"
    "  float lE = lum(uv + vec2(rcp.x, 0.0)), lW = lum(uv - vec2(rcp.x, 0.0));\n"
    "  float hi = max(max(max(lN, lS), max(lE, lW)), lM), lo = min(min(min(lN, lS), min(lE, lW)), lM);\n"
    "  float range = hi - lo;\n"
    "  if (range < max(0.0312, hi * 0.125)) { gl_FragColor = vec4(m.rgb, 1.0); return; }\n"
    "  float lNW = lum(uv + vec2(-rcp.x, rcp.y)), lNE = lum(uv + rcp);\n"
    "  float lSW = lum(uv - rcp), lSE = lum(uv + vec2(rcp.x, -rcp.y));\n"
    "  float sub = clamp(abs((2.0 * (lN + lS + lE + lW) + lNW + lNE + lSW + lSE) / 12.0 - lM) / range, 0.0, 1.0);\n"
    "  sub = smoothstep(0.0, 1.0, sub);\n"
    "  sub = sub * sub * 0.75;\n"
    "  float eh = abs(lNW + lNE - 2.0 * lN) + 2.0 * abs(lW + lE - 2.0 * lM) + abs(lSW + lSE - 2.0 * lS);\n"
    "  float ev = abs(lNW + lSW - 2.0 * lW) + 2.0 * abs(lN + lS - 2.0 * lM) + abs(lNE + lSE - 2.0 * lE);\n"
    "  bool horz = eh >= ev;\n"
    "  float l1 = horz ? lS : lW, l2 = horz ? lN : lE;\n"
    "  float g1 = abs(l1 - lM), g2 = abs(l2 - lM), grad = 0.25 * max(g1, g2);\n"
    "  float st = horz ? rcp.y : rcp.x, la;\n"
    "  if (g1 >= g2) { st = -st; la = 0.5 * (l1 + lM); } else { la = 0.5 * (l2 + lM); }\n"
    "  vec2 c = uv + (horz ? vec2(0.0, st * 0.5) : vec2(st * 0.5, 0.0));\n"
    "  vec2 off = horz ? vec2(rcp.x, 0.0) : vec2(0.0, rcp.y);\n"
    "  vec2 u1 = c - off, u2 = c + off;\n"
    "  float e1 = lum(u1) - la, e2 = lum(u2) - la;\n"
    "  bool d1 = abs(e1) >= grad, d2 = abs(e2) >= grad;\n"
    "  float q[8] = float[8](1.0, 1.0, 1.0, 1.5, 2.0, 2.0, 4.0, 8.0);\n"
    "  for (int i = 0; i < 8; i++) {\n"
    "    if (d1 && d2) break;\n"
    "    if (!d1) { u1 -= off * q[i]; e1 = lum(u1) - la; d1 = abs(e1) >= grad; }\n"
    "    if (!d2) { u2 += off * q[i]; e2 = lum(u2) - la; d2 = abs(e2) >= grad; }\n"
    "  }\n"
    "  float t1 = horz ? uv.x - u1.x : uv.y - u1.y, t2 = horz ? u2.x - uv.x : u2.y - uv.y;\n"
    "  bool near1 = t1 < t2;\n"
    "  float fo = -min(t1, t2) / (t1 + t2) + 0.5;\n"
    "  if (((near1 ? e1 : e2) < 0.0) == (lM < la)) fo = 0.0;\n"
    "  fo = max(fo, sub);\n"
    "  vec2 f = uv + (horz ? vec2(0.0, fo * st) : vec2(fo * st, 0.0));\n"
    "  gl_FragColor = vec4(texture2D(src, f).rgb, 1.0);\n"
    "}\n";

static const char *const prog_fs[P_COUNT] = {fs_ao, fs_blur, fs_down, fs_bright, fs_gauss, fs_combine, fs_fxaa};
static const char *const prog_name[P_COUNT] = {"ao", "ao blur", "downsample", "bright pass", "blur", "combine",
                                               "fxaa"};
static const char *const uni_names[P_COUNT][FX_UNIFORMS] = {
    {"dep", "proj", "foc", "par", "px"}, {"dep", "proj", "foc", "src", "dir"}, {"src", "px"}, {"src", "thr"},
    {"src", "dir"}, {"scene", "ao", "glow", "opt", "tint", "thr"}, {"src", "rcp"}};

int post_gpu_high(void)
{
    static int detected = -1;
    int p = (int)want[POST_PROFILE];
    if (detected < 0)
        detected = fx_integrated_gpu();
    return p == 2 || (p != 1 && !detected);
}

void post_set(int what, int v)
{
    if (what >= 0 && what < POST_SETTINGS)
        InterlockedExchange(&want[what], v);
}

static void pick_profile(void)
{
    int p = (int)want[POST_PROFILE];
    high = p == 2 || (p != 1 && !igpu);
    if (high != shown_high)
        rt_log("[post] quality %s (%s)\n", high ? "HIGH" : "LOW",
               p ? "GPU_PROFILE" : igpu ? "integrated GPU detected" : "discrete GPU detected");
    shown_high = high;
}

int post_wants(void) { return !broken && (want[POST_AA] || want[POST_AO] || want[POST_BLOOM]); }
int post_a2c(void) { return (int)want[POST_A2C]; }
int post_own_bloom(void) { return !broken && ready && want[POST_BLOOM]; }

void post_projection(const float *m, float depth_hi)
{
    u32 frame = eagl_frames();
    if (proj_frame == frame)
        return;
    float wx = m[3], wy = m[7], wz = m[11], ww = m[15];
    float zx = m[2], zy = m[6], zz = m[10], zw = m[14];
    float w2 = wx * wx + wy * wy + wz * wz;
    if (w2 <= 0)
        return;
    float a = -(zx * wx + zy * wy + zz * wz) / w2;
    float xs = sqrtf(m[0] * m[0] + m[4] * m[4] + m[8] * m[8]), ys = sqrtf(m[1] * m[1] + m[5] * m[5] + m[9] * m[9]);
    float wl = sqrtf(w2);
    if (xs <= 0 || ys <= 0)
        return;
    proj_a = a;
    proj_b = zw + a * ww;
    proj_fx = wl / xs;
    proj_fy = wl / ys;
    proj_hi = depth_hi;
    proj_frame = frame;
}

void post_bloom_native(const float *factor, const float *threshold)
{
    if (factor)
        memcpy(bloom_factor, factor, sizeof bloom_factor);
    if (threshold)
        memcpy(bloom_thr, threshold, sizeof bloom_thr);
}

static void target(Target *t, int w, int h, GLenum ifmt, GLenum fmt, GLenum type, int mip)
{
    w = w > 1 ? w : 1;
    h = h > 1 ? h : 1;
    if (t->tex && t->w == w && t->h == h)
        return;
    GLenum filter = fmt == GL_DEPTH_COMPONENT ? GL_NEAREST : GL_LINEAR;
    if (!t->fb)
        q_glGenFramebuffers(1, &t->fb);
    fx_tex(&t->tex, ifmt, fmt, type, w, h, mip ? GL_LINEAR_MIPMAP_LINEAR : filter, filter);
    if (mip)
        q_glGenerateMipmap(GL_TEXTURE_2D);
    q_glBindFramebuffer(GL_FRAMEBUFFER, t->fb);
    q_glFramebufferTexture2D(GL_FRAMEBUFFER, fmt == GL_DEPTH_COMPONENT ? GL_DEPTH_ATTACHMENT : GL_COLOR_ATTACHMENT0,
                             GL_TEXTURE_2D, t->tex, 0);
    if (fmt == GL_DEPTH_COMPONENT) {
        glDrawBuffer(GL_NONE);
        glReadBuffer(GL_NONE);
    }
    if (!fx_fb_check("post", "pass", ifmt, w, h))
        broken = 1;
    t->w = w;
    t->h = h;
}

static int setup(void)
{
    if (ready && ctx == SDL_GL_GetCurrentContext())
        return !broken;
    if (ready) {
        rt_log("[post] GL context changed; effects off\n");
        broken = 1;
        return 0;
    }
    ready = 1;
    ctx = SDL_GL_GetCurrentContext();
    if (!fx_load() || !fx_units("post", FX_UNIT_POST_B + 1)) {
        broken = 1;
        return 0;
    }
    for (int i = 0; i < P_COUNT; i++)
        if (!fx_build(&progs[i], vs_quad, prog_fs[i], NULL, uni_names[i], "post", prog_name[i])) {
            broken = 1;
            return 0;
        }
    igpu = fx_integrated_gpu();
    pick_profile();
    rt_log("[post] FXAA, ambient occlusion and bloom passes ready\n");
    return 1;
}

static void pass(int p, Target *dst)
{
    q_glBindFramebuffer(GL_FRAMEBUFFER, dst->fb);
    glViewport(0, 0, dst->w, dst->h);
    q_glUseProgram(progs[p].id);
    glBegin(GL_TRIANGLE_STRIP);
    glVertex2f(-1, -1);
    glVertex2f(1, -1);
    glVertex2f(-1, 1);
    glVertex2f(1, 1);
    glEnd();
}

static void use_tex(int unit, GLuint tex)
{
    q_glActiveTexture(GL_TEXTURE0 + (GLenum)unit);
    glBindTexture(GL_TEXTURE_2D, tex);
}

static void depth_uniforms(const FxProg *p, float range)
{
    q_glUniform1i(p->u[0], FX_UNIT_POST_A);
    q_glUniform4f(p->u[1], proj_a, proj_b, proj_hi, range);
    q_glUniform2f(p->u[2], 1.0f / proj_fx, 1.0f / proj_fy);
}

static void caps_set(u32 caps, int on)
{
    static const GLenum cap[] = {GL_BLEND, GL_DEPTH_TEST, GL_CULL_FACE, GL_STENCIL_TEST, GL_SCISSOR_TEST};
    for (int i = 0; i < 5; i++)
        if (caps & 1u << i) {
            if (on)
                glEnable(cap[i]);
            else
                glDisable(cap[i]);
        }
}

static void occlusion(const FxFrame *f)
{
    int div = high ? 1 : 2;
    target(&tg[T_DEPTH], f->w, f->h, f->depth_format, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, 0);
    target(&tg[T_AO1], f->w / div, f->h / div, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, 0);
    target(&tg[T_AO2], f->w / div, f->h / div, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, 0);
    q_glBindFramebuffer(GL_READ_FRAMEBUFFER, f->depth_fb);
    q_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, tg[T_DEPTH].fb);
    q_glBlitFramebuffer(0, 0, f->w, f->h, 0, 0, f->w, f->h, GL_DEPTH_BUFFER_BIT, GL_NEAREST);
    use_tex(FX_UNIT_POST_A, tg[T_DEPTH].tex);
    const FxProg *p = &progs[P_AO];
    q_glUseProgram(p->id);
    depth_uniforms(p, AO_RANGE);
    q_glUniform4f(p->u[3], AO_RADIUS, AO_RADIUS_MAX, AO_INTENSITY, 0);
    q_glUniform2f(p->u[4], 1.0f / (float)f->w, 1.0f / (float)f->h);
    pass(P_AO, &tg[T_AO1]);
    p = &progs[P_BLUR];
    q_glUseProgram(p->id);
    depth_uniforms(p, AO_RANGE);
    q_glUniform1i(p->u[3], FX_UNIT_POST_B);
    use_tex(FX_UNIT_POST_B, tg[T_AO1].tex);
    q_glUniform2f(p->u[4], 1.0f / (float)tg[T_AO1].w, 0);
    pass(P_BLUR, &tg[T_AO2]);
    use_tex(FX_UNIT_POST_B, tg[T_AO2].tex);
    q_glUniform2f(p->u[4], 0, 1.0f / (float)tg[T_AO1].h);
    pass(P_BLUR, &tg[T_AO1]);
}

static void glow(const FxFrame *f)
{
    int w = f->w / BLOOM_DIV, h = f->h / BLOOM_DIV;
    target(&tg[T_DOWN], w, h, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, 1);
    target(&tg[T_B1], w, h, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, 0);
    target(&tg[T_B2], w, h, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, 0);
    use_tex(FX_UNIT_POST_B, f->tex);
    q_glUseProgram(progs[P_DOWN].id);
    q_glUniform1i(progs[P_DOWN].u[0], FX_UNIT_POST_B);
    q_glUniform2f(progs[P_DOWN].u[1], 1.0f / (float)f->w, 1.0f / (float)f->h);
    pass(P_DOWN, &tg[T_DOWN]);
    use_tex(FX_UNIT_POST_B, tg[T_DOWN].tex);
    q_glGenerateMipmap(GL_TEXTURE_2D);
    q_glUseProgram(progs[P_BRIGHT].id);
    q_glUniform1i(progs[P_BRIGHT].u[0], FX_UNIT_POST_B);
    q_glUniform1f(progs[P_BRIGHT].u[1], (bloom_thr[0] + bloom_thr[1] + bloom_thr[2]) / 3.0f + BLOOM_LIFT);
    pass(P_BRIGHT, &tg[T_B1]);
    q_glUseProgram(progs[P_GAUSS].id);
    q_glUniform1i(progs[P_GAUSS].u[0], FX_UNIT_POST_B);
    use_tex(FX_UNIT_POST_B, tg[T_B1].tex);
    q_glUniform2f(progs[P_GAUSS].u[1], 1.0f / (float)w, 0);
    pass(P_GAUSS, &tg[T_B2]);
    use_tex(FX_UNIT_POST_B, tg[T_B2].tex);
    q_glUniform2f(progs[P_GAUSS].u[1], 0, 1.0f / (float)h);
    pass(P_GAUSS, &tg[T_B1]);
}

int post_begin(const FxFrame *f)
{
    if (!post_wants() || f->w <= 0 || f->h <= 0 || f->vp[2] <= 0 || f->vp[3] <= 0 || !setup())
        return 0;
    pick_profile();
    int ao = want[POST_AO] && proj_frame && eagl_frames() - proj_frame < 2 && proj_fx > 0 &&
             (f->depth_format == GL_DEPTH_COMPONENT24 || f->depth_format == GL_DEPTH_COMPONENT16);
    int bloom = (int)want[POST_BLOOM];
    caps_set(f->caps, 0);
    GLuint scene = f->tex;
    if (ao)
        occlusion(f);
    if (bloom)
        glow(f);
    if ((ao || bloom) && !broken) {
        target(&tg[T_SCENE], f->w, f->h, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, 0);
        const FxProg *p = &progs[P_COMBINE];
        q_glUseProgram(p->id);
        use_tex(0, f->tex);
        use_tex(FX_UNIT_POST_A, tg[T_AO1].tex);
        use_tex(FX_UNIT_POST_B, tg[T_B1].tex);
        q_glUniform1i(p->u[0], 0);
        q_glUniform1i(p->u[1], FX_UNIT_POST_A);
        q_glUniform1i(p->u[2], FX_UNIT_POST_B);
        q_glUniform4f(p->u[3], ao ? AO_STRENGTH : 0, bloom ? BLOOM_GAIN : 0, ROLL_KNEE, 0);
        q_glUniform3f(p->u[4], bloom_factor[0], bloom_factor[1], bloom_factor[2]);
        q_glUniform3f(p->u[5], bloom_thr[0], bloom_thr[1], bloom_thr[2]);
        pass(P_COMBINE, &tg[T_SCENE]);
        scene = tg[T_SCENE].tex;
    }
    int aa = want[POST_AA] && !broken;
    if (aa) {
        target(&tg[T_FXAA], f->vp[2], f->vp[3], GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, 0);
        q_glBindFramebuffer(GL_FRAMEBUFFER, tg[T_FXAA].fb);
        glViewport(0, 0, f->vp[2], f->vp[3]);
    } else {
        q_glBindFramebuffer(GL_FRAMEBUFFER, f->target_fb);
        glViewport(f->vp[0], f->vp[1], f->vp[2], f->vp[3]);
    }
    use_tex(FX_UNIT_POST_A, 0);
    use_tex(FX_UNIT_POST_B, 0);
    use_tex(0, scene);
    q_glActiveTexture(f->active_texture);
    q_glUseProgram(f->program);
    caps_set(f->caps, 1);
    return aa ? 2 : 1;
}

void post_end(const FxFrame *f, int mode)
{
    if (mode != 2) {
        use_tex(0, f->tex);
        q_glActiveTexture(f->active_texture);
        return;
    }
    caps_set(f->caps, 0);
    q_glBindFramebuffer(GL_FRAMEBUFFER, f->target_fb);
    glViewport(f->vp[0], f->vp[1], f->vp[2], f->vp[3]);
    q_glUseProgram(progs[P_FXAA].id);
    q_glUniform1i(progs[P_FXAA].u[0], 0);
    q_glUniform2f(progs[P_FXAA].u[1], 1.0f / (float)f->vp[2], 1.0f / (float)f->vp[3]);
    use_tex(0, tg[T_FXAA].tex);
    glBegin(GL_TRIANGLE_STRIP);
    glVertex2f(-1, -1);
    glVertex2f(1, -1);
    glVertex2f(-1, 1);
    glVertex2f(1, 1);
    glEnd();
    use_tex(0, f->tex);
    q_glActiveTexture(f->active_texture);
    q_glUseProgram(f->program);
    caps_set(f->caps, 1);
}
