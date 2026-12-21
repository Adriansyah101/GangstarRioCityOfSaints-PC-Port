#ifndef RT_SCENEFX_H
#define RT_SCENEFX_H

#include "fxgl.h"

enum { SFX_REFLECT, SFX_WATER, SFX_CARS, SFX_SHADOWS, SFX_SHADOW_Q, SFX_SUN_MOON, SFX_SETTINGS };
enum { SFX_K_CUTOUT = 2, SFX_K_WATER = 4, SFX_K_CAR = 8, SFX_K_WORLD = 16 };

void sfx_init(void);
void sfx_set(int what, int v);
char *sfx_rewrite(char *src, int vertex);
u32 sfx_shader_kind(const char *src);
void sfx_linked(u32 prog, u32 kind);
int sfx_texture_wanted(u32 w, u32 h, u32 bytes);
void sfx_texture(u32 tex, u32 w, u32 h, const void *data, u32 bytes);
void sfx_texture_deleted(u32 tex);
int sfx_draw(const FxDraw *d);

#endif
