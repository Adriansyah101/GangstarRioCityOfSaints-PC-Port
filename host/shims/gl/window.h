#ifndef RT_WINDOW_H
#define RT_WINDOW_H

#include "ns.h"

void win_create(void);
void win_toggle_fullscreen(void);
void win_apply_settings(void);
void win_desktop_size(int *w, int *h);
float win_refresh_hz(void);
void win_mark_stale(void);
int win_stale(void);
int win_pump_idle(void);
int win_to_landscape(float wx, float wy, float *lx, float *ly);
void win_shots(const char *dir, double every);
void win_screenshot(void);
void win_present(u32 rb, int w, int h, id layer);
void win_movie_frame(const u8 *bgrx, int w, int h);
void win_movie_end(void);

#endif
