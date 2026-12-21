#include <math.h>
#include <stdint.h>
#include <string.h>

#include "hooks.h"
#include "rt.h"
#include "ui.h"
#include "window.h"

RecompHooks recomp_hooks = {1, 0, 0};

#define PROFILE_VECTOR 0x6d16e4u
#define PROFILE_ROW 0xd8u
#define PROFILE_STREAM_POOL_KB 0x0cu
#define PROFILE_FAR_HIGH 0x10u
#define PROFILE_FAR_LOW 0x14u
#define PROFILE_LODS 0x2cu
#define PROFILE_STREAM_ADD 0x88u
#define PROFILE_STREAM_REMOVE 0x98u
#define PROFILE_SPAWN_CAPS 0x40u
#define PROFILE_SPAWN_CAPS_END 0x50u
#define SCENE_LOD_DEFAULTS 0xc0u
#define LOD_GROUP 0x60u
#define LOD_GROUP_ON_FOOT 0x14u
#define LOD_GROUP_DRIVING 0x20u
#define LOD_OVERRIDE 0x1cu
#define LOD_OVERRIDE_ON_FOOT 0x04u
#define LOD_OVERRIDE_DRIVING 0x10u
#define SELECTOR_RANGES 0x0cu
#define SELECTOR_RANGES_DRIVING 0x18u
#define UNITS_PER_M 100.0f
#define SHORT_FLOOR_NUM 3u
#define SHORT_FLOOR_DEN 4u

static u32 far_num, far_den;
static float despawn_k2 = 1.0f;

static void scale_field(u32 row, u32 field, u32 num, u32 den)
{
    u32 old = LD32(row + field), v = (u32)((uint64_t)old * num / den);
    rt_log("[hooks] profile +0x%02x %u -> %u\n", field, old, v);
    ST32(row + field, v);
}

static void scale_f32(u32 a, float k)
{
    float f;
    memcpy(&f, ARM_GPTR(a), 4);
    f *= k;
    memcpy(ARM_GPTR(a), &f, 4);
}

static void scale_cull(u32 vec, float k)
{
    u32 b = LD32(vec), e = LD32(vec + 4u);
    if (e >= b + 4u)
        scale_f32(e - 4u, k);
}

u32 recomp_profile_lock(const char *name)
{
    u32 begin = LD32(PROFILE_VECTOR), end = LD32(PROFILE_VECTOR + 4u);
    u32 len = (u32)strlen(name);
    u32 i = 0;
    for (u32 row = begin; end >= PROFILE_ROW && row <= end - PROFILE_ROW; row += PROFILE_ROW, i++) {
        u32 s = LD32(row + 4u);
        if (LD32(s - 0xcu) == len && memcmp(ARM_GPTR(s), name, len) == 0) {
            rt_log("[hooks] profile lock: \"%s\" = row %u of gPerfProfiles (%u rows)\n", name, i,
                   (end - begin) / PROFILE_ROW);
            u32 far = LD32(row + PROFILE_FAR_HIGH), want = recomp_hooks.enhanced_far_plane;
            if (want && far) {
                far_num = want, far_den = far;
                scale_field(row, PROFILE_STREAM_POOL_KB, want, far);
                scale_field(row, PROFILE_STREAM_ADD, want, far);
                scale_field(row, PROFILE_STREAM_REMOVE, want, far);
                scale_field(row, PROFILE_FAR_HIGH, want, far);
                scale_field(row, PROFILE_FAR_LOW, want, far);
                for (u32 f = PROFILE_SPAWN_CAPS; f < PROFILE_SPAWN_CAPS_END; f += 4u)
                    scale_field(row, f, want, far);
                float k = (float)want / (float)far;
                u32 b = LD32(row + PROFILE_LODS), e = LD32(row + PROFILE_LODS + 4u), n = 0;
                for (u32 g = b; e >= b && g + LOD_OVERRIDE <= e; g += LOD_OVERRIDE, n++) {
                    scale_cull(g + LOD_OVERRIDE_ON_FOOT, k);
                    scale_cull(g + LOD_OVERRIDE_DRIVING, k);
                }
                rt_log("[hooks] cull distances x%.2f: %u profile LOD overrides\n", k, n);
            }
            return i;
        }
    }
    rt_log("[hooks] profile \"%s\" not among %u rows; device detection kept\n", name, i);
    return 0xFFFFFFFFu;
}

