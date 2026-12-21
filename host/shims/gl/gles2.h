#ifndef RT_GLES2_H
#define RT_GLES2_H

#include "eagl.h"
#include "rt.h"

void gles2_load(void);
void gles2_state_init(EaglState *s);
u32 gles2_uniform_slots(u32 prog);
const void *gles2_uniform_value(u32 prog, u32 loc, u32 *kind, u32 *len);
void gles2_uniform_apply(u32 kind, u32 loc, const void *v, u32 len);
void gles2_bind_game_fb(void);
int gles2_scene_read(u32 *fb, int *w, int *h, u32 *depth_format, u32 *color_format);
u32 gles2_drawable_storage(int w, int h);
void gles2_flush_uploads(void);
void gles2_set_msaa(int samples);
void gles2_set_aniso(int level);

#endif
