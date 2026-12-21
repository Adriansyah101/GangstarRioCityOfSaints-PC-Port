#include <math.h>
#include <stdio.h>
#include <string.h>
#include "compat.h"

#include "controls.h"
#include "game_hooks.h"
#include "hooks.h"
#include "input.h"
#include "ns.h"
#include "options.h"
#include "rt.h"
#include "script.h"
#include "text.h"
#include "ui.h"
#include "update.h"
#include "window.h"

#define SLID(a) ((a) + RT_SLIDE)
#define THUMB(a) ((a) + RT_SLIDE + 1u)
#define HUD_GLOBAL SLID(0x618354u)
#define EVMGR_GLOBAL SLID(0x618358u)
#define APP_GLOBAL SLID(0x618034u)
#define EV_DISPATCH THUMB(0xc2bb0u)
#define EV_VPTR SLID(0x661c38u)
#define CAM_MANAGER THUMB(0x110a50u)
#define ZONE_TAP THUMB(0x1fa958u)
#define SOUND_GLOBAL SLID(0x618038u)
#define SET_STATION THUMB(0x128834u)
#define SM_STATIONS 0x110u
#define SM_STATION 0x120u
#define APP_CONTROLS 0x17ad8u
#define CTL_CAR 8u
#define CTL_FLY 0xcu
#define CTL_JETPACK 0x18u
#define CTL_SNIPER 0x10u
#define CTL_VEHICLE 4u
#define VEH_FLAGS 8u
#define VEH_ACTIVE 1u
#define VEH_ROLL 0x90u
#define VEH_PITCH 0x94u
#define VEH_INFO 0x4cu
#define VEH_TYPE 0x10u
#define VT_HELICOPTER 7u
#define VT_BIKE 5u
#define PL_TILT 0x610u
#define CAM_ACTIVE 0xcu
#define CAM_TURN 0x28u
#define PLAYER_GLOBAL SLID(0x618f90u)
#define PL_TARGET 0x960u
#define PL_AIM_TIMER 0x9c0u
#define PL_UNLOCK 0x158u
#define LOCK_MARKER SLID(0x6d3638u)
#define SCOPE_CAM_VT SLID(0x61ed18u)
#define SCOPE_TOUCH 0x54u
#define SCOPE_FOV 0x74u
#define SCOPE_SET_FOV 0x30u
#define SCOPE_FOV_MIN 6.0f
#define SCOPE_FOV_MAX 50.0f

enum { EV_MOVE = 7, EV_STOP = 8, EV_STEER = 9, EV_PEDAL = 0xb, EV_BUTTON = 0xd };
enum { PH_PRESS, PH_HELD, PH_RELEASE, PH_CANCEL };
enum { ID_ATTACK = 0, ID_RELOAD = 9, ID_USE_ITEM = 10, ID_WEAPON_NEXT = 11, ID_ITEM_NEXT = 12, ID_WEAPON_PREV = 13,
       ID_ITEM_PREV = 14, ID_SCOPE_LEAVE = 18 };
enum { M_NONE, M_FOOT, M_CAR, M_HELI, M_PLANE, M_JETPACK, M_SNIPER };

#define EL_FLAGS 0x20u
#define EL_RECT 0x54u
#define EL_SHOWN 1u
#define BTN_ID 0x64u
#define BTN_DATA 0x68u
#define ZONE_ON 0x64u
#define ZONE_DRAG 0x66u
#define ZONE_POINT 0x70u

#define S_STICK 0x38u
#define S_ZONE 0xbcu
#define S_MINIMAP 0xc8u
#define S_ITEM 0xfcu
#define S_RADIO 0xa4u
#define RADIO_POWER 0xd8u
#define S_WEAPON 0xf8u
#define EL_LIVE_VT 0x18u
#define EL_BUSY_VT 0x20u
#define S_GAS 0x48u
#define S_GAS_ALT 0x50u
static const u16 s_nitro[] = {0x90, 0x94, 0};
static const u16 s_cb[] = {0xc4, 0};
static const u16 s_attack[] = {0x64, 0x44, 0x78, 0x80, 0xb8, 0};
static const u16 s_vehicle[] = {0x40, 0x74, 0x7c, 0x58, 0};
static const u16 s_sprint[] = {0x9c, 0xa0, 0};
#define S_GETUP 0x88u
static const u16 s_cover[] = {0x84, 0x5c, 0x60, 0xc0, 0x98, 0};
static const u16 s_context[] = {0x5c, 0x60, 0xc0, 0x98, 0x84, 0};
#define S_THROW 0x8cu
static const u16 s_minisave[] = {0xa8, 0};
static const u16 s_objective[] = {0xec, 0};
static const u16 s_touch_only[] = {0x38, 0x3c, 0x40, 0x44, 0x48, 0x4c, 0x50, 0x54, 0x58, 0x64, 0x68, 0x6c, 0x70,
                                   0x74, 0x78, 0x7c, 0x80, 0x84, 0x88, 0x8c, 0x9c, 0xa0, 0xb8, 0};

enum { F_MOUSE, F_GESTURE = 7, F_SCRIPT = SCRIPT_FINGER, NF = UI_FINGERS };

#define MOVE_RISE 6.0f
#define MOVE_FALL 12.0f
#define KEY_TURN 7.85f
#define WALK_MAG 0.5f
#define PAD_RUN 0.9f
#define STEER_RISE 5.0f
#define STEER_FALL 8.0f
#define MOUSE_TO_POINTS 0.6f
#define PAD_LOOK_SPEED 900.0f
#define LOOK_HOLD_MS 1500
#define PAD_DEAD 0.22f
#define PAD_DIR 0.6f
#define LEAN_DEAD 0.5f
#define TRIGGER_ON 0.5f
#define TRIGGER_OFF 0.3f
#define MAX_PADS 8
#define TAP_MS 90
#define ZOOM_STEP 4.0f
#define ZOOM_SPEED 40.0f
#define PAD_CURSOR_SPEED 900.0f
#define PI_F 3.14159265f

