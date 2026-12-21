#include "controls.h"
#include "crash.h"
#include "cursor.h"
#include "eagl.h"
#include "game_hooks.h"
#include "input.h"
#include "ns.h"
#include "options.h"
#include "rt.h"
#include "script.h"
#include "tips.h"
#include "update.h"

#define SOUND_GLOBAL (0x618038u + RT_SLIDE)
#define SM_MUSIC_VOLUME 0x138u

static void music_sync(void)
{
    u32 p = rd32(SOUND_GLOBAL), sm = p ? rd32(p) : 0;
    if (sm)
        music_set_volume(*(float *)GP(sm + SM_MUSIC_VOLUME));
}

void game_frame_tick(void)
{
    static int init;
    static Uint64 last;
    Uint64 now = SDL_GetTicks();
    if (!init) {
        init = 1;
        input_init();
        controls_init();
        options_init();
        update_start();
        rt_log("[input] touch controls %s during play\n", options_get(SET_HIDE_TOUCH_HUD) ? "hidden" : "shown");
    }
    rt_test_frame(eagl_frames());
    float dt = last ? (float)(now - last) / 1000.0f : 0;
    last = now;
    cursor_tick();
    script_tick(now);
    if (update_ui_tick(input_pad_dir(), input_pad_buttons()))
        return;
    music_sync();
    InputFrame f;
    input_begin(&f);
    input_tick(&f, tips_tick(dt, f.play, f.tip_press), dt, now);
}
