#define ARM_RT_DEFINE
#include "rt.h"

_Noreturn void recomp_jt_oob(CPU *c, u32 site, u32 idx)
{
    rt_fatal("jump table index %u out of range at 0x%08x (file 0x%08x), lr 0x%08x", idx, site, site - RT_SLIDE,
             c->r[14]);
}

_Noreturn void recomp_dead_end(CPU *c, u32 site)
{
    rt_fatal("call at 0x%08x (file 0x%08x) returned where the binary has no return path, lr 0x%08x", site,
             site - RT_SLIDE, c->r[14]);
}