#define GLF_APP (0x6d499c + RT_SLIDE)
#define GLF_POST (0x482078 + RT_SLIDE + 1)
#define GLF_NOW (0x46d3f8 + RT_SLIDE + 1)
#define GLF_DEVICES 0x1001cu
#define GLF_TO_RECORD 0x34u
#define GLF_KEY_DOWN 0xcc
#define GLF_KEY_UP 0xcd
#define GLF_KEY_BACK 54
#define MENU_BACK_X 40.0f
#define MENU_BACK_Y 58.0f
#define GS_STACK SLID(0x6648b0u)
#define GS_BEGIN 0x10u
#define GS_END 0x14u
#define GS_FAILURE_VT SLID(0x61ee88u)
#define GS_BLOCKING_TIP_VT SLID(0x61ef88u)
#define BLOCKING_TIP_CLOSE THUMB(0x23a340u)
#define FN_CALL_WORDS 8
#define FN_CALL_ENV 3
#define FN_CALL_FIRST_ARG 5
#define IGT_HOLDER SLID(0x660cc0u)
#define OPT_SENSITIVITY 0x60u
#define OPT_WHEELIE 0xcau
#define SENS_MIN 0.2f
#define SENS_MAX 2.0f
#define AS_NUMBER 2u
#define MOUSE_WAKE 3.0f
#define AXIS_WAKE (PAD_DEAD * 32767.0f)

typedef struct { int down; float x, y; } Finger;
static Finger fingers[NF];

static u8 keys[SDL_SCANCODE_COUNT], mouse_btn[SDL_BUTTON_X2 + 1];
static int mouse_down, focused = 1;
static float look_dx, look_dy;
static int wheel_steps, wheel_up, wheel_down, lt_held, rt_held;
static int lock_hold;
static SDL_Gamepad *pads[MAX_PADS], *pad;
static int captured, esc_free, in_play, esc_glf, tip_eaten, tip_ok_eaten;

typedef struct { float x0, y0; Uint64 start; int began; } Tap;
#define MAX_TAPS_QUEUED 8
static Tap tapq[MAX_TAPS_QUEUED];
static int ntapq;

static void touch(int f, int phase, float x, float y)
{
    if (phase == UI_TOUCH_BEGAN && fingers[f].down)
        return;
    if (phase != UI_TOUCH_BEGAN && !fingers[f].down)
        return;
    fingers[f].down = phase == UI_TOUCH_BEGAN || phase == UI_TOUCH_MOVED;
    fingers[f].x = x, fingers[f].y = y;
    ui_touch_event(f, phase, x, y);
}

static void lift(int f) { touch(f, UI_TOUCH_ENDED, fingers[f].x, fingers[f].y); }

static u32 deref2(u32 cell)
{
    u32 p = rd32(cell);
    return p ? rd32(p) : 0;
}

static u32 hud(void) { return deref2(HUD_GLOBAL); }

static u32 slot(u32 h, u32 s) { return h ? rd32(h + s) : 0; }

static int shown(u32 el) { return el && (rd32(el + EL_FLAGS) & EL_SHOWN); }

static u32 first_shown(u32 h, const u16 *slots)
{
    for (; *slots; slots++)
        if (shown(slot(h, *slots)))
            return slot(h, *slots);
    return 0;
}

static int weapon_live(u32 h)
{
    u32 el = slot(h, S_WEAPON);
    if (!el)
        return 0;
    u32 vt = rd32(el), a[1] = {el};
    return rt_guest_call(rt_cpu(), rd32(vt + EL_LIVE_VT), 1, a) == 1 &&
           !rt_guest_call(rt_cpu(), rd32(vt + EL_BUSY_VT), 1, a);
}

static int el_rect(u32 el, float r[4])
{
    if (!shown(el))
        return 0;
    memcpy(r, GP(el + EL_RECT), 16);
    return r[2] > r[0] && r[3] > r[1];
}

static u32 fbits(float f)
{
    u32 u;
    memcpy(&u, &f, 4);
    return u;
}

static void post(u32 type, u32 a, u32 b, u32 c, u32 d)
{
    static u32 ev[6];
    u32 mgr = deref2(EVMGR_GLOBAL);
    if (!mgr)
        return;
    ev[0] = EV_VPTR, ev[1] = type, ev[2] = a, ev[3] = b, ev[4] = c, ev[5] = d;
    u32 args[2] = {mgr, GA(ev)};
    rt_guest_call(rt_cpu(), EV_DISPATCH, 2, args);
}

static void press(u32 el, u32 phase)
{
    u32 c = phase == PH_HELD ? 0xFFFFFFFFu : rd32(el + BTN_DATA), d = phase == PH_HELD ? 0 : rd32(el + BTN_DATA + 4);
    if (rt_trace && phase != PH_HELD)
        rt_log("[input] button %u phase %u\n", rd32(el + BTN_ID), phase);
    post(EV_BUTTON, phase, rd32(el + BTN_ID), c, d);
}

static void press_id(u32 id, u32 phase)
{
    if (rt_trace && phase != PH_HELD)
        rt_log("[input] button %u phase %u\n", id, phase);
    post(EV_BUTTON, phase, id, 0xFFFFFFFFu, 0);
}

typedef struct { u32 el, handler; Uint64 until; } Hold;

static void hold(Hold *b, int want, u32 el, u32 handler)
{
    if (b->el && (!want || b->handler != handler || !shown(b->el))) {
        press(b->el, want || b->handler != handler || !shown(b->el) ? PH_CANCEL : PH_RELEASE);
        b->el = 0;
        return;
    }
    if (!want || !el)
        return;
    if (!b->el) {
        b->el = el, b->handler = handler;
        press(el, PH_PRESS);
    } else {
        press(b->el, PH_HELD);
    }
}

static void tap_start(Hold *b, Uint64 now) { b->until = now + TAP_MS; }

static int tapping(const Hold *b, Uint64 now) { return now < b->until; }

static float dead_zone(float m) { return m <= PAD_DEAD ? 0 : m >= 1 ? 1 : (m - PAD_DEAD) / (1 - PAD_DEAD); }

static float pad_axis(SDL_GamepadAxis a)
{
    if (!pad)
        return 0;
    float v = SDL_GetGamepadAxis(pad, a) / 32767.0f;
    return copysignf(dead_zone(fabsf(v)), v);
}

static void pad_stick(SDL_GamepadAxis ax, SDL_GamepadAxis ay, float *x, float *y)
{
    *x = *y = 0;
    if (!pad)
        return;
    float vx = SDL_GetGamepadAxis(pad, ax) / 32767.0f, vy = SDL_GetGamepadAxis(pad, ay) / 32767.0f;
    float m = hypotf(vx, vy);
    if (m <= PAD_DEAD)
        return;
    *x = vx * dead_zone(m) / m, *y = vy * dead_zone(m) / m;
}

static float pad_trigger(SDL_GamepadAxis a) { return pad ? SDL_GetGamepadAxis(pad, a) / 32767.0f : 0; }

static void trigger_held(SDL_GamepadAxis a, int *held) { *held = pad_trigger(a) > (*held ? TRIGGER_OFF : TRIGGER_ON); }

