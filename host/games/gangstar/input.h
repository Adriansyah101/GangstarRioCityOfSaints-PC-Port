#ifndef GANGSTAR_INPUT_H
#define GANGSTAR_INPUT_H

#include <SDL3/SDL.h>

#include "rt.h"

typedef struct {
    u32 h, handler;
    int mode, pedals, play, capturing, active, tip_in, tip_press;
} InputFrame;

void input_init(void);
int input_pad_dir(void);
unsigned input_pad_buttons(void);
void input_begin(InputFrame *f);
void input_tick(const InputFrame *f, int tip_closed, float dt, Uint64 now);

#endif
