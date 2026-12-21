#ifndef RT_UI_H
#define RT_UI_H

#include <SDL3/SDL.h>

#include "bridge.h"
#include "ns.h"

#define UI_SCREEN_W 768.0f
#define UI_SCREEN_H ui_screen_h
extern float ui_screen_h, ui_scale;
#define UI_ORIENTATION 3

#define UI_FINGERS 10
enum { UI_TOUCH_BEGAN = 0, UI_TOUCH_MOVED = 1, UI_TOUCH_ENDED = 3, UI_TOUCH_CANCELLED = 4 };

extern SDL_Window *ui_window;

void ui_init(void);
int ui_is_main_thread(void);
void ui_pump(void);
_Noreturn void ui_terminate(const char *why);
void ui_view_to_screen(id view, RtAffine *m);
id ui_layer_view(id layer);
void ui_layer_size(id layer, float *w, float *h, float *scale);
void ui_touch_event(int finger, int phase, float lx, float ly);
int ui_touch_point(float lx, float ly, float *vx, float *vy);
int movie_event(const SDL_Event *e);
void movie_init(void);
void music_init(void);

void eagl_init(void);
void rt_blocks_init(void);
void cg_init(void);
u32 h_CGImageGetWidth(u32 img);
u32 h_CGImageGetHeight(u32 img);

#endif