static int pad_button(SDL_GamepadButton b) { return pad && SDL_GetGamepadButton(pad, b); }

int input_pad_dir(void)
{
    float x, y;
    pad_stick(SDL_GAMEPAD_AXIS_LEFTX, SDL_GAMEPAD_AXIS_LEFTY, &x, &y);
    if (pad_button(SDL_GAMEPAD_BUTTON_DPAD_UP) || y < -PAD_DIR)
        return UPAD_UP;
    if (pad_button(SDL_GAMEPAD_BUTTON_DPAD_DOWN) || y > PAD_DIR)
        return UPAD_DOWN;
    if (pad_button(SDL_GAMEPAD_BUTTON_DPAD_LEFT) || x < -PAD_DIR)
        return UPAD_LEFT;
    if (pad_button(SDL_GAMEPAD_BUTTON_DPAD_RIGHT) || x > PAD_DIR)
        return UPAD_RIGHT;
    return 0;
}

static int code_held(u16 k)
{
    if (!k)
        return 0;
    if (k < SDL_SCANCODE_COUNT)
        return keys[k];
    if (k == KM_WHEEL_UP)
        return wheel_up > 0;
    if (k == KM_WHEEL_DOWN)
        return wheel_down > 0;
    return k > KM_MOUSE && k <= KM_MOUSE + SDL_BUTTON_X2 && mouse_btn[k - KM_MOUSE];
}

static float pad_amount(u16 p)
{
    if (!p || !pad)
        return 0;
    if (p == PB_LT || p == PB_RT)
        return pad_trigger(p == PB_LT ? SDL_GAMEPAD_AXIS_LEFT_TRIGGER : SDL_GAMEPAD_AXIS_RIGHT_TRIGGER);
    return p <= SDL_GAMEPAD_BUTTON_COUNT && SDL_GetGamepadButton(pad, (SDL_GamepadButton)(p - 1));
}

static int pad_code(u16 p)
{
    if (p == PB_LT || p == PB_RT)
        return p == PB_LT ? lt_held : rt_held;
    return pad_amount(p) > 0;
}

static int kb(int a) { return code_held(binds[a].key[0]) || code_held(binds[a].key[1]); }

static int pd(int a) { return pad_code(binds[a].pad[0]) || pad_code(binds[a].pad[1]); }

static int act(int a) { return kb(a) || pd(a); }

static float amount(int a)
{
    if (kb(a))
        return 1.0f;
    float x = pad_amount(binds[a].pad[0]), y = pad_amount(binds[a].pad[1]);
    return x > y ? x : y;
}

static int kb_without(int a, int other)
{
    for (int i = 0; i < 2; i++) {
        u16 k = binds[a].key[i];
        if (code_held(k) && k != binds[other].key[0] && k != binds[other].key[1])
            return 1;
    }
    return 0;
}

static void set_capture(int on)
{
    if (on == captured)
        return;
    captured = on;
    SDL_SetWindowRelativeMouseMode(ui_window, on);
    look_dx = look_dy = 0;
}

static float approach(float v, float target, float rise, float fall, float dt)
{
    float step = (fabsf(target) > fabsf(v) ? rise : fall) * dt;
    return fabsf(target - v) <= step ? target : v + (target > v ? step : -step);
}

static float wrap_pi(float a)
{
    while (a > PI_F)
        a -= 2 * PI_F;
    while (a < -PI_F)
        a += 2 * PI_F;
    return a;
}

static void move(float dt, int jet)
{
    static float angle, mag;
    static int moving;
    float kx = (float)(kb(jet ? A_J_RIGHT : A_F_RIGHT) - kb(jet ? A_J_LEFT : A_F_LEFT));
    float ky = (float)(kb(jet ? A_J_FWD : A_F_FWD) - kb(jet ? A_J_BACK : A_F_BACK));
    float px, py;
    pad_stick(SDL_GAMEPAD_AXIS_LEFTX, SDL_GAMEPAD_AXIS_LEFTY, &px, &py);
    py = -py;
    float pm = sqrtf(px * px + py * py);
    if (pm > 0) {
        angle = -atan2f(px, py);
        mag = pm >= PAD_RUN ? 1.0f : pm;
    } else {
        float target = kx != 0 || ky != 0 ? (kb(A_F_WALK) ? WALK_MAG : 1.0f) : 0;
        if (target > 0) {
            float want = -atan2f(kx, ky);
            if (mag == 0)
                angle = want;
            float d = wrap_pi(want - angle), step = KEY_TURN * dt;
            angle = fabsf(d) <= step ? want : wrap_pi(angle + (d > 0 ? step : -step));
        }
        mag = approach(mag, target, MOVE_RISE, MOVE_FALL, dt);
    }
    if (mag > 0) {
        post(EV_MOVE, fbits(angle), fbits(mag), 0, 0);
        moving = 1;
    } else if (moving) {
        post(EV_STOP, 0, 0, 0, 0);
        moving = 0;
    }
}

static void drive(float dt, int mode, int bike)
{
    static float steer;
    int fly = mode == M_HELI || mode == M_PLANE;
    float kx, px;
    if (fly) {
        kx = (float)(kb(A_A_YRIGHT) - kb(A_A_YLEFT));
        px = (float)(pd(A_A_YRIGHT) - pd(A_A_YLEFT));
    } else {
        kx = (float)(kb(bike ? A_B_RIGHT : A_C_RIGHT) - kb(bike ? A_B_LEFT : A_C_LEFT));
        px = pad_axis(SDL_GAMEPAD_AXIS_LEFTX);
    }
    steer = px != 0 ? px : approach(steer, kx, STEER_RISE, STEER_FALL, dt);
    if (steer != 0)
        post(EV_STEER, steer > 0, fbits(fabsf(steer)), 0, 0);
    float gas = amount(fly ? A_A_UP : bike ? A_B_GAS : A_C_GAS);
    float brake = amount(fly ? A_A_DOWN : bike ? A_B_BRAKE : A_C_BRAKE);
    if (gas > 0.05f)
        post(EV_PEDAL, 1, fbits(gas), 0, 0);
    if (brake > 0.05f)
        post(EV_PEDAL, 0, fbits(brake), 0, 0);
}

