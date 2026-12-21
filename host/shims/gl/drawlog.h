#ifndef RT_DRAWLOG_H
#define RT_DRAWLOG_H

#include "fxgl.h"

typedef void DlView(const float *wvp, float *out);
typedef void DlMarkDraw(const FxDraw *d, u32 tag, const float *wvp, const float *dr, const float *quad);

int dl_init(void);
void dl_reset(void);
void dl_buffer_changed(u32 buf);
int dl_client_attribs(const EaglState *st);
int dl_vertex(const FxDraw *d, u32 n, float *xyz);
u32 dl_records(void);
u32 dl_casters(void);
void dl_record(const FxDraw *d);
void dl_mark(const FxDraw *d, u32 tag, const float *quad);
void dl_caster(const FxDraw *d);
void dl_replay(const FxDraw *d, DlView *view, DlMarkDraw *mark);
void dl_draw_casters(DlView *view, int loc);

#endif
