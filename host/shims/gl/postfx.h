#ifndef RT_POSTFX_H
#define RT_POSTFX_H

#include "fxgl.h"

enum { POST_AA, POST_A2C, POST_AO, POST_BLOOM, POST_PROFILE, POST_SETTINGS };

void post_set(int what, int v);
int post_wants(void);
int post_a2c(void);
int post_gpu_high(void);
int post_own_bloom(void);
void post_projection(const float *m, float depth_hi);
void post_bloom_native(const float *factor, const float *threshold);
int post_begin(const FxFrame *f);
void post_end(const FxFrame *f, int mode);

#endif
