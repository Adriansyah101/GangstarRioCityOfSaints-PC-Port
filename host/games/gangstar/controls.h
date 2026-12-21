#ifndef GANGSTAR_CONTROLS_H
#define GANGSTAR_CONTROLS_H

#include <SDL3/SDL.h>

#include "rt.h"

enum { CAT_FOOT, CAT_CAR, CAT_BIKE, CAT_AIR, CAT_JET, CAT_MENU, CAT_COUNT };

enum {
    A_F_FWD, A_F_BACK, A_F_LEFT, A_F_RIGHT, A_F_WALK, A_F_SPRINT, A_F_COVER, A_F_CONTEXT, A_F_GETUP, A_F_ENTER,
    A_F_LOOK, A_F_LOCK, A_F_SHOOT, A_F_THROW, A_F_RELOAD, A_F_WNEXT, A_F_WPREV, A_F_INEXT, A_F_IPREV, A_F_IUSE,
    A_F_ZIN, A_F_ZOUT, A_F_SCOPE_EXIT,
    A_C_GAS, A_C_BRAKE, A_C_LEFT, A_C_RIGHT, A_C_SHOOT, A_C_AIM, A_C_WNEXT, A_C_WPREV, A_C_NITRO, A_C_EXIT, A_C_CB,
    A_B_GAS, A_B_BRAKE, A_B_LEFT, A_B_RIGHT, A_B_LEAN, A_B_SHOOT, A_B_AIM, A_B_WNEXT, A_B_WPREV,
    A_B_EXIT,
    A_A_UP, A_A_DOWN, A_A_PFWD, A_A_PBACK, A_A_RLEFT, A_A_RRIGHT, A_A_YLEFT, A_A_YRIGHT, A_A_SHOOT, A_A_AIM,
    A_A_WNEXT, A_A_WPREV, A_A_EXIT,
    A_J_FWD, A_J_BACK, A_J_LEFT, A_J_RIGHT, A_J_CLIMB, A_J_SHOOT, A_J_WNEXT, A_J_WPREV, A_J_EXIT,
    A_M_RNEXT, A_M_RPREV, A_M_RTOGGLE, A_M_PAUSE, A_M_MAP, A_M_SAVE, A_M_OBJ, A_M_TIP, A_M_FULL, A_M_SHOT,
    A_M_POINTER, A_M_CLICK,
    A_COUNT
};

#define KM_MOUSE 0x200u
#define KM_WHEEL_UP 0x210u
#define KM_WHEEL_DOWN 0x211u
#define PB_LT 0x40u
#define PB_RT 0x41u

#define CTL_ROWS 14
#define CTL_DEVICES 2

enum { CTL_DEV, CTL_STATUS = CTL_DEV + CTL_DEVICES, CTL_PREV, CTL_NEXT, CTL_PAGE, CTL_TAB,
       CTL_LABEL = CTL_TAB + CAT_COUNT, CTL_KEY = CTL_LABEL + CTL_ROWS, CTL_RESET = CTL_KEY + CTL_ROWS, CTL_SENS,
       CTL_COUNT };
enum { CTL_OP_VERSION, CTL_OP_TEXT, CTL_OP_ALPHA, CTL_OP_CLICK, CTL_OP_VISIBLE, CTL_OP_COLOR };

typedef struct { u16 key[2], pad[2]; } Bind;

extern Bind binds[A_COUNT];

void controls_init(void);
int controls_capturing(void);
int controls_capture_event(const SDL_Event *e);
void controls_cancel_capture(void);
void controls_wheel(int steps);
void controls_text_color(u32 rgb);
u32 controls_box_text(void);
void controls_use_pad(int on);
int controls_pad_prompts(void);
void controls_prompt(const int *acts, int n, char *out, size_t len);

void pc_native_register(const char *name, RtBridge fn);
u32 pc_string_value(const char *s);
void pc_ret_string(CPU *c, u32 result, const char *s);
void pc_ret_number(CPU *c, u32 result, double v);
double pc_arg_number(u32 fn, int i);

#endif