void recomp_lod_scale(u32 scene)
{
    if (!far_den)
        return;
    float k = (float)far_num / (float)far_den;
    u32 b = LD32(scene + SCENE_LOD_DEFAULTS), e = LD32(scene + SCENE_LOD_DEFAULTS + 4u), n = 0;
    for (u32 g = b; e >= b && g + LOD_GROUP <= e; g += LOD_GROUP, n++) {
        scale_cull(g + LOD_GROUP_ON_FOOT, k);
        scale_cull(g + LOD_GROUP_DRIVING, k);
    }
    rt_log("[hooks] cull distances x%.2f: %u lod.gmap groups\n", k, n);
}

static float raise_last(u32 vec, float least)
{
    u32 b = LD32(vec), e = LD32(vec + 4u);
    float f = 0.0f;
    if (e < b + 4u)
        return f;
    memcpy(&f, ARM_GPTR(e - 4u), 4);
    if (f > 0.0f && f < least)
        memcpy(ARM_GPTR(e - 4u), &least, 4);
    return f;
}

void recomp_lod_ranges(u32 sel, u32 name)
{
    static const char far_groups[][3] = {"b0", "p0", "p1", "t0"};
    if (!far_den || !sel || !name)
        return;
    const char *s = (const char *)ARM_GPTR(name), *mask = strchr(s, '#');
    u32 n = (LD32(sel + SELECTOR_RANGES + 4u) - LD32(sel + SELECTOR_RANGES)) / 4u;
    if (!mask || !n)
        return;
    int drawn_past = n < strlen(mask + 1) && mask[1 + n] == '1';
    if (drawn_past && n < 2)
        return;
    float least = (float)(far_num * SHORT_FLOOR_NUM / SHORT_FLOOR_DEN);
    for (size_t i = 0; i < sizeof far_groups / sizeof *far_groups; i++)
        if ((size_t)(mask - s) == 2 && memcmp(s, far_groups[i], 2) == 0)
            least = (float)far_num;
    float foot = raise_last(sel + SELECTOR_RANGES, least), drive = raise_last(sel + SELECTOR_RANGES_DRIVING, least);
    rt_log("[hooks] lod ranges %s: %s at %.0f m on foot, %.0f m driving, now at least %.0f m\n", s,
           drawn_past ? "last level" : "cull", foot / UNITS_PER_M, drive / UNITS_PER_M, least / UNITS_PER_M);
}

#define SPAWN_CFG 0x6d4694u
#define SPAWN_CFG_SIZE 0x20u
#define SPAWN_CFG_INTS 0x08u
#define SPAWN_CFG_INTS_END 0x18u
#define SPAWN_CFG_SQUARES 0x18u
#define SPAWN_REC 0x6d4754u
#define SPAWN_REC_SIZE 0x34u
#define SPAWN_REC_RADII 0x0cu
#define SPAWN_REC_SQUARES 0x14u
#define SPAWN_KINDS 6u

void recomp_spawn_scale(void)
{
    if (!far_den)
        return;
    float k = sqrtf((float)far_num / (float)far_den);
    for (u32 i = 0; i < SPAWN_KINDS; i++) {
        u32 cfg = SPAWN_CFG + i * SPAWN_CFG_SIZE, rec = SPAWN_REC + i * SPAWN_REC_SIZE;
        for (u32 f = SPAWN_CFG_INTS; f < SPAWN_CFG_INTS_END; f += 4u)
            ST32(cfg + f, (u32)(int32_t)((float)(int32_t)LD32(cfg + f) * k));
        for (u32 f = 0; f < 8u; f += 4u) {
            scale_f32(cfg + SPAWN_CFG_SQUARES + f, k * k);
            scale_f32(rec + SPAWN_REC_RADII + f, k);
            scale_f32(rec + SPAWN_REC_SQUARES + f, k * k);
        }
    }
    despawn_k2 = k * k;
    rt_log("[hooks] spawn and despawn radii x%.2f\n", k);
}

float recomp_despawn_square(float d2)
{
    return d2 * despawn_k2;
}

#define CLASS_RETINA 0x6d1040u
#define CLASS_SCALE 0x66c724u
#define CLASS_IPAD 0x5a1dbbu

u32 recomp_device_class(void)
{
    float s = ui_scale;
    *(u8 *)ARM_GPTR(CLASS_RETINA) = s > 1.001f;
    memcpy(ARM_GPTR(CLASS_SCALE), &s, 4);
    rt_log("[hooks] asset class \"ipad\" at scale %.4f\n", s);
    return CLASS_IPAD;
}

#define GLIVE_OPENED 0x6d0dccu

void recomp_glive_offline(u32 lr)
{
    rt_unimpl("Gameloft LIVE! (-[GameDelegate startGLLive:], GLive UIKit screens, no server): closed on open", lr);
    ST8(GLIVE_OPENED, 1u);
}

int recomp_pump_sleep(void) { return win_pump_idle(); }

void recomp_quit_game(void) { ui_terminate("EXIT on the main menu"); }
