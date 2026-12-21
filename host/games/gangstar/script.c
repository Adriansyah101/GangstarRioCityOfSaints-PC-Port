#include <stdio.h>
#include <string.h>

#include "game_hooks.h"
#include "rt.h"
#include "script.h"
#include "ui.h"

#define MAX_TAPS 64
static struct { double t; float x, y; } taps[MAX_TAPS];
static int ntaps, next_tap, tap_held;

void game_input_script(const char *spec)
{
    for (const char *p = spec; *p && ntaps < MAX_TAPS;) {
        double t;
        float x, y;
        int n = 0;
        if (sscanf(p, "%lf:%f,%f%n", &t, &x, &y, &n) != 3) {
            rt_log("[input] --taps: cannot read \"%s\"\n", p);
            return;
        }
        taps[ntaps].t = t, taps[ntaps].x = x, taps[ntaps++].y = y;
        p += n;
        while (*p == ';' || *p == ' ')
            p++;
    }
    rt_log("[input] %d scripted taps\n", ntaps);
}

#define MAX_KEYS 64
static struct { double t, dur; SDL_Scancode sc; int button, held, pad_button; float dx, dy, wheel; } kscript[MAX_KEYS];
static int nkeys;

void game_input_keys(const char *spec)
{
    for (const char *p = spec; *p && nkeys < MAX_KEYS;) {
        char name[64];
        double t, dur;
        int n = 0;
        if (sscanf(p, "%lf:%63[^:]:%lf%n", &t, name, &dur, &n) != 3) {
            rt_log("[input] --keys: cannot read \"%s\"\n", p);
            return;
        }
        kscript[nkeys].t = t, kscript[nkeys].dur = dur;
        if (!strcmp(name, "mouse1"))
            kscript[nkeys].button = SDL_BUTTON_LEFT;
        else if (!strcmp(name, "mouse3"))
            kscript[nkeys].button = SDL_BUTTON_RIGHT;
        else if (!strncmp(name, "pad.", 4))
            kscript[nkeys].pad_button = SDL_GetGamepadButtonFromString(name + 4) + 1;
        if (!kscript[nkeys].button && !kscript[nkeys].pad_button &&
            sscanf(name, "look=%f,%f", &kscript[nkeys].dx, &kscript[nkeys].dy) != 2 &&
            sscanf(name, "wheel=%f", &kscript[nkeys].wheel) != 1 &&
            (kscript[nkeys].sc = SDL_GetScancodeFromName(name)) == SDL_SCANCODE_UNKNOWN) {
            rt_log("[input] --keys: no key \"%s\"\n", name);
            return;
        }
        nkeys++;
        p += n;
        while (*p == ';' || *p == ' ')
            p++;
    }
    rt_log("[input] %d scripted keys\n", nkeys);
}

static void push_key(int k, int down)
{
    SDL_Event e;
    SDL_zero(e);
    e.common.timestamp = SDL_GetTicksNS();
    if (kscript[k].pad_button) {
        e.type = down ? SDL_EVENT_GAMEPAD_BUTTON_DOWN : SDL_EVENT_GAMEPAD_BUTTON_UP;
        e.gbutton.button = (Uint8)(kscript[k].pad_button - 1);
        e.gbutton.down = down;
    } else if (kscript[k].button) {
        e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
        e.button.button = (Uint8)kscript[k].button;
        e.button.down = down;
    } else if (kscript[k].sc) {
        e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
        e.key.scancode = kscript[k].sc;
        e.key.key = SDL_GetKeyFromScancode(kscript[k].sc, SDL_KMOD_NONE, false);
        e.key.down = down;
    } else if (kscript[k].wheel) {
        if (!down)
            return;
        e.type = SDL_EVENT_MOUSE_WHEEL;
        e.wheel.y = kscript[k].wheel;
    } else {
        if (!down)
            return;
        e.type = SDL_EVENT_MOUSE_MOTION;
        e.motion.xrel = kscript[k].dx, e.motion.yrel = kscript[k].dy;
    }
    SDL_PushEvent(&e);
}

void script_tick(Uint64 now)
{
    static Uint64 t0;
    if (!t0)
        t0 = now;
    double t = (double)(now - t0) / 1000.0;
    for (int k = 0; k < nkeys; k++) {
        if (kscript[k].held == 2 || t < kscript[k].t)
            continue;
        int on = !kscript[k].held || t < kscript[k].t + kscript[k].dur;
        if (on && (!kscript[k].held || (!kscript[k].sc && !kscript[k].button))) {
            if (!kscript[k].held)
                rt_log("[input] key %d (%s) at %.1f s for %.1f s\n", k,
                       kscript[k].button ? "mouse" : kscript[k].sc ? SDL_GetScancodeName(kscript[k].sc)
                                                 : kscript[k].wheel ? "wheel" : "look", t,
                       kscript[k].dur);
            push_key(k, 1);
            kscript[k].held = 1;
        } else if (!on) {
            if (kscript[k].held)
                push_key(k, 0);
            kscript[k].held = 2;
        }
    }
    if (next_tap >= ntaps)
        return;
    if (!tap_held && t >= taps[next_tap].t) {
        rt_log("[input] tap %d at (%.0f, %.0f), %.1f s\n", next_tap, taps[next_tap].x, taps[next_tap].y, t);
        ui_touch_event(SCRIPT_FINGER, UI_TOUCH_BEGAN, taps[next_tap].x, taps[next_tap].y);
        tap_held = 1;
    } else if (tap_held && t >= taps[next_tap].t + 0.1) {
        ui_touch_event(SCRIPT_FINGER, UI_TOUCH_ENDED, taps[next_tap].x, taps[next_tap].y);
        tap_held = 0;
        next_tap++;
    }
}
