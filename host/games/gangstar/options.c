#include <math.h>
#include <stdio.h>
#include <string.h>
#include "compat.h"

#include "controls.h"
#include "eagl.h"
#include "gles2.h"
#include "hooks.h"
#include "ns.h"
#include "options.h"
#include "postfx.h"
#include "scenefx.h"
#include "text.h"
#include "window.h"

#define FN_RESULT 0x0u
#define PAGE_SEEN_MS 250
#define PAGE_GAP_FRAMES 8
#define NOTE_MS 1750
#define TAB_ON 100.0
#define TAB_OFF 35.0
#define FIXED_ALPHA 65.0
#define TEXT_ACTIVE 0xffffffu
#define RES_MAX 10
#define COUNT(a) (int)(sizeof a / sizeof *a)
#define FPS_MAX (COUNT(v_fps) + 2)
#define DAYTIME (0x661290u + RT_SLIDE)
#define DAYTIME_CLOCK 0xcu
#define DAYTIME_PREV 0x14u
#define DAYTIME_FADE 0x4cu
#define DAY_PERIODS 4
#define DAY_HOURS 24
#define MINUTE_MS 60000LL
#define TIME_RANDOM (-1)
#define MAIN_FRAMES 3

enum { TAB_GAME, TAB_VIDEO, TAB_VISUALS, TAB_PATCH };
enum { WHEN_NOW, WHEN_START };

typedef struct {
    const char *key, *label;
    int tab, when, n;
    const int *vals;
    const char *const *names;
} Setting;

static const int v_mode[] = {0, 1, 2}, v_two[] = {0, 1}, v_profile[] = {0, 1, 2}, v_day[] = {0, 1, 2, 3, 4}, v_refl[] = {3, 0, 1, 2}, v_msaa[] = {0, 2, 4, 8}, v_aniso[] = {0, 2, 4, 8, 16},
                 v_fps[] = {0, 30, 40, 45, 50, 60, 72, 75, 82, 90, 100, 120, 144, 165, 180, 240};
static const char *const n_mode[] = {"WINDOWED", "BORDERLESS", "FULLSCREEN"};
static const char *const n_aspect[] = {"WIDESCREEN", "4:3 (IPAD)"};
static const char *const n_msaa[] = {"OFF", "2X", "4X", "8X"};
static const char *const n_aniso[] = {"OFF", "2X", "4X", "8X", "16X"};
static const char *const n_onoff[] = {"OFF", "ON"};
static const char *const n_live[] = {"SHOWN", "HIDDEN"};
static const char *const n_bloom[] = {"IPAD", "SOFT GLOW"};
static const char *const n_profile[] = {"AUTO", "LOW", "HIGH"};
static const char *const n_refl[] = {"AUTO", "OFF", "LOW", "HIGH"};
static const char *const n_day[] = {"GAME CLOCK", "DAWN", "DAY", "DUSK", "NIGHT"};