static void tilt(float dt, u32 veh, int active)
{
    static float roll, pitch;
    if (!active) {
        roll = pitch = 0;
    } else {
        float kr = (float)(kb(A_A_RRIGHT) - kb(A_A_RLEFT));
        float kp = (float)(kb(A_A_PFWD) - kb(A_A_PBACK));
        float pr, pp;
        pad_stick(SDL_GAMEPAD_AXIS_LEFTX, SDL_GAMEPAD_AXIS_LEFTY, &pr, &pp);
        pp = -pp;
        roll = pr != 0 ? pr : approach(roll, kr, STEER_RISE, STEER_FALL, dt);
        pitch = pp != 0 ? pp : approach(pitch, kp, STEER_RISE, STEER_FALL, dt);
    }
    memcpy(GP(veh + VEH_ROLL), &roll, 4);
    memcpy(GP(veh + VEH_PITCH), &pitch, 4);
}

static void lean(float dt, u32 player, int on)
{
    static float v;
    static int leaning;
    if (!on || !player) {
        if (leaning && player)
            memset(GP(player + PL_TILT), 0, 4);
        leaning = 0, v = 0;
        return;
    }
    float py = pad ? SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY) / 32767.0f : 0, m = fabsf(py);
    py = m <= LEAN_DEAD ? 0 : copysignf(m >= 1 ? 1 : (m - LEAN_DEAD) / (1 - LEAN_DEAD), py);
    float k = (float)(code_held(binds[A_B_LEAN].key[0]) - code_held(binds[A_B_LEAN].key[1]));
    *(u8 *)GP(IGT_HOLDER + OPT_WHEELIE) = 1;
    v = py != 0 ? py : approach(v, k, STEER_RISE, STEER_FALL, dt);
    memcpy(GP(player + PL_TILT), &v, 4);
    leaning = 1;
}

static int record_point(float lx, float ly, int *rx, int *ry)
{
    static float pt[2];
    u32 app = rd32(GLF_APP);
    if (!app || !ui_touch_point(lx, ly, &pt[0], &pt[1]))
        return 0;
    u32 args[2] = {app, GA(pt)};
    u32 r = rt_guest_call(rt_cpu(), rd32(rd32(app) + GLF_TO_RECORD), 2, args);
    *rx = (s16)(r & 0xffffu), *ry = (s16)(r >> 16);
    return 1;
}

static int record_drag(float dx, float dy, float acc[2], int o[2])
{
    float cx = UI_SCREEN_H / 2, cy = UI_SCREEN_W / 2;
    int xx, xy, yx, yy;
    if (!record_point(cx, cy, &o[0], &o[1]) || !record_point(cx + 100, cy, &xx, &xy) ||
        !record_point(cx, cy + 100, &yx, &yy))
        return 0;
    float lx = hypotf((float)(xx - o[0]), (float)(xy - o[1])), ly = hypotf((float)(yx - o[0]), (float)(yy - o[1]));
    if (lx <= 0 || ly <= 0)
        return 0;
    acc[0] += dx * (float)(xx - o[0]) / lx + dy * (float)(yx - o[0]) / ly;
    acc[1] += dx * (float)(xy - o[1]) / lx + dy * (float)(yy - o[1]) / ly;
    return 1;
}

static void look(u32 h, float dx, float dy, int on_foot, Uint64 now)
{
    static float acc[2];
    static Uint64 looked_at;
    u32 zone = slot(h, S_ZONE);
    if (!zone || !*(u8 *)GP(zone + ZONE_ON))
        return;
    *(u8 *)GP(zone + ZONE_DRAG) = looked_at && (on_foot || now - looked_at < LOOK_HOLD_MS);
    int o[2];
    if (dx != 0 || dy != 0)
        record_drag(dx, dy, acc, o);
    int ix = (int)acc[0], iy = (int)acc[1];
    if (!ix && !iy)
        return;
    acc[0] -= (float)ix, acc[1] -= (float)iy;
    u32 mgr = rt_guest_call(rt_cpu(), CAM_MANAGER, 0, NULL), cam = mgr ? rd32(mgr + CAM_ACTIVE) : 0;
    if (!cam)
        return;
    looked_at = now;
    *(u8 *)GP(zone + ZONE_DRAG) = 1;
    u32 args[3] = {cam, (u32)ix, (u32)iy};
    rt_guest_call(rt_cpu(), rd32(rd32(cam) + CAM_TURN), 3, args);
}

static u32 scope_cam(void)
{
    u32 mgr = rt_guest_call(rt_cpu(), CAM_MANAGER, 0, NULL), cam = mgr ? rd32(mgr + CAM_ACTIVE) : 0;
    return cam && rd32(cam) == SCOPE_CAM_VT ? cam : 0;
}

static void aim(u32 cam, float dx, float dy)
{
    static float acc[2];
    static int down;
    s32 *pt = (s32 *)GP(cam + SCOPE_TOUCH);
    int o[2];
    if ((dx == 0 && dy == 0) || !record_drag(dx, dy, acc, o)) {
        if (down)
            memset(pt, 0, 16);
        down = 0;
        acc[0] = acc[1] = 0;
        return;
    }
    int ix = (int)acc[0], iy = (int)acc[1];
    acc[0] -= (float)ix, acc[1] -= (float)iy;
    pt[0] = o[0], pt[1] = o[1], pt[2] = o[0] + ix, pt[3] = o[1] + iy;
    down = 1;
}

static void zoom(u32 cam, float in)
{
    float fov = *(float *)GP(cam + SCOPE_FOV) - in;
    fov = fov < SCOPE_FOV_MIN ? SCOPE_FOV_MIN : fov > SCOPE_FOV_MAX ? SCOPE_FOV_MAX : fov;
    *(float *)GP(cam + SCOPE_FOV) = fov;
    u32 args[2] = {cam, fbits(fov)};
    rt_guest_call(rt_cpu(), rd32(rd32(cam) + SCOPE_SET_FOV), 2, args);
}

static void lock_target(u32 h)
{
    u32 zone = slot(h, S_ZONE);
    int x, y;
    if (!zone || !*(u8 *)GP(zone + ZONE_ON) || !record_point(UI_SCREEN_H / 2, UI_SCREEN_W / 2, &x, &y))
        return;
    *(s16 *)GP(zone + ZONE_POINT) = (s16)x;
    *(s16 *)GP(zone + ZONE_POINT + 2) = (s16)y;
    if (rt_trace)
        rt_log("[input] lock at the view's centre\n");
    u32 args[1] = {zone};
    rt_guest_call(rt_cpu(), ZONE_TAP, 1, args);
}

