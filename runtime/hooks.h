#ifndef RECOMP_HOOKS_H
#define RECOMP_HOOKS_H

#include "arm_rt.h"

typedef struct RecompHooks {
    u32 lock_ipad2;
    u32 ipad3_scale;
    u32 enhanced_far_plane;
} RecompHooks;

extern RecompHooks recomp_hooks;

u32 recomp_profile_lock(const char *name);
void recomp_lod_scale(u32 scene);
void recomp_lod_ranges(u32 sel, u32 name);
void recomp_spawn_scale(void);
float recomp_despawn_square(float d2);
int recomp_hud_hidden(u32 element);
u32 recomp_device_class(void);
void recomp_glive_offline(u32 lr);
int recomp_pump_sleep(void);
u32 recomp_lock_drag(void);
void recomp_tip_begin(void);
void recomp_tip_shown(u32 size);
void recomp_tip_closed(void);
u32 recomp_text(u32 mgr, u32 pack, u32 index, u32 text);
void recomp_title_done(void);
_Noreturn void recomp_quit_game(void);
void recomp_continue_game(void);

#endif
