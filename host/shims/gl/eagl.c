#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "compat.h"

#include "eagl.h"
#include "gles2.h"
#include "ui.h"
#include "window.h"

typedef struct {
    u32 isa, api, sharegroup;
    SDL_GLContext gl;
    EaglState *state;
    u32 drawable_rb, drawable_layer;
    int drawable_w, drawable_h;
    u32 shown;
} Ctx;
#define CX(o) ((Ctx *)GP(o))

static __thread u32 cur;
static SDL_GLContext first_gl;
static u32 frames;
static u32 cls_sharegroup;

EaglState *eagl_state(void) { return cur ? CX(cur)->state : NULL; }
u32 eagl_frames(void) { return frames; }

static id init_api(CPU *c, id self, u32 api, u32 share)
{
    if (api != 1 && api != 2) {
        rt_log("[eagl] EAGLContext with API %u refused\n", api);
        objc_release(self);
        return 0;
    }
    if (api == 1)
        rt_unimpl("EAGLContext OpenGL ES 1 (the game asks for ES 2)", c->r[14]);
    Ctx *x = CX(self);
    x->api = api;
    SDL_GLContext prev = SDL_GL_GetCurrentContext();
    if (first_gl && prev != first_gl)
        SDL_GL_MakeCurrent(ui_window, first_gl);
    x->gl = SDL_GL_CreateContext(ui_window);
    if (!x->gl)
        rt_fatal("OpenGL context: %s", SDL_GetError());
    if (!first_gl) {
        first_gl = x->gl;
        SDL_GL_MakeCurrent(ui_window, first_gl);
        gles2_load();
    }
    SDL_GL_MakeCurrent(ui_window, prev);
    x->state = calloc(1, sizeof *x->state);
    if (!x->state)
        rt_fatal("out of memory (EAGL state)");
    gles2_state_init(x->state);
    x->sharegroup = share ? objc_retain(share) : ns_alloc(cls_sharegroup, 8);
    rt_log("[eagl] EAGLContext 0x%08x: OpenGL ES %u, sharegroup 0x%08x%s\n", self, api, x->sharegroup,
           share ? " (given)" : "");
    return self;
}
static void c_initWithAPI(CPU *c) { ret_i(c, init_api(c, SELF, ARG(0), 0)); }
static void c_initWithAPIShare(CPU *c) { ret_i(c, init_api(c, SELF, ARG(0), ARG(1))); }

static void c_setCurrent(CPU *c)
{
    id ctx = ARG(0), old = cur;
    if (ctx != old) {
        cur = objc_retain(ctx);
        objc_release(old);
    }
    gles2_flush_uploads();
    int ok = SDL_GL_MakeCurrent(ui_window, ctx ? CX(ctx)->gl : NULL);
    static __thread int said;
    if (!ok || rt_trace || (ctx && !said++))
        rt_log("[eagl] thread %lu: current context 0x%08x%s%s\n", GetCurrentThreadId(), ctx, ok ? "" : " FAILED: ",
               ok ? "" : SDL_GetError());
    ret_i(c, ok ? 1 : 0);
}
static void c_current(CPU *c) { ret_i(c, cur); }
static void c_api(CPU *c) { ret_i(c, CX(SELF)->api); }
static void c_sharegroup(CPU *c) { ret_i(c, CX(SELF)->sharegroup); }
static void c_dealloc(CPU *c)
{
    Ctx *x = CX(SELF);
    if (x->gl && x->gl != first_gl) {
        if (SDL_GL_GetCurrentContext() == x->gl)
            SDL_GL_MakeCurrent(ui_window, NULL);
        SDL_GL_DestroyContext(x->gl);
    }
    free(x->state);
    objc_release(x->sharegroup);
    objc_free_instance(SELF);
}

static void c_storage(CPU *c)
{
    Ctx *x = CX(SELF);
    id layer = ARG(1);
    float w = UI_SCREEN_W, h = UI_SCREEN_H, s = 1;
    if (layer)
        ui_layer_size(layer, &w, &h, &s);
    x->drawable_w = (int)(w * s + 0.5f);
    x->drawable_h = (int)(h * s + 0.5f);
    x->drawable_layer = layer;
    x->drawable_rb = gles2_drawable_storage(x->drawable_w, x->drawable_h);
    rt_log("[eagl] drawable storage: renderbuffer %u, %d x %d pixels (%g x %g points, scale %g)%s\n",
           x->drawable_rb, x->drawable_w, x->drawable_h, w, h, s, x->drawable_rb ? "" : " (no renderbuffer bound)");
    ret_i(c, x->drawable_rb != 0);
}

static void c_present(CPU *c)
{
    Ctx *x = CX(SELF);
    frames++;
    if (x->drawable_rb && (x->state->draws != x->shown || win_stale()))
        win_present(x->drawable_rb, x->drawable_w, x->drawable_h, x->drawable_layer);
    x->shown = x->state->draws;
    ret_i(c, x->drawable_rb != 0);
}

void eagl_init(void)
{
    objc_host_size("EAGLContext", sizeof(Ctx));
    cls_sharegroup = ns_class("EAGLSharegroup");
    static const NsMethod ctx[] = {
        {"initWithAPI:", c_initWithAPI, 0}, {"initWithAPI:sharegroup:", c_initWithAPIShare, 0},
        {"setCurrentContext:", c_setCurrent, 1}, {"currentContext", c_current, 1}, {"API", c_api, 0},
        {"sharegroup", c_sharegroup, 0}, {"dealloc", c_dealloc, 0},
        {"renderbufferStorage:fromDrawable:", c_storage, 0}, {"presentRenderbuffer:", c_present, 0},
        {NULL, NULL, 0}};
    ns_methods("EAGLContext", ctx);
}