static void unlock_target(u32 player)
{
    u32 marker = rd32(LOCK_MARKER);
    if (!rd32(player + PL_TARGET) && !rd32(player + PL_AIM_TIMER))
        return;
    if (rt_trace)
        rt_log("[input] target dropped\n");
    if (marker) {
        u32 m[1] = {marker};
        rt_guest_call(rt_cpu(), rd32(rd32(marker) + 4), 1, m);
        *(u32 *)GP(LOCK_MARKER) = 0;
    }
    u32 args[1] = {player};
    rt_guest_call(rt_cpu(), rd32(rd32(player) + PL_UNLOCK), 1, args);
}

u32 recomp_lock_drag(void) { return (u32)lock_hold; }

static int control_mode(u32 ctl, u32 handler)
{
    if (!handler)
        return M_NONE;
    if (handler == rd32(ctl + CTL_CAR))
        return M_CAR;
    if (handler == rd32(ctl + CTL_JETPACK))
        return M_JETPACK;
    if (handler == rd32(ctl + CTL_SNIPER))
        return M_SNIPER;
    if (handler != rd32(ctl + CTL_FLY))
        return M_FOOT;
    u32 veh = rd32(handler + CTL_VEHICLE), info = veh ? rd32(veh + VEH_INFO) : 0;
    return info && rd32(info + VEH_TYPE) == VT_HELICOPTER ? M_HELI : M_PLANE;
}

static int on_bike(u32 handler, int mode)
{
    u32 veh = mode == M_CAR ? rd32(handler + CTL_VEHICLE) : 0, info = veh ? rd32(veh + VEH_INFO) : 0;
    return info && rd32(info + VEH_TYPE) == VT_BIKE;
}

static void station(u32 h, int step)
{
    u32 sm = deref2(SOUND_GLOBAL);
    if (!sm || !shown(slot(h, S_RADIO)))
        return;
    int n = (int)rd32(sm + SM_STATIONS), cur = (int)rd32(sm + SM_STATION);
    if (n < 1)
        return;
    u32 args[3] = {sm, (u32)((cur + step + n) % n), 1};
    if (rt_trace)
        rt_log("[input] station %d of %d\n", (int)args[1], n);
    rt_guest_call(rt_cpu(), SET_STATION, 3, args);
}

int recomp_hud_hidden(u32 el)
{
    if (!in_play || !options_get(SET_HIDE_TOUCH_HUD))
        return 0;
    u32 h = hud();
    for (const u16 *s = s_touch_only; *s; s++)
        if (slot(h, *s) == el)
            return 1;
    return 0;
}

static void glf_key(int key_index, int down)
{
    static u32 ev[0x20];
    u32 app = *(u32 *)GP(GLF_APP);
    if (!app)
        return;
    u64 t = rt_guest_call64(rt_cpu(), GLF_NOW, 0, NULL);
    memset(ev, 0, sizeof ev);
    ev[0] = down ? GLF_KEY_DOWN : GLF_KEY_UP;
    ev[1] = *(u32 *)GP(app + 0xc0u + GLF_DEVICES) + 0xcu;
    ev[2] = (u32)t, ev[3] = (u32)(t >> 32);
    ev[5] = (u32)key_index;
    u32 a[] = {app + 8u, GA(ev)};
    rt_guest_call(rt_cpu(), GLF_POST, 2, a);
}

static int top_state_is(u32 vt)
{
    u32 b = rd32(GS_STACK + GS_BEGIN), e = rd32(GS_STACK + GS_END);
    return e > b && rd32(rd32(e - 4)) == vt;
}

static int injured_screen(void) { return top_state_is(GS_FAILURE_VT); }

static void blocking_tip_ok(void)
{
    static u32 arg[3], stack, call[FN_CALL_WORDS];
    double ok = 1;
    arg[0] = AS_NUMBER;
    memcpy(&arg[1], &ok, sizeof ok);
    stack = GA(arg);
    call[FN_CALL_ENV] = GA(&stack);
    call[FN_CALL_FIRST_ARG] = 0;
    rt_call1(BLOCKING_TIP_CLOSE, GA(call));
    if (rt_trace)
        rt_log("[input] blocking tip closed by key\n");
}

static void tap_point(float x, float y)
{
    if (ntapq < MAX_TAPS_QUEUED)
        tapq[ntapq++] = (Tap){x, y, 0, 0};
}

static void run_taps(Uint64 now)
{
    if (!ntapq)
        return;
    Tap *t = &tapq[0];
    if (!t->began) {
        if (fingers[F_GESTURE].down)
            return;
        touch(F_GESTURE, UI_TOUCH_BEGAN, t->x0, t->y0);
        t->began = 1, t->start = now;
        return;
    }
    if (now - t->start < TAP_MS)
        return;
    lift(F_GESTURE);
    memmove(tapq, tapq + 1, sizeof tapq[0] * (size_t)--ntapq);
}

static void note_device(const SDL_Event *e)
{
    int pad = -1;
    if (e->type == SDL_EVENT_KEY_DOWN || e->type == SDL_EVENT_MOUSE_BUTTON_DOWN || e->type == SDL_EVENT_MOUSE_WHEEL)
        pad = 0;
    else if (e->type == SDL_EVENT_MOUSE_MOTION && fabsf(e->motion.xrel) + fabsf(e->motion.yrel) >= MOUSE_WAKE)
        pad = 0;
    else if (e->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN)
        pad = 1;
    else if (e->type == SDL_EVENT_GAMEPAD_AXIS_MOTION)
        pad = e->gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || e->gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER
                  ? (e->gaxis.value > AXIS_WAKE ? 1 : -1)
                  : (fabsf((float)e->gaxis.value) > AXIS_WAKE ? 1 : -1);
    if (pad < 0 || pad == controls_pad_prompts())
        return;
    controls_use_pad(pad);
    rt_log("[input] prompts follow the %s\n", pad ? "gamepad" : "keyboard and mouse");
}

