#include <math.h>
#include <stdio.h>
#include <string.h>

#include "controls.h"
#include "hooks.h"
#include "options.h"
#include "rt.h"
#include "text.h"
#include "tips.h"

#define SLID(a) ((a) + RT_SLIDE)
#define THUMB(a) ((a) + RT_SLIDE + 1u)
#define IGT_HOLDER SLID(0x660cc0u)
#define IGT_MENU 4u
#define MENU_FX 4u
#define FX_HANDLE_NEW THUMB(0x3f6e4u)
#define FX_HANDLE_FREE THUMB(0x3f710u)
#define FX_CHILD THUMB(0x80c90u)
#define FX_SET THUMB(0x3f8f8u)
#define FX_HANDLE_WORDS 9
#define AS_NUMBER 2u
#define TIPS_CLOSE THUMB(0x1b3fccu)
#define TIP_SMALL 0u
#define TIP_SECONDS 5.0f
#define TIP_SCALE 62.0
#define TIP_PLACED_X 279.4
#define TIP_PIVOT_X 222.0
#define TIP_TEXT_PATH ".group.btnScroll.mc_txt.txtContent"
#define SCREEN_HOLDER SLID(0x618034u)
#define SCREEN_SIZE THUMB(0xb2cf4u)
#define SWF_W 1024.0
#define SWF_H 768
#define UNLOCK_PLACED_Y 755.0

enum { TIP_IDLE, TIP_SHOWN_SMALL, TIP_SHOWN_OTHER };
static int tip_event, tip_body = -1;
static u32 tip_size;
static float tip_left;
static u32 child_root[FX_HANDLE_WORDS], child[FX_HANDLE_WORDS];

void recomp_tip_shown(u32 size)
{
    tip_event = size == TIP_SMALL ? TIP_SHOWN_SMALL : TIP_SHOWN_OTHER;
    tip_size = size;
    tip_body = text_take_shown();
}

void recomp_tip_closed(void)
{
    tip_left = 0;
    tip_body = -1;
}

static void fx_set(u32 handle, const char *name, double v)
{
    static u32 val[3];
    val[0] = AS_NUMBER;
    memcpy(&val[1], &v, sizeof v);
    rt_call3(FX_SET, handle, GA(name), GA(val));
}

static u32 fx_child(u32 menu, const char *path)
{
    rt_call2(FX_HANDLE_NEW, GA(child_root), 0);
    rt_call4(FX_CHILD, GA(child), rd32(menu + MENU_FX), GA(path), GA(child_root));
    return GA(child);
}

static void fx_child_free(void)
{
    rt_call1(FX_HANDLE_FREE, GA(child));
    rt_call1(FX_HANDLE_FREE, GA(child_root));
}

static void tip_shrink(u32 menu)
{
    u32 clip = fx_child(menu, "tutorial_S");
    fx_set(clip, "_xscale", TIP_SCALE);
    fx_set(clip, "_yscale", TIP_SCALE);
    fx_set(clip, "_x", TIP_PLACED_X + (1 - TIP_SCALE / 100) * TIP_PIVOT_X);
    fx_child_free();
}

static void unlock_popup_lift(u32 menu)
{
    static u32 lifted, size[2];
    static int lifted_h;
    rt_call3(SCREEN_SIZE, rd32(rd32(SCREEN_HOLDER)), GA(&size[0]), GA(&size[1]));
    if (!size[0])
        return;
    int seen = (int)(size[1] * SWF_W / size[0]) + 1;
    if (seen > SWF_H)
        seen = SWF_H;
    if (menu == lifted && seen == lifted_h)
        return;
    u32 clip = fx_child(menu, "anim_unlock_popup");
    fx_set(clip, "_y", round(UNLOCK_PLACED_Y * seen / SWF_H));
    fx_child_free();
    lifted = menu;
    lifted_h = seen;
}

static void tip_retext(u32 menu)
{
    char path[64];
    if (tip_body < 0 || tip_size > TIP_SMALL + 1)
        return;
    snprintf(path, sizeof path, "%s" TIP_TEXT_PATH, tip_size == TIP_SMALL ? "tutorial_S" : "tutorial_L");
    u32 field = fx_child(menu, path);
    rt_call3(FX_SET, field, GA("htmlText"), pc_string_value(text_expand(tip_body)));
    fx_child_free();
    if (rt_trace)
        rt_log("[input] tip text redrawn for the %s\n", controls_pad_prompts() ? "gamepad" : "keyboard and mouse");
}

int tips_tick(float dt, int play, int dismiss)
{
    static int pad_shown;
    u32 menu = rd32(IGT_HOLDER + IGT_MENU);
    int event = tip_event;
    tip_event = TIP_IDLE;
    if (!menu) {
        tip_left = 0;
        tip_body = -1;
        return 0;
    }
    unlock_popup_lift(menu);
    if (pad_shown != controls_pad_prompts()) {
        pad_shown = controls_pad_prompts();
        tip_retext(menu);
    }
    if (event == TIP_SHOWN_SMALL && options_get(SET_TIP_AUTO_CLOSE)) {
        tip_shrink(menu);
        tip_left = TIP_SECONDS;
    } else if (event == TIP_SHOWN_SMALL) {
        tip_left = INFINITY;
    } else if (event == TIP_SHOWN_OTHER) {
        tip_left = 0;
    }
    if (tip_left <= 0 || !play)
        return 0;
    tip_left = dismiss ? 0 : tip_left - dt;
    if (tip_left > 0)
        return 0;
    if (rt_trace)
        rt_log("[input] tip closed %s\n", dismiss ? "by key" : "by the timer");
    rt_guest_call(rt_cpu(), TIPS_CLOSE, 0, NULL);
    return dismiss;
}
