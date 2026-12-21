#ifndef RT_PVRTC_H
#define RT_PVRTC_H

#include "arm_rt.h"

#define PVR_PVRTC4 0x19u

typedef struct {
    const u8 *data;
    u32 w, h, fmt, size;
} PvrImage;

int pvr_read(const u8 *file, u32 len, PvrImage *im);
u32 pvrtc_size(int is2bit, u32 w, u32 h);
u8 *pvrtc_rgba(const u8 *data, u32 size, int is2bit, u32 w, u32 h);

#endif