void game_input_event(const SDL_Event *e)
{
    float lx, ly;
    note_device(e);
    if (update_ui_event(e))
        return;
    if (controls_capture_event(e))
        return;
    switch (e->type) {
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
        if (e->key.scancode < SDL_SCANCODE_COUNT)
            keys[e->key.scancode] = e->type == SDL_EVENT_KEY_DOWN;
        if (e->type == SDL_EVENT_KEY_DOWN && !e->key.repeat && !(e->key.mod & SDL_KMOD_ALT) &&
            ((u16)e->key.scancode == binds[A_M_FULL].key[0] || (u16)e->key.scancode == binds[A_M_FULL].key[1]))
            win_toggle_fullscreen();
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP: {
        int down = e->type == SDL_EVENT_MOUSE_BUTTON_DOWN;
        if (!captured && esc_free && down) {
            esc_free = 0;
            break;
        }
        if (captured) {
            if (e->button.button <= SDL_BUTTON_X2)
                mouse_btn[e->button.button] = (u8)down;
            break;
        }
        if (e->button.button != SDL_BUTTON_LEFT)
            break;
        if (down && win_to_landscape(e->button.x, e->button.y, &lx, &ly)) {
            mouse_down = 1;
            touch(F_MOUSE, UI_TOUCH_BEGAN, lx, ly);
        } else if (!down && mouse_down) {
            mouse_down = 0;
            win_to_landscape(e->button.x, e->button.y, &lx, &ly);
            touch(F_MOUSE, UI_TOUCH_ENDED, lx, ly);
        }
        break;
    }
    case SDL_EVENT_MOUSE_MOTION:
        if (captured) {
            look_dx += e->motion.xrel * MOUSE_TO_POINTS;
            look_dy += e->motion.yrel * MOUSE_TO_POINTS;
        } else if (mouse_down) {
            win_to_landscape(e->motion.x, e->motion.y, &lx, &ly);
            touch(F_MOUSE, UI_TOUCH_MOVED, lx, ly);
        }
        break;
    case SDL_EVENT_MOUSE_WHEEL:
        if (captured) {
            wheel_steps += e->wheel.y > 0 ? 1 : e->wheel.y < 0 ? -1 : 0;
            wheel_up += e->wheel.y > 0, wheel_down += e->wheel.y < 0;
        } else {
            controls_wheel(e->wheel.y < 0 ? 1 : e->wheel.y > 0 ? -1 : 0);
        }
        break;
    case SDL_EVENT_GAMEPAD_ADDED: {
        int i = 0;
        while (i < MAX_PADS && pads[i])
            i++;
        if (i == MAX_PADS)
            rt_log("[input] gamepad %u: %d pads open already\n", (unsigned)e->gdevice.which, MAX_PADS);
        else if ((pads[i] = SDL_OpenGamepad(e->gdevice.which)) == NULL)
            rt_log("[input] gamepad %u: %s\n", (unsigned)e->gdevice.which, SDL_GetError());
        else
            rt_log("[input] gamepad %u: %s\n", (unsigned)e->gdevice.which, SDL_GetGamepadName(pads[i]));
        if (!pad && i < MAX_PADS)
            pad = pads[i];
        break;
    }
    case SDL_EVENT_GAMEPAD_REMOVED:
        for (int i = 0; i < MAX_PADS; i++) {
            if (!pads[i] || SDL_GetGamepadID(pads[i]) != e->gdevice.which)
                continue;
            if (pad == pads[i])
                pad = NULL;
            SDL_CloseGamepad(pads[i]);
            pads[i] = NULL;
        }
        for (int i = 0; i < MAX_PADS && !pad; i++)
            pad = pads[i];
        break;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN: {
        SDL_Gamepad *g = SDL_GetGamepadFromID(e->gbutton.which);
        if (g && g != pad) {
            pad = g;
            rt_log("[input] gamepad %u drives\n", (unsigned)e->gbutton.which);
        }
        break;
    }
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
        focused = 1;
        break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        focused = 0;
        memset(keys, 0, sizeof keys);
        memset(mouse_btn, 0, sizeof mouse_btn);
        mouse_down = 0;
        controls_cancel_capture();
        for (int f = 0; f < NF; f++)
            if (f != F_SCRIPT && fingers[f].down)
                touch(f, UI_TOUCH_CANCELLED, fingers[f].x, fingers[f].y);
        ntapq = 0;
        break;
    }
}

static void trace_hud(u32 h)
{
    static u32 last[0x100 / 4 / 32 + 1];
    u32 cur[sizeof last / sizeof last[0]] = {0};
    float r[4];
    for (u32 s = 0x38; s < 0x100; s += 4)
        if (el_rect(slot(h, s), r))
            cur[s / 4 / 32] |= 1u << (s / 4 % 32);
    if (!memcmp(cur, last, sizeof cur))
        return;
    memcpy(last, cur, sizeof last);
    char line[1024];
    int n = snprintf(line, sizeof line, "[input] HUD shows");
    for (u32 s = 0x38; s < 0x100 && n < (int)sizeof line - 48; s += 4)
        if (el_rect(slot(h, s), r))
            n += snprintf(line + n, sizeof line - (size_t)n, " +%x(%.0f,%.0f)", s, (r[0] + r[2]) / 2,
                          (r[1] + r[3]) / 2);
    rt_log("%s\n", line);
}

enum { E_PLAY, E_ESC, E_CONFIRM, E_TIP_OK, E_TIP, E_FULL, E_SHOT, E_SCOPE_FIRE, E_FIRE_IN, E_SCOPE_LEAVE, E_GETUP,
       E_VEHICLE, E_COVER, E_CONTEXT, E_RELOAD, E_NITRO, E_CB, E_WNEXT, E_WPREV, E_INEXT, E_IPREV, E_USE, E_LOCK,
       E_AIM, E_SAVE, E_OBJECTIVE, E_RADIO_NEXT, E_RADIO_PREV, E_RADIO_OFF, E_MAP, E_MENU_A, EDGES };
static int was[EDGES];

static int pressed(int e, int down)
{
    int edge = down && !was[e];
    was[e] = down;
    return edge;
}

static void menu_pad(float dt, int a_now)
{
    float vx, vy;
    pad_stick(SDL_GAMEPAD_AXIS_LEFTX, SDL_GAMEPAD_AXIS_LEFTY, &vx, &vy);
    vx += (float)(pad_button(SDL_GAMEPAD_BUTTON_DPAD_RIGHT) - pad_button(SDL_GAMEPAD_BUTTON_DPAD_LEFT));
    vy += (float)(pad_button(SDL_GAMEPAD_BUTTON_DPAD_DOWN) - pad_button(SDL_GAMEPAD_BUTTON_DPAD_UP));
    float wx, wy, lx, ly;
    SDL_GetMouseState(&wx, &wy);
    if (vx != 0 || vy != 0) {
        wx += vx * PAD_CURSOR_SPEED * dt, wy += vy * PAD_CURSOR_SPEED * dt;
        SDL_WarpMouseInWindow(ui_window, wx, wy);
        if (fingers[F_MOUSE].down && win_to_landscape(wx, wy, &lx, &ly))
            touch(F_MOUSE, UI_TOUCH_MOVED, lx, ly);
    }
    if (a_now && !was[E_MENU_A] && !mouse_down && win_to_landscape(wx, wy, &lx, &ly))
        touch(F_MOUSE, UI_TOUCH_BEGAN, lx, ly);
    else if (!a_now && was[E_MENU_A] && !mouse_down && fingers[F_MOUSE].down)
        lift(F_MOUSE);
    was[E_MENU_A] = a_now;
}