#define CYCLE(v, names) COUNT(v), v, names
static const Setting sets[SET_COUNT] = {
    [SET_DISPLAY_MODE] = {"DISPLAY_MODE", "DISPLAY MODE", TAB_VIDEO, WHEN_NOW, CYCLE(v_mode, n_mode)},
    [SET_RESOLUTION] = {NULL, "RESOLUTION", TAB_VIDEO, WHEN_NOW, 0, NULL, NULL},
    [SET_ASPECT] = {"ASPECT_4_3", "ASPECT RATIO", TAB_VIDEO, WHEN_START, CYCLE(v_two, n_aspect)},
    [SET_MSAA] = {"MSAA_SAMPLES", "ANTI-ALIASING (MSAA)", TAB_VIDEO, WHEN_NOW, CYCLE(v_msaa, n_msaa)},
    [SET_ANISO] = {"ANISOTROPIC_FILTERING", "ANISOTROPIC FILTERING", TAB_VIDEO, WHEN_NOW, CYCLE(v_aniso, n_aniso)},
    [SET_VSYNC] = {"VSYNC", "VSYNC", TAB_VIDEO, WHEN_NOW, CYCLE(v_two, n_onoff)},
    [SET_FPS_CAP] = {"FPS_CAP", "FPS CAP", TAB_VIDEO, WHEN_NOW, 0, NULL, NULL},
    [SET_FAR_PLANE] = {"ENHANCED_FAR_PLANE", "ENHANCED FAR PLANE", TAB_PATCH, WHEN_START, CYCLE(v_two, n_onoff)},
    [SET_HIDE_TOUCH_HUD] = {"HIDE_TOUCH_HUD", "HIDE TOUCH HUD", TAB_PATCH, WHEN_NOW, CYCLE(v_two, n_onoff)},
    [SET_TIP_AUTO_CLOSE] = {"TUTORIAL_AUTO_CLOSE", "AUTO-CLOSE TUTORIAL TIPS", TAB_PATCH, WHEN_NOW,
                            CYCLE(v_two, n_onoff)},
    [SET_MUSIC_SHUFFLE] = {"MUSIC_SHUFFLE", "MUSIC SHUFFLE", TAB_PATCH, WHEN_NOW, CYCLE(v_two, n_onoff)},
    [SET_SHADER_CACHE] = {"SHADER_CACHE", "SHADER CACHE", TAB_PATCH, WHEN_START, CYCLE(v_two, n_onoff)},
    [SET_THROTTLE] = {"BACKGROUND_THROTTLE", "BACKGROUND THROTTLE", TAB_PATCH, WHEN_NOW, CYCLE(v_two, n_onoff)},
    [SET_HIDE_GLIVE] = {"HIDE_GLIVE", "GAMELOFT LIVE BUTTON", TAB_PATCH, WHEN_NOW, CYCLE(v_two, n_live)},
    [SET_POST_AA] = {"POST_AA", "FXAA (POST AA)", TAB_VISUALS, WHEN_NOW, CYCLE(v_two, n_onoff)},
    [SET_A2C] = {"ALPHA_TO_COVERAGE", "ALPHA TO COVERAGE", TAB_VISUALS, WHEN_NOW, CYCLE(v_two, n_onoff)},
    [SET_AO] = {"AMBIENT_OCCLUSION", "AMBIENT OCCLUSION", TAB_VISUALS, WHEN_NOW, CYCLE(v_two, n_onoff)},
    [SET_BLOOM] = {"BLOOM", "BLOOM", TAB_VISUALS, WHEN_NOW, CYCLE(v_two, n_bloom)},
    [SET_GPU_PROFILE] = {"GPU_PROFILE", "EFFECTS QUALITY", TAB_VISUALS, WHEN_NOW, CYCLE(v_profile, n_profile)},
    [SET_TIME_OF_DAY] = {"TIME_OF_DAY", "TIME OF DAY", TAB_GAME, WHEN_NOW, CYCLE(v_day, n_day)},
    [SET_RANDOM_TIME] = {"RANDOM_TIME_OF_DAY", "RANDOM TIME ON CONTINUE", TAB_GAME, WHEN_NOW, CYCLE(v_two, n_onoff)},
    [SET_REFLECT] = {"REFLECTION_QUALITY", "REFLECTION QUALITY", TAB_VISUALS, WHEN_NOW, CYCLE(v_refl, n_refl)},
    [SET_WATER_REFL] = {"WATER_REFLECTIONS", "WATER REFLECTIONS", TAB_VISUALS, WHEN_NOW, CYCLE(v_two, n_onoff)},
    [SET_CAR_REFL] = {"VEHICLE_REFLECTIONS", "VEHICLE REFLECTIONS", TAB_VISUALS, WHEN_NOW, CYCLE(v_two, n_onoff)},
    [SET_SHADOWS] = {"DYNAMIC_SHADOWS", "DYNAMIC SHADOWS", TAB_VISUALS, WHEN_NOW, CYCLE(v_two, n_onoff)},
    [SET_SHADOW_Q] = {"SHADOW_QUALITY", "SHADOW QUALITY", TAB_VISUALS, WHEN_NOW, CYCLE(v_profile, n_profile)},
    [SET_SUN_MOON] = {"SUN_MOON", "SUN AND MOON", TAB_VISUALS, WHEN_NOW, CYCLE(v_two, n_onoff)},
};
static const char *const tab_name[OPT_TABS] = {"GAME", "VIDEO", "VISUALS", "GAME PATCH"};
static const int common_res[][2] = {{1280, 720}, {1366, 768}, {1600, 900}, {1920, 1080}, {2560, 1440}, {3840, 2160}};

static int value[SET_COUNT], tab, page, version = 1, window_dirty, fps_ini, time_pending;
static Uint64 page_seen, note_until;
static u32 page_frame, main_frame;
static const char *note = "";

int options_get(int set) { return set >= 0 && set < SET_COUNT ? value[set] : 0; }

int options_main_menu(void)
{
    return main_frame && eagl_frames() - main_frame <= MAIN_FRAMES && !text_title_waiting();
}

static void say(const char *s)
{
    note = s;
    note_until = SDL_GetTicks() + NOTE_MS;
}

