#ifndef RT_LOADER_H
#define RT_LOADER_H

#include "macho.h"
#include "rt.h"

extern u32 rt_init_funcs, rt_ninit;
const macho *rt_macho(void);
const macho_sect *rt_sect(const char *seg, const char *sect);
const char *rt_guard_name(u32 addr);
u32 rt_data_import(const char *name);

#endif