void input_init(void)
{
    SDL_SetHint(SDL_HINT_JOYSTICK_DIRECTINPUT, "0");
    if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD))
        rt_log("[input] gamepads off: %s\n", SDL_GetError());
}

unsigned input_pad_buttons(void)
{
    return (pad_button(SDL_GAMEPAD_BUTTON_SOUTH) ? UPAD_A : 0u) | (pad_button(SDL_GAMEPAD_BUTTON_EAST) ? UPAD_B : 0u);
}

void input_begin(InputFrame *f)
{
    u32 h = hud();
    if (rt_trace)
        trace_hud(h);
    u32 app = deref2(APP_GLOBAL), ctl = app ? rd32(app + APP_CONTROLS) : 0, handler = ctl ? rd32(ctl) : 0;
    int mode = control_mode(ctl, handler);
    int pedals = shown(slot(h, S_GAS)) || shown(slot(h, S_GAS_ALT));
    int play = focused && (pedals || shown(slot(h, S_STICK)) ||
                           ((mode == M_HELI || mode == M_PLANE || mode == M_CAR) && first_shown(h, s_vehicle)) ||
                           mode == M_SNIPER);
    if (play != was[E_PLAY])
        esc_free = 0;
    was[E_PLAY] = play;
    in_play = play;

    trigger_held(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, &rt_held);
    trigger_held(SDL_GAMEPAD_AXIS_LEFT_TRIGGER, &lt_held);
    int capturing = controls_capturing();
    int esc = !capturing && (act(A_M_PAUSE) || (!play && pad_button(SDL_GAMEPAD_BUTTON_EAST)));
    int esc_was = was[E_ESC];
    if (pressed(E_ESC, esc)) {
        if (play) {
            glf_key(GLF_KEY_BACK, 1);
            esc_glf = 1;
            esc_free = 1;
        } else if (injured_screen()) {
            tap_point(UI_SCREEN_H / 2, UI_SCREEN_W / 2);
        } else {
            tap_point(MENU_BACK_X, MENU_BACK_Y);
        }
    } else if (!esc && esc_was && esc_glf) {
        glf_key(GLF_KEY_BACK, 0);
        esc_glf = 0;
    }
    int enter = keys[SDL_SCANCODE_RETURN] || keys[SDL_SCANCODE_KP_ENTER] || keys[SDL_SCANCODE_SPACE];
    int confirm = !capturing && !play && enter;
    if (pressed(E_CONFIRM, confirm) && (injured_screen() || text_title_waiting()))
        tap_point(UI_SCREEN_H / 2, UI_SCREEN_W / 2);
    int blocking = top_state_is(GS_BLOCKING_TIP_VT);
    int tip_ok = !capturing && (enter || pad_button(SDL_GAMEPAD_BUTTON_SOUTH));
    if (pressed(E_TIP_OK, blocking && tip_ok)) {
        blocking_tip_ok();
        tip_ok_eaten = 1;
    }
    if (!tip_ok)
        tip_ok_eaten = 0;
    if (play) {
        recomp_title_done();
        options_play_tick();
    }
    set_capture(play && !esc_free && !blocking);

    int active = play && !esc_free && !blocking && !tip_ok_eaten;
    int tip_in = act(A_M_TIP);
    *f = (InputFrame){h, handler, mode, pedals, play, capturing, active, tip_in, pressed(E_TIP, active && tip_in)};
}