static int row_set(int row)
{
    int n = 0;
    for (int i = 0; i < SET_COUNT; i++)
        if (sets[i].tab == tab && n++ == page * OPT_ROWS + row)
            return i;
    return -1;
}

static int pages(void)
{
    int n = 0;
    for (int i = 0; i < SET_COUNT; i++)
        n += sets[i].tab == tab;
    return (n + OPT_ROWS - 1) / OPT_ROWS;
}

static int full_screen_keys(void) { return value[SET_DISPLAY_MODE] == 2; }

static void res_now(int *w, int *h)
{
    int full = full_screen_keys();
    *w = rt_config_int(full ? "FULLSCREEN_WIDTH" : "WINDOW_WIDTH");
    *h = rt_config_int(full ? "FULLSCREEN_HEIGHT" : "WINDOW_HEIGHT");
    if (*w <= 0 || *h <= 0)
        *w = *h = 0;
}

static int res_list(int out[RES_MAX][2])
{
    int dw, dh, n = 1;
    win_desktop_size(&dw, &dh);
    out[0][0] = out[0][1] = 0;
    for (int i = 0; i < COUNT(common_res); i++)
        if (common_res[i][0] <= dw && common_res[i][1] <= dh && (common_res[i][0] != dw || common_res[i][1] != dh))
            out[n][0] = common_res[i][0], out[n++][1] = common_res[i][1];
    if (!full_screen_keys())
        out[n][0] = dw, out[n++][1] = dh;
    return n;
}

static void res_text(char *out, size_t n)
{
    int w, h, dw, dh;
    win_desktop_size(&dw, &dh);
    res_now(&w, &h);
    if (value[SET_DISPLAY_MODE] == 1 || (!w && full_screen_keys()))
        snprintf(out, n, "NATIVE %d X %d", dw, dh);
    else if (!w)
        snprintf(out, n, "AUTO");
    else
        snprintf(out, n, "%d X %d", w, h);
}

static void res_click(void)
{
    if (value[SET_DISPLAY_MODE] == 1) {
        say("BORDERLESS USES THE DESKTOP SIZE");
        return;
    }
    int list[RES_MAX][2], n = res_list(list), w, h, i = 0;
    res_now(&w, &h);
    while (i < n && (list[i][0] != w || list[i][1] != h))
        i++;
    if (i < n) {
        i = (i + 1) % n;
    } else {
        i = 0;
        while (i < n && list[i][0] * list[i][1] <= w * h)
            i++;
        i %= n;
    }
    int full = full_screen_keys();
    rt_config_set_int(full ? "FULLSCREEN_WIDTH" : "WINDOW_WIDTH", list[i][0]);
    rt_config_set_int(full ? "FULLSCREEN_HEIGHT" : "WINDOW_HEIGHT", list[i][1]);
    rt_log("[options] %s resolution %dx%d\n", full ? "full-screen" : "window", list[i][0], list[i][1]);
    window_dirty = 1;
    say("SAVED");
}

static int index_of(const Setting *st, int v)
{
    for (int i = 0; i < st->n; i++)
        if (st->vals[i] == v)
            return i;
    return -1;
}

static int next_value(const Setting *st, int v)
{
    int i = index_of(st, v);
    if (i >= 0)
        return st->vals[(i + 1) % st->n];
    for (i = 0; i < st->n; i++)
        if (st->vals[i] > v)
            return st->vals[i];
    return st->vals[0];
}

static int fps_list(int out[FPS_MAX])
{
    int extra[2] = {(int)(win_refresh_hz() + 0.5f), fps_ini}, n = 0;
    for (int i = 0; i < COUNT(v_fps); i++)
        out[n++] = v_fps[i];
    for (int e = 0; e < COUNT(extra); e++) {
        int v = extra[e], i = 0;
        while (i < n && out[i] < v)
            i++;
        if (v <= 0 || (i < n && out[i] == v))
            continue;
        memmove(out + i + 1, out + i, (size_t)(n - i) * sizeof *out);
        out[i] = v;
        n++;
    }
    return n;
}

static int fps_next(int v)
{
    int list[FPS_MAX], n = fps_list(list), i = 0;
    while (i < n && list[i] <= v)
        i++;
    return i < n ? list[i] : list[0];
}

