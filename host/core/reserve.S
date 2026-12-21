#include "layout.h"

    .section .gsimg,"bw"
    .globl _rt_reserve_start
_rt_reserve_start:
    .space RT_RESERVE_END - RT_RESERVE_START
