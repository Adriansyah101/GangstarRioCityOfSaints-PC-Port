#include <string.h>
#include "compat.h"

#include "drawlog.h"
#include "fxgl.h"
#include "postfx.h"
#include "scenefx.h"

#define FX_DEF(ret, name, params) ret(APIENTRY *q_##name) params;
FX_FUNCS(FX_DEF)
#undef FX_DEF

int fx_load(void)
{
    static int state;
    if (state)
        return state > 0;
    state = -1;
#define FX_LOAD(ret, name, params)                                              \
    q_##name = (ret(APIENTRY *) params)(void *)SDL_GL_GetProcAddress(#name);    \
    if (!q_##name) {                                                            \
        rt_log("[fxgl] %s missing; effects off\n", #name);                      \
        return 0;                                                               \
    }
    FX_FUNCS(FX_LOAD)
#undef FX_LOAD
    state = 1;
    return 1;
}

int fx_units(const char *tag, int need)
{
    GLint units = 0;
    glGetIntegerv(GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS, &units);
    if (units >= need)
        return 1;
    rt_log("[%s] %d texture units, %d needed; effects off\n", tag, units, need);
    return 0;
}

int fx_integrated_gpu(void)
{
    const char *vendor = (const char *)glGetString(GL_VENDOR), *renderer = (const char *)glGetString(GL_RENDERER);
    if (!vendor || !renderer)
        return 0;
    if (strstr(vendor, "Intel"))
        return 1;
    if (strstr(vendor, "NVIDIA"))
        return 0;
    return (strstr(renderer, "Radeon(TM) Graphics") || strstr(renderer, "Radeon Graphics") ||
            strstr(renderer, "Vega")) &&
           !strstr(renderer, " RX ");
}

static GLuint compile(GLenum type, const char *src, const char *tag, const char *name)
{
    GLuint s = q_glCreateShader(type);
    GLint ok = 0;
    q_glShaderSource(s, 1, &src, NULL);
    q_glCompileShader(s);
    q_glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (ok)
        return s;
    char log[1024] = "";
    q_glGetShaderInfoLog(s, sizeof log, NULL, log);
    rt_log("[%s] %s shader does not compile:\n%s\n", tag, name, log);
    q_glDeleteShader(s);
    return 0;
}

int fx_build(FxProg *p, const char *vs, const char *fs, const char *attr0, const char *const *names, const char *tag,
             const char *name)
{
    GLuint v = compile(GL_VERTEX_SHADER, vs, tag, name), f = v ? compile(GL_FRAGMENT_SHADER, fs, tag, name) : 0;
    GLint ok = 0;
    if (f) {
        p->id = q_glCreateProgram();
        q_glAttachShader(p->id, v);
        q_glAttachShader(p->id, f);
        if (attr0)
            q_glBindAttribLocation(p->id, 0, attr0);
        q_glLinkProgram(p->id);
        q_glGetProgramiv(p->id, GL_LINK_STATUS, &ok);
    }
    if (v)
        q_glDeleteShader(v);
    if (f)
        q_glDeleteShader(f);
    if (f && !ok) {
        char log[1024] = "";
        q_glGetProgramInfoLog(p->id, sizeof log, NULL, log);
        rt_log("[%s] %s program does not link:\n%s\n", tag, name, log);
        q_glDeleteProgram(p->id);
        p->id = 0;
    }
    for (int i = 0; ok && i < FX_UNIFORMS && names[i]; i++)
        p->u[i] = q_glGetUniformLocation(p->id, names[i]);
    return ok;
}

void fx_tex(GLuint *t, GLenum ifmt, GLenum fmt, GLenum type, int w, int h, GLenum min, GLenum mag)
{
    if (!*t)
        glGenTextures(1, t);
    glBindTexture(GL_TEXTURE_2D, *t);
    glTexImage2D(GL_TEXTURE_2D, 0, (GLint)ifmt, w, h, 0, fmt, type, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, (GLint)min);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, (GLint)mag);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

int fx_fb_check(const char *tag, const char *what, GLenum ifmt, int w, int h)
{
    GLenum st = q_glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (st == GL_FRAMEBUFFER_COMPLETE)
        return 1;
    rt_log("[%s] %s target %dx%d (format 0x%x) incomplete: 0x%x; effects off\n", tag, what, w, h, ifmt, st);
    return 0;
}

void fx_cap(GLenum c, int on)
{
    if (on)
        glEnable(c);
    else
        glDisable(c);
}

void fx_gl_start(void) { sfx_init(); }

char *fx_shader(char *src, const char *orig, int vertex, u32 *kind)
{
    *kind = sfx_shader_kind(orig);
    return sfx_rewrite(src, vertex);
}

void fx_program_linked(u32 prog, u32 kind) { sfx_linked(prog, kind); }

void fx_texture(u32 w, u32 h, const void *data, u32 bytes)
{
    if (!sfx_texture_wanted(w, h, bytes))
        return;
    GLint t = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &t);
    sfx_texture((u32)t, w, h, data, bytes);
}

void fx_texture_deleted(u32 tex) { sfx_texture_deleted(tex); }

void fx_buffer_changed(u32 buf) { dl_buffer_changed(buf); }

void fx_projection(const float *m, float depth_hi) { post_projection(m, depth_hi); }

void fx_bloom(const float *factor, const float *threshold) { post_bloom_native(factor, threshold); }

int fx_draw(const FxDraw *d)
{
    if (sfx_draw(d) == FX_SKIP)
        return FX_SKIP;
    return ((d->kind & SFX_K_CUTOUT) ? post_a2c() : post_wants()) ? FX_FRAME : FX_DRAW;
}

int fx_frame_begin(const FxFrame *f)
{
    int mode = post_begin(f);
    if (mode && f->bloom_loc && post_own_bloom())
        q_glUniform3f((GLint)f->bloom_loc - 1, 0.0f, 0.0f, 0.0f);
    return mode;
}

void fx_frame_end(const FxFrame *f, int mode)
{
    if (f->bloom_loc && post_own_bloom())
        q_glUniform3f((GLint)f->bloom_loc - 1, f->bloom[0], f->bloom[1], f->bloom[2]);
    post_end(f, mode);
}