static void apply(int set)
{
    switch (set) {
    case SET_DISPLAY_MODE:
    case SET_VSYNC:
    case SET_FPS_CAP:
    case SET_THROTTLE: window_dirty = 1; break;
    case SET_MSAA: gles2_set_msaa(value[set]); break;
    case SET_ANISO: gles2_set_aniso(value[set]); break;
    case SET_MUSIC_SHUFFLE: music_set_shuffle(value[set]); break;
    case SET_POST_AA: post_set(POST_AA, value[set]); break;
    case SET_A2C: post_set(POST_A2C, value[set]); break;
    case SET_AO: post_set(POST_AO, value[set]); break;
    case SET_BLOOM: post_set(POST_BLOOM, value[set]); break;
    case SET_GPU_PROFILE: post_set(POST_PROFILE, value[set]); break;
    case SET_TIME_OF_DAY: time_pending = value[set]; break;
    case SET_REFLECT: sfx_set(SFX_REFLECT, value[set]); break;
    case SET_WATER_REFL: sfx_set(SFX_WATER, value[set]); break;
    case SET_CAR_REFL: sfx_set(SFX_CARS, value[set]); break;
    case SET_SHADOWS: sfx_set(SFX_SHADOWS, value[set]); break;
    case SET_SHADOW_Q: sfx_set(SFX_SHADOW_Q, value[set]); break;
    case SET_SUN_MOON: sfx_set(SFX_SUN_MOON, value[set]); break;
    }
}

void options_load(void)
{
    for (int i = 0; i < SET_COUNT; i++)
        if (sets[i].key) {
            value[i] = rt_config_int(sets[i].key);
            apply(i);
        }
    window_dirty = time_pending = 0;
    fps_ini = value[SET_FPS_CAP];
}

void recomp_continue_game(void) { time_pending = value[SET_RANDOM_TIME] ? TIME_RANDOM : value[SET_TIME_OF_DAY]; }

void options_play_tick(void)
{
    if (!time_pending)
        return;
    const float *f = GP(DAYTIME + DAYTIME_FADE);
    int minutes;
    if (time_pending == TIME_RANDOM) {
        minutes = SDL_rand(DAY_HOURS * 60);
    } else {
        float a = f[time_pending], b = f[time_pending % DAY_PERIODS + 1];
        if (b < a)
            b += DAY_HOURS;
        minutes = (int)lroundf((a + f[0] + b) * 30.0f) % (DAY_HOURS * 60);
    }
    time_pending = 0;
    long long ms = minutes * MINUTE_MS;
    memcpy(GP(DAYTIME + DAYTIME_CLOCK), &ms, sizeof ms);
    memcpy(GP(DAYTIME + DAYTIME_PREV), &ms, sizeof ms);
    rt_log("[options] clock set to %02d:%02d\n", minutes / 60, minutes % 60);
}

static void store(int set, int v)
{
    value[set] = v;
    rt_config_set_int(sets[set].key, v);
    apply(set);
    rt_log("[options] %s=%d\n", sets[set].key, v);
}

static void click(int el)
{
    version++;
    note = "";
    if (el >= OPT_TAB && el < OPT_TAB + OPT_TABS) {
        tab = el - OPT_TAB;
        page = 0;
    } else if (el == OPT_PREV || el == OPT_NEXT) {
        int n = pages();
        page = (page + (el == OPT_NEXT ? 1 : n - 1)) % (n ? n : 1);
    } else if (el >= OPT_VALUE && el < OPT_VALUE + OPT_ROWS) {
        int set = row_set(el - OPT_VALUE);
        if (set == SET_RESOLUTION) {
            res_click();
        } else if (set >= 0) {
            store(set, set == SET_FPS_CAP ? fps_next(value[set]) : next_value(&sets[set], value[set]));
            say(sets[set].when == WHEN_START ? "SAVED, RESTART TO APPLY" : "SAVED");
        }
    } else if (el == OPT_RESET && tab != TAB_GAME) {
        for (int i = 0; i < SET_COUNT; i++) {
            if (sets[i].tab != tab)
                continue;
            if (i == SET_RESOLUTION) {
                static const char *const keys[] = {"WINDOW_WIDTH", "WINDOW_HEIGHT", "FULLSCREEN_WIDTH",
                                                   "FULLSCREEN_HEIGHT"};
                for (int k = 0; k < COUNT(keys); k++)
                    rt_config_set_int(keys[k], 0);
                window_dirty = 1;
            } else if (value[i] != rt_config_default(sets[i].key)) {
                store(i, rt_config_default(sets[i].key));
            }
        }
        rt_log("[options] %s defaults restored\n", tab_name[tab]);
        say("RESET COMPLETE");
    }
}

static int tab_restarts(void)
{
    for (int i = 0; i < SET_COUNT; i++)
        if (sets[i].tab == tab && sets[i].when == WHEN_START)
            return 1;
    return 0;
}

