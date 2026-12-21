#ifndef RT_FXGL_H
#define RT_FXGL_H

#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>

#include "eagl.h"

#define FX_FUNCS(X) \
    X(void, glActiveTexture, (GLenum)) X(void, glAttachShader, (GLuint, GLuint)) \
    X(void, glBindAttribLocation, (GLuint, GLuint, const GLchar *)) X(void, glBindBuffer, (GLenum, GLuint)) \
    X(void, glBindFramebuffer, (GLenum, GLuint)) \
    X(void, glBlendEquation, (GLenum)) \
    X(void, glBlitFramebuffer, (GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum)) \
    X(GLenum, glCheckFramebufferStatus, (GLenum)) X(void, glCompileShader, (GLuint)) \
    X(GLuint, glCreateProgram, (void)) X(GLuint, glCreateShader, (GLenum)) \
    X(void, glDeleteProgram, (GLuint)) X(void, glDeleteShader, (GLuint)) \
    X(void, glDisableVertexAttribArray, (GLuint)) X(void, glEnableVertexAttribArray, (GLuint)) \
    X(void, glFramebufferTexture2D, (GLenum, GLenum, GLenum, GLuint, GLint)) \
    X(void, glGenFramebuffers, (GLsizei, GLuint *)) X(void, glGenerateMipmap, (GLenum)) \
    X(void, glGetBufferSubData, (GLenum, GLintptr, GLsizeiptr, void *)) \
    X(void, glGetProgramiv, (GLuint, GLenum, GLint *)) \
    X(void, glGetProgramInfoLog, (GLuint, GLsizei, GLsizei *, GLchar *)) \
    X(void, glGetShaderiv, (GLuint, GLenum, GLint *)) \
    X(void, glGetShaderInfoLog, (GLuint, GLsizei, GLsizei *, GLchar *)) \
    X(GLint, glGetUniformLocation, (GLuint, const GLchar *)) X(void, glLinkProgram, (GLuint)) \
    X(void, glShaderSource, (GLuint, GLsizei, const GLchar *const *, const GLint *)) \
    X(void, glUniform1i, (GLint, GLint)) X(void, glUniform1f, (GLint, GLfloat)) \
    X(void, glUniform2f, (GLint, GLfloat, GLfloat)) \
    X(void, glUniform3f, (GLint, GLfloat, GLfloat, GLfloat)) \
    X(void, glUniform4f, (GLint, GLfloat, GLfloat, GLfloat, GLfloat)) \
    X(void, glUniformMatrix4fv, (GLint, GLsizei, GLboolean, const GLfloat *)) X(void, glUseProgram, (GLuint)) \
    X(void, glVertexAttribPointer, (GLuint, GLint, GLenum, GLboolean, GLsizei, const void *))

#define FX_DECL(ret, name, params) extern ret(APIENTRY *q_##name) params;
FX_FUNCS(FX_DECL)
#undef FX_DECL

#define FX_UNIFORMS 10

enum { FX_UNIT_POST_A = EAGL_UNITS, FX_UNIT_POST_B, FX_UNIT_REFL, FX_UNIT_SSR_COL, FX_UNIT_SSR_DEP, FX_UNITS };

typedef struct {
    GLuint id;
    GLint u[FX_UNIFORMS];
} FxProg;

enum { FX_CAP_BLEND = 1, FX_CAP_DEPTH = 2, FX_CAP_CULL = 4, FX_CAP_STENCIL = 8, FX_CAP_SCISSOR = 16 };
enum { FX_DRAW = 0, FX_SKIP = 1, FX_FRAME = 2 };

typedef struct {
    const EaglState *st;
    const float *wvp, *light_dir, *light_col;
    u32 prog, kind, wvp_loc, pos, elements, mode, count, type, at;
    int scene, vp[4];
    float dr[2];
} FxDraw;

typedef struct {
    u32 tex, depth_fb, depth_format, target_fb, program, caps, active_texture, bloom_loc;
    int w, h, vp[4];
    const float *bloom;
} FxFrame;

int fx_load(void);
int fx_units(const char *tag, int need);
int fx_integrated_gpu(void);
int fx_build(FxProg *p, const char *vs, const char *fs, const char *attr0, const char *const *names, const char *tag,
             const char *name);
void fx_tex(GLuint *t, GLenum ifmt, GLenum fmt, GLenum type, int w, int h, GLenum min, GLenum mag);
int fx_fb_check(const char *tag, const char *what, GLenum ifmt, int w, int h);
void fx_cap(GLenum c, int on);

void fx_gl_start(void);
char *fx_shader(char *src, const char *orig, int vertex, u32 *kind);
void fx_program_linked(u32 prog, u32 kind);
void fx_texture(u32 w, u32 h, const void *data, u32 bytes);
void fx_texture_deleted(u32 tex);
void fx_buffer_changed(u32 buf);
void fx_projection(const float *m, float depth_hi);
void fx_bloom(const float *factor, const float *threshold);
int fx_draw(const FxDraw *d);
int fx_frame_begin(const FxFrame *f);
void fx_frame_end(const FxFrame *f, int mode);

#endif