void input_tick(const InputFrame *f, int tip_closed, float dt, Uint64 now)
{
    static Hold b_attack, b_sprint, b_vehicle, b_cover, b_context, b_cb, b_nitro, b_save, b_objective, b_throw;
    u32 h = f->h, handler = f->handler;
    int mode = f->mode, on_foot = mode == M_FOOT, walking = on_foot || mode == M_JETPACK;
    int pedals = f->pedals, play = f->play, capturing = f->capturing, active = f->active;
    if (tip_closed)
        tip_eaten = 1;
    if (!f->tip_in)
        tip_eaten = 0;
    if (pressed(E_FULL, pd(A_M_FULL)))
        win_toggle_fullscreen();
    if (pressed(E_SHOT, act(A_M_SHOT)))
        win_screenshot();
    options_tick();
    float rx, ry;
    pad_stick(SDL_GAMEPAD_AXIS_RIGHTX, SDL_GAMEPAD_AXIS_RIGHTY, &rx, &ry);
    float sens = *(float *)GP(IGT_HOLDER + OPT_SENSITIVITY);
    sens = sens >= SENS_MIN && sens <= SENS_MAX ? sens : 1.0f;
    float view_dx = (look_dx + rx * PAD_LOOK_SPEED * dt) * sens, view_dy = (look_dy + ry * PAD_LOOK_SPEED * dt) * sens;
    u32 scope = mode == M_SNIPER ? scope_cam() : 0;
    u32 player = deref2(PLAYER_GLOBAL);
    int bike = on_bike(handler, mode);
    if (active) {
        if (walking)
            move(dt, mode == M_JETPACK);
        else if (mode == M_HELI || mode == M_PLANE || (mode == M_CAR && pedals))
            drive(dt, mode, bike);
        if (!scope)
            look(h, view_dx, view_dy, on_foot, now);
    }
    if (scope)
        aim(scope, active ? view_dx : 0, active ? view_dy : 0);
    look_dx = look_dy = 0;
    lean(dt, player, active && bike && pedals);
    u32 veh = mode == M_HELI || mode == M_PLANE ? rd32(handler + CTL_VEHICLE) : 0;
    if (veh && (*(u8 *)GP(veh + VEH_FLAGS) & VEH_ACTIVE))
        tilt(dt, veh, active);

    int fallen = shown(slot(h, S_GETUP));
    int air = mode == M_HELI || mode == M_PLANE;
    int shoot_a = air ? A_A_SHOOT : mode == M_CAR ? (bike ? A_B_SHOOT : A_C_SHOOT)
                : mode == M_JETPACK ? A_J_SHOOT : A_F_SHOOT;
    int shoot = (fallen ? kb_without(shoot_a, A_F_GETUP) : kb(shoot_a)) || pd(shoot_a);
    hold(&b_attack, active && shoot, first_shown(h, s_attack), handler);
    int fire_in = act(A_F_SHOOT);
    int scope_fire = active && scope && fire_in && (was[E_SCOPE_FIRE] || !was[E_FIRE_IN]);
    if (scope_fire || was[E_SCOPE_FIRE])
        press_id(ID_ATTACK, scope_fire       ? (was[E_SCOPE_FIRE] ? PH_HELD : PH_PRESS)
                            : active && scope ? PH_RELEASE
                                              : PH_CANCEL);
    was[E_SCOPE_FIRE] = scope_fire, was[E_FIRE_IN] = fire_in;
    if (pressed(E_SCOPE_LEAVE, active && scope && act(A_F_SCOPE_EXIT)))
        press_id(ID_SCOPE_LEAVE, PH_RELEASE);
    if (active && scope) {
        int zoom_keys = act(A_F_ZIN) - act(A_F_ZOUT);
        float in = (float)wheel_steps * ZOOM_STEP + (float)zoom_keys * ZOOM_SPEED * dt;
        if (in != 0)
            zoom(scope, in);
    }
    if (pressed(E_GETUP, active && fallen && act(A_F_GETUP))) {
        press(slot(h, S_GETUP), PH_PRESS);
        press(slot(h, S_GETUP), PH_RELEASE);
    }
    int sprint = mode == M_JETPACK ? act(A_J_CLIMB) : act(A_F_SPRINT);
    hold(&b_sprint, active && walking && sprint, first_shown(h, s_sprint), handler);
    int vehicle_a = air ? A_A_EXIT : mode == M_CAR ? (bike ? A_B_EXIT : A_C_EXIT)
                  : mode == M_JETPACK ? A_J_EXIT : A_F_ENTER;
    if (pressed(E_VEHICLE, active && act(vehicle_a)))
        tap_start(&b_vehicle, now);
    hold(&b_vehicle, active && tapping(&b_vehicle, now), first_shown(h, s_vehicle), handler);
    if (pressed(E_COVER, active && on_foot && !fallen && act(A_F_COVER)))
        tap_start(&b_cover, now);
    hold(&b_cover, active && tapping(&b_cover, now), first_shown(h, s_cover), handler);
    if (pressed(E_CONTEXT, active && on_foot && !fallen && act(A_F_CONTEXT)))
        tap_start(&b_context, now);
    hold(&b_context, active && tapping(&b_context, now), first_shown(h, s_context), handler);
    if (pressed(E_RELOAD, active && on_foot && !fallen && act(A_F_RELOAD)) &&
        weapon_live(h))
        press_id(ID_RELOAD, PH_RELEASE);
    u32 throw_el = shown(slot(h, S_THROW)) ? slot(h, S_THROW) : 0;
    hold(&b_throw, active && (kb(A_F_THROW) || (walking && pd(A_F_THROW))), throw_el, handler);
    if (pressed(E_NITRO, active && mode == M_CAR && act(A_C_NITRO)))
        tap_start(&b_nitro, now);
    hold(&b_nitro, active && tapping(&b_nitro, now), first_shown(h, s_nitro), handler);
    if (pressed(E_CB, active && mode == M_CAR && act(A_C_CB)))
        tap_start(&b_cb, now);
    hold(&b_cb, active && tapping(&b_cb, now), first_shown(h, s_cb), handler);

    int switching = active && !scope;
    int wnext_a = air ? A_A_WNEXT : mode == M_CAR ? (bike ? A_B_WNEXT : A_C_WNEXT)
                : mode == M_JETPACK ? A_J_WNEXT : A_F_WNEXT;
    int wprev_a = air ? A_A_WPREV : mode == M_CAR ? (bike ? A_B_WPREV : A_C_WPREV)
                : mode == M_JETPACK ? A_J_WPREV : A_F_WPREV;
    int wnext = pressed(E_WNEXT, switching && act(wnext_a));
    int wprev = pressed(E_WPREV, switching && (act(wprev_a) || (walking && !throw_el && pd(A_F_THROW))));
    wheel_steps = wheel_up = wheel_down = 0;
    if ((wnext || wprev) && weapon_live(h))
        press_id(wnext ? ID_WEAPON_NEXT : ID_WEAPON_PREV, PH_RELEASE);
    int items = walking && shown(slot(h, S_ITEM));
    if (pressed(E_INEXT, active && items && act(A_F_INEXT)))
        press_id(ID_ITEM_NEXT, PH_RELEASE);
    if (pressed(E_IPREV, active && items && act(A_F_IPREV)))
        press_id(ID_ITEM_PREV, PH_RELEASE);
    if (pressed(E_USE, active && items && act(A_F_IUSE)))
        press_id(ID_USE_ITEM, PH_RELEASE);
    if (pressed(E_LOCK, active && on_foot && act(A_F_LOCK)))
        lock_target(h);
    int aim_in = active && player && (mode == M_CAR || air) && act(air ? A_A_AIM : bike ? A_B_AIM : A_C_AIM);
    if (pressed(E_AIM, aim_in)) {
        lock_hold = !rd32(player + PL_TARGET);
        if (!lock_hold)
            unlock_target(player);
    } else if (lock_hold && !aim_in) {
        lock_hold = 0;
        if (player && !rd32(player + PL_TARGET))
            unlock_target(player);
    }
    if (scope)
        was[E_USE] = was[E_LOCK] = 1;
    if (pressed(E_SAVE, active && act(A_M_SAVE)))
        tap_start(&b_save, now);
    hold(&b_save, active && tapping(&b_save, now), first_shown(h, s_minisave), handler);
    if (pressed(E_OBJECTIVE, active && act(A_M_OBJ)))
        tap_start(&b_objective, now);
    hold(&b_objective, active && tapping(&b_objective, now), first_shown(h, s_objective), handler);
    if (pressed(E_RADIO_NEXT, active && !walking && act(A_M_RNEXT)))
        station(h, 1);
    if (pressed(E_RADIO_PREV, active && !walking && act(A_M_RPREV)))
        station(h, -1);

    float r[4];
    if (pressed(E_RADIO_OFF, active && !walking && act(A_M_RTOGGLE)) && el_rect(slot(h, S_RADIO), r)) {
        memcpy(r, GP(slot(h, S_RADIO) + RADIO_POWER), 16);
        tap_point((r[0] + r[2]) / 2 / ui_scale, (r[1] + r[3]) / 2 / ui_scale);
    }

    if (pressed(E_MAP, active && act(A_M_MAP) && !tip_eaten) &&
        el_rect(slot(h, S_MINIMAP), r))
        tap_point((r[0] + r[2]) / 2 / ui_scale, (r[1] + r[3]) / 2 / ui_scale);
    if (!play && pad && !capturing)
        menu_pad(dt, pad_button(SDL_GAMEPAD_BUTTON_SOUTH));
    run_taps(now);
}