static void text(int el, char *out, size_t n)
{
    out[0] = 0;
    int set = -1, row = (el - OPT_LABEL) % OPT_ROWS;
    if (el >= OPT_LABEL && el < OPT_RESET)
        set = row_set(row);
    if (el >= OPT_TAB && el < OPT_TAB + OPT_TABS) {
        snprintf(out, n, "%s", tab_name[el - OPT_TAB]);
    } else if (el == OPT_STATUS) {
        snprintf(out, n, "%s", *note ? note : tab_restarts() ? "* RESTART TO APPLY" : "");
    } else if (el == OPT_RESET) {
        snprintf(out, n, "RESET DEFAULTS");
    } else if (el == OPT_TITLE) {
        snprintf(out, n, "%s", text_title());
    } else if (el == OPT_QUIT) {
        snprintf(out, n, "EXIT");
    } else if (el == OPT_PREV || el == OPT_NEXT) {
        snprintf(out, n, "%s", el == OPT_PREV ? "<" : ">");
    } else if (el == OPT_PAGE) {
        if (pages() > 1)
            snprintf(out, n, "PAGE %d OF %d", page + 1, pages());
    } else if (set < 0) {
        return;
    } else if (el < OPT_VALUE) {
        snprintf(out, n, "%s%s", sets[set].label, sets[set].when == WHEN_START ? " *" : "");
    } else if (set == SET_RESOLUTION) {
        res_text(out, n);
    } else if (set == SET_FPS_CAP && value[set] <= 0) {
        snprintf(out, n, "UNLIMITED");
    } else {
        int i = index_of(&sets[set], value[set]);
        if (i >= 0)
            snprintf(out, n, "%s", sets[set].names[i]);
        else
            snprintf(out, n, "%d", value[set]);
    }
}

static double number(int el, int op)
{
    int is_tab = el >= OPT_TAB && el < OPT_TAB + OPT_TABS, sel = is_tab && el - OPT_TAB == tab;
    if (op == CTL_OP_COLOR)
        return sel ? TEXT_ACTIVE : controls_box_text();
    if (op == CTL_OP_ALPHA) {
        if (is_tab)
            return sel ? TAB_ON : TAB_OFF;
        if (el >= OPT_VALUE && el < OPT_RESET && row_set(el - OPT_VALUE) == SET_RESOLUTION &&
            value[SET_DISPLAY_MODE] == 1)
            return FIXED_ALPHA;
        return TAB_ON;
    }
    if (el == OPT_MAIN) {
        main_frame = eagl_frames();
        return 1;
    }
    if (el == OPT_NATIVE)
        return tab == TAB_GAME;
    if (el == OPT_LIVE)
        return !value[SET_HIDE_GLIVE];
    if (el == OPT_TITLE)
        return text_title_waiting() ? 1 + controls_pad_prompts() : 0;
    if (el == OPT_RESET)
        return tab != TAB_GAME;
    if (el == OPT_PREV || el == OPT_NEXT)
        return pages() > 1;
    if (el >= OPT_LABEL && el < OPT_RESET)
        return row_set((el - OPT_LABEL) % OPT_ROWS) >= 0;
    return 1;
}

static void native_game(CPU *c)
{
    u32 fn = c->r[0], result = rd32(fn + FN_RESULT);
    int el = (int)pc_arg_number(fn, 0), op = (int)pc_arg_number(fn, 1);
    char t[96];
    if (el < 0 || el >= OPT_COUNT) {
        pc_ret_number(c, result, 0);
        return;
    }
    switch (op) {
    case CTL_OP_VERSION: {
        Uint64 now = SDL_GetTicks();
        u32 frame = eagl_frames();
        if (page_seen && now - page_seen > PAGE_SEEN_MS && frame - page_frame > PAGE_GAP_FRAMES && tab != TAB_GAME) {
            tab = TAB_GAME;
            page = 0;
            note = "";
            version++;
        }
        if (*note && now >= note_until) {
            note = "";
            version++;
        }
        page_seen = now;
        page_frame = frame;
        pc_ret_number(c, result, version);
        break;
    }
    case CTL_OP_TEXT:
        text(el, t, sizeof t);
        pc_ret_string(c, result, t);
        break;
    case CTL_OP_CLICK:
        click(el);
        pc_ret_number(c, result, version);
        break;
    default:
        pc_ret_number(c, result, number(el, op));
        break;
    }
}

void options_init(void) { pc_native_register("NativePcGame", native_game); }

void options_tick(void)
{
    if (!window_dirty)
        return;
    window_dirty = 0;
    win_apply_settings();
}
