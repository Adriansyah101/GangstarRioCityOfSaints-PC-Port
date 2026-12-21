#ifndef RT_EAGL_H
#define RT_EAGL_H

#include "rt.h"

#define EAGL_ATTRIBS 16
#define EAGL_UNITS 8
typedef struct {
    u32 enabled, size, type, normalized, stride, pointer, buffer;
} EaglAttrib;
typedef struct {
    EaglAttrib attrib[EAGL_ATTRIBS];
    u32 array_buffer, element_buffer, framebuffer, renderbuffer, program, active_texture;
    u32 draws, scissor_test, color_mask_off, caps, tex0;
    u32 tex2d[EAGL_UNITS], texcube[EAGL_UNITS], blend_src, blend_dst, blend_eq, depth_func, depth_mask, cull, front;
    float clear_color[4], clear_depth;
} EaglState;

EaglState *eagl_state(void);
u32 eagl_frames(void);

#endif
