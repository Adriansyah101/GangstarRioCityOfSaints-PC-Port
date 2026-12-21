#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "compat.h"

#include "controls.h"
#include "ns.h"

#define THUMB(a) ((a) + RT_SLIDE + 1u)
#define NATIVE_REGISTER THUMB(0x56a44u)
#define AS_ASSIGN THUMB(0x7d698u)
#define FN_RESULT 0x0u
#define FN_ENV 0xcu
#define FN_FIRST_ARG 0x14u
#define AS_VALUE_SIZE 12u
#define AS_BOOL 1u
#define AS_NUMBER 2u
#define AS_STRING 3u
#define STR_HEAP 0xffu
#define STR_SIZE 0x14u
#define STR_HASH_UNSET 0x00ffffffu
#define TAB_ON 100.0
#define TAB_OFF 35.0
#define FIXED_ALPHA 65.0
#define TEXT_ACTIVE 0xffffffu
#define TRIGGER_BIND 16000
#define PAGE_SEEN_MS 250
#define NOTE_MS 1750

enum { FIX_NONE, FIX_MOUSE, FIX_LSTICK, FIX_RSTICK, FIX_HALF, FIX_LEAN, FIX_UP, FIX_DOWN, FIX_SIDE, FIX_MOUSE_L,
       FIX_POINTER, FIX_A };
static const char *const fix_text[] = {"",           "MOUSE",          "LEFT STICK", "RIGHT STICK",
                                       "STICK HALF WAY", "STICK BACK / FWD", "STICK FORWARD", "STICK BACK",
                                       "STICK SIDEWAYS", "MOUSE L",        "STICK, D-PAD", "A"};

typedef struct {
    u8 cat;
    const char *id, *label;
    u16 key[2], pad[2];
    u8 kfix, pfix, pair;
} Def;

#define P(b) ((u16)(SDL_GAMEPAD_BUTTON_##b + 1))
#define K(s) ((u16)SDL_SCANCODE_##s)
#define M(b) ((u16)(KM_MOUSE + SDL_BUTTON_##b))

static const Def defs[A_COUNT] = {
    [A_F_FWD] = {CAT_FOOT, "forward", "MOVE FORWARD", {K(W), K(UP)}, {0}, 0, FIX_LSTICK, 0},
    [A_F_BACK] = {CAT_FOOT, "backward", "MOVE BACKWARD", {K(S), K(DOWN)}, {0}, 0, FIX_LSTICK, 0},
    [A_F_LEFT] = {CAT_FOOT, "left", "MOVE LEFT", {K(A), K(LEFT)}, {0}, 0, FIX_LSTICK, 0},
    [A_F_RIGHT] = {CAT_FOOT, "right", "MOVE RIGHT", {K(D), K(RIGHT)}, {0}, 0, FIX_LSTICK, 0},
    [A_F_WALK] = {CAT_FOOT, "walk", "WALK (HOLD)", {K(LALT)}, {0}, 0, FIX_HALF, 0},
    [A_F_SPRINT] = {CAT_FOOT, "sprint", "SPRINT, VAULT, CLIMB", {K(LSHIFT), K(RSHIFT)}, {P(SOUTH)}, 0, 0, 0},
    [A_F_COVER] = {CAT_FOOT, "cover", "COVER", {K(LCTRL), K(RCTRL)}, {P(RIGHT_SHOULDER)}, 0, 0, 0},
    [A_F_CONTEXT] = {CAT_FOOT, "context", "SHOPS, DOORS", {K(E)}, {0}, 0, 0, 0},
    [A_F_GETUP] = {CAT_FOOT, "getup", "GET UP", {K(SPACE)}, {P(WEST)}, 0, 0, 0},
    [A_F_ENTER] = {CAT_FOOT, "enter", "ENTER VEHICLE", {K(F), K(RETURN)}, {P(NORTH)}, 0, 0, 0},
    [A_F_LOOK] = {CAT_FOOT, "look", "CAMERA", {0}, {0}, FIX_MOUSE, FIX_RSTICK, 0},
    [A_F_LOCK] = {CAT_FOOT, "lock", "LOCK TARGET", {M(RIGHT)}, {PB_LT}, 0, 0, 0},
    [A_F_SHOOT] = {CAT_FOOT, "shoot", "SHOOT, PUNCH", {M(LEFT), K(SPACE)}, {PB_RT}, 0, 0, 0},
    [A_F_THROW] = {CAT_FOOT, "throw", "THROW", {K(T)}, {P(LEFT_SHOULDER)}, 0, 0, 0},
    [A_F_RELOAD] = {CAT_FOOT, "reload", "RELOAD", {K(R)}, {P(WEST)}, 0, 0, 0},
    [A_F_WNEXT] = {CAT_FOOT, "weapon_next", "NEXT WEAPON", {KM_WHEEL_UP}, {P(DPAD_RIGHT)}, 0, 0, 0},
    [A_F_WPREV] = {CAT_FOOT, "weapon_prev", "PREVIOUS WEAPON", {KM_WHEEL_DOWN}, {P(DPAD_LEFT)}, 0, 0, 0},
    [A_F_INEXT] = {CAT_FOOT, "item_next", "NEXT ITEM", {K(X)}, {P(DPAD_DOWN)}, 0, 0, 0},
    [A_F_IPREV] = {CAT_FOOT, "item_prev", "PREVIOUS ITEM", {K(Z)}, {P(DPAD_UP)}, 0, 0, 0},
    [A_F_IUSE] = {CAT_FOOT, "item_use", "USE ITEM", {K(G)}, {P(EAST)}, 0, 0, 0},
    [A_F_ZIN] = {CAT_FOOT, "zoom_in", "SNIPER ZOOM IN", {K(EQUALS)}, {P(RIGHT_SHOULDER)}, 0, 0, 0},
    [A_F_ZOUT] = {CAT_FOOT, "zoom_out", "SNIPER ZOOM OUT", {K(MINUS)}, {P(LEFT_SHOULDER)}, 0, 0, 0},
    [A_F_SCOPE_EXIT] = {CAT_FOOT, "scope_exit", "LEAVE SNIPER SCOPE", {M(RIGHT)}, {P(EAST)}, 0, 0, 0},
    [A_C_GAS] = {CAT_CAR, "gas", "GAS", {K(W), K(UP)}, {PB_RT}, 0, 0, 0},
    [A_C_BRAKE] = {CAT_CAR, "brake", "BRAKE, REVERSE", {K(S), K(DOWN)}, {PB_LT}, 0, 0, 0},
    [A_C_LEFT] = {CAT_CAR, "left", "STEER LEFT", {K(A), K(LEFT)}, {0}, 0, FIX_LSTICK, 0},
    [A_C_RIGHT] = {CAT_CAR, "right", "STEER RIGHT", {K(D), K(RIGHT)}, {0}, 0, FIX_LSTICK, 0},
    [A_C_SHOOT] = {CAT_CAR, "shoot", "VEHICLE SHOOT", {M(LEFT), K(SPACE)}, {P(RIGHT_SHOULDER)}, 0, 0, 0},
    [A_C_AIM] = {CAT_CAR, "target", "DRIVE-BY TARGET", {M(RIGHT)}, {P(LEFT_SHOULDER)}, 0, 0, 0},
    [A_C_WNEXT] = {CAT_CAR, "weapon_next", "NEXT WEAPON", {KM_WHEEL_UP}, {P(EAST)}, 0, 0, 0},
    [A_C_WPREV] = {CAT_CAR, "weapon_prev", "PREVIOUS WEAPON", {KM_WHEEL_DOWN}, {P(WEST)}, 0, 0, 0},
    [A_C_NITRO] = {CAT_CAR, "nitro", "NITRO", {K(LSHIFT), K(RSHIFT)}, {P(SOUTH)}, 0, 0, 0},
    [A_C_EXIT] = {CAT_CAR, "exit", "EXIT VEHICLE", {K(F), K(RETURN)}, {P(NORTH)}, 0, 0, 0},
    [A_C_CB] = {CAT_CAR, "side_missions", "SIDE MISSIONS (CB)", {K(E)}, {P(DPAD_UP)}, 0, 0, 0},
    [A_B_GAS] = {CAT_BIKE, "gas", "GAS", {K(W)}, {PB_RT}, 0, 0, 0},
    [A_B_BRAKE] = {CAT_BIKE, "brake", "BRAKE, REVERSE", {K(S)}, {PB_LT}, 0, 0, 0},
    [A_B_LEFT] = {CAT_BIKE, "left", "STEER LEFT", {K(A), K(LEFT)}, {0}, 0, FIX_LSTICK, 0},
    [A_B_RIGHT] = {CAT_BIKE, "right", "STEER RIGHT", {K(D), K(RIGHT)}, {0}, 0, FIX_LSTICK, 0},
    [A_B_LEAN] = {CAT_BIKE, "wheelie_stoppie", "WHEELIE / STOPPIE", {K(DOWN), K(UP)}, {0}, 0, FIX_LEAN, 1},
    [A_B_SHOOT] = {CAT_BIKE, "shoot", "VEHICLE SHOOT", {M(LEFT), K(SPACE)}, {P(RIGHT_SHOULDER)}, 0, 0, 0},
    [A_B_AIM] = {CAT_BIKE, "target", "DRIVE-BY TARGET", {M(RIGHT)}, {P(LEFT_SHOULDER)}, 0, 0, 0},
    [A_B_WNEXT] = {CAT_BIKE, "weapon_next", "NEXT WEAPON", {KM_WHEEL_UP}, {P(EAST)}, 0, 0, 0},
    [A_B_WPREV] = {CAT_BIKE, "weapon_prev", "PREVIOUS WEAPON", {KM_WHEEL_DOWN}, {P(WEST)}, 0, 0, 0},
    [A_B_EXIT] = {CAT_BIKE, "exit", "EXIT BIKE", {K(F), K(RETURN)}, {P(NORTH)}, 0, 0, 0},
    [A_A_UP] = {CAT_AIR, "climb", "CLIMB, THROTTLE", {K(W)}, {PB_RT}, 0, 0, 0},
    [A_A_DOWN] = {CAT_AIR, "descend", "DESCEND, BRAKE", {K(S)}, {PB_LT}, 0, 0, 0},
    [A_A_PFWD] = {CAT_AIR, "pitch_forward", "PITCH FORWARD, NOSE DOWN", {K(UP)}, {0}, 0, FIX_UP, 0},
    [A_A_PBACK] = {CAT_AIR, "pitch_back", "PITCH BACK, NOSE UP", {K(DOWN)}, {0}, 0, FIX_DOWN, 0},
    [A_A_RLEFT] = {CAT_AIR, "roll_left", "ROLL LEFT", {K(A)}, {0}, 0, FIX_SIDE, 0},
    [A_A_RRIGHT] = {CAT_AIR, "roll_right", "ROLL RIGHT", {K(D)}, {0}, 0, FIX_SIDE, 0},
    [A_A_YLEFT] = {CAT_AIR, "yaw_left", "TURN LEFT", {K(LEFT)}, {P(LEFT_SHOULDER)}, 0, 0, 0},
    [A_A_YRIGHT] = {CAT_AIR, "yaw_right", "TURN RIGHT", {K(RIGHT)}, {P(RIGHT_SHOULDER)}, 0, 0, 0},
    [A_A_SHOOT] = {CAT_AIR, "shoot", "AIRCRAFT SHOOT", {M(LEFT), K(SPACE)}, {P(SOUTH)}, 0, 0, 0},
    [A_A_AIM] = {CAT_AIR, "target", "AIRCRAFT TARGET", {M(RIGHT)}, {P(DPAD_UP)}, 0, 0, 0},
    [A_A_WNEXT] = {CAT_AIR, "weapon_next", "NEXT WEAPON", {KM_WHEEL_UP}, {P(EAST)}, 0, 0, 0},
    [A_A_WPREV] = {CAT_AIR, "weapon_prev", "PREVIOUS WEAPON", {KM_WHEEL_DOWN}, {P(WEST)}, 0, 0, 0},
    [A_A_EXIT] = {CAT_AIR, "exit", "EXIT AIRCRAFT", {K(F), K(RETURN)}, {P(NORTH)}, 0, 0, 0},
    [A_J_FWD] = {CAT_JET, "forward", "MOVE FORWARD", {K(W)}, {0}, 0, FIX_LSTICK, 0},
    [A_J_BACK] = {CAT_JET, "backward", "MOVE BACKWARD", {K(S)}, {0}, 0, FIX_LSTICK, 0},
    [A_J_LEFT] = {CAT_JET, "left", "MOVE LEFT", {K(A)}, {0}, 0, FIX_LSTICK, 0},
    [A_J_RIGHT] = {CAT_JET, "right", "MOVE RIGHT", {K(D)}, {0}, 0, FIX_LSTICK, 0},
    [A_J_CLIMB] = {CAT_JET, "climb", "JETPACK CLIMB", {K(UP), K(LSHIFT)}, {PB_RT, P(SOUTH)}, 0, 0, 0},
    [A_J_SHOOT] = {CAT_JET, "shoot", "JETPACK SHOOT", {M(LEFT), K(SPACE)}, {P(RIGHT_SHOULDER)}, 0, 0, 0},
    [A_J_WNEXT] = {CAT_JET, "weapon_next", "NEXT WEAPON", {KM_WHEEL_UP}, {P(DPAD_RIGHT)}, 0, 0, 0},
    [A_J_WPREV] = {CAT_JET, "weapon_prev", "PREVIOUS WEAPON", {KM_WHEEL_DOWN}, {P(DPAD_LEFT)}, 0, 0, 0},
    [A_J_EXIT] = {CAT_JET, "exit", "EXIT JETPACK", {K(F), K(RETURN)}, {P(NORTH)}, 0, 0, 0},
    [A_M_RNEXT] = {CAT_MENU, "radio_next", "NEXT RADIO STATION", {K(Q)}, {P(DPAD_RIGHT)}, 0, 0, 0},
    [A_M_RPREV] = {CAT_MENU, "radio_prev", "PREVIOUS STATION", {K(Z)}, {P(DPAD_LEFT)}, 0, 0, 0},
    [A_M_RTOGGLE] = {CAT_MENU, "radio_power", "RADIO ON, OFF", {K(X)}, {P(DPAD_DOWN)}, 0, 0, 0},
    [A_M_PAUSE] = {CAT_MENU, "pause", "PAUSE, BACK", {K(ESCAPE)}, {P(START)}, 0, 0, 0},
    [A_M_MAP] = {CAT_MENU, "map", "OPEN MAP", {K(M), K(TAB)}, {P(BACK)}, 0, 0, 0},
    [A_M_SAVE] = {CAT_MENU, "quick_save", "QUICK-SAVE", {K(F5)}, {P(RIGHT_STICK)}, 0, 0, 0},
    [A_M_OBJ] = {CAT_MENU, "objective", "REPEAT OBJECTIVE", {K(O)}, {P(LEFT_STICK)}, 0, 0, 0},
    [A_M_TIP] = {CAT_MENU, "close_tip", "CLOSE TIP BOX", {K(BACKSPACE)}, {P(BACK)}, 0, 0, 0},
    [A_M_FULL] = {CAT_MENU, "fullscreen", "TOGGLE FULL SCREEN", {K(F11)}, {0}, 0, 0, 0},
    [A_M_SHOT] = {CAT_MENU, "screenshot", "SCREENSHOT", {K(F12)}, {0}, 0, 0, 0},
    [A_M_POINTER] = {CAT_MENU, "menu_pointer", "MENU POINTER", {0}, {0}, FIX_MOUSE, FIX_POINTER, 0},
    [A_M_CLICK] = {CAT_MENU, "menu_click", "MENU CLICK", {0}, {0}, FIX_MOUSE_L, FIX_A, 0},
};

static const char *const cat_id[CAT_COUNT] = {"foot", "car", "bike", "aircraft", "jetpack", "menus"};
static const char *const cat_name[CAT_COUNT] = {"ON FOOT", "CAR, BOAT", "BIKE", "AIRCRAFT", "JETPACK", "RADIO, MENUS"};
static const char *const dev_name[CTL_DEVICES] = {"KEYBOARD, MOUSE", "GAMEPAD"};

Bind binds[A_COUNT];
static int dev, cat, page, capture = -1, capture_slot, version = 1, pad_prompts;
static u32 text_color = TEXT_ACTIVE;
static Uint64 page_seen, note_until;
static const char *note = "";

static void say(const char *s)
{
    note = s;
    note_until = SDL_GetTicks() + NOTE_MS;
}

static int is_fixed(int a, int pad) { return pad ? defs[a].pfix != FIX_NONE : defs[a].kfix != FIX_NONE; }

static int row_action(int row)
{
    int n = 0;
    for (int a = 0; a < A_COUNT; a++)
        if (defs[a].cat == cat && n++ == page * CTL_ROWS + row)
            return a;
    return -1;
}

static int cat_rows(void)
{
    int n = 0;
    for (int a = 0; a < A_COUNT; a++)
        n += defs[a].cat == cat;
    return n;
}

static int pages(void) { return (cat_rows() + CTL_ROWS - 1) / CTL_ROWS; }

static const char *const mouse_name[] = {"", "Mouse Left", "Mouse Middle", "Mouse Right", "Mouse 4", "Mouse 5"};
static const char *const pad_display[] = {"A",  "B",     "X",      "Y",      "BACK",       "GUIDE",       "START",
                                          "L3", "R3",    "LB",     "RB",     "D-PAD UP",   "D-PAD DOWN",  "D-PAD LEFT",
                                          "D-PAD RIGHT"};

static const char *key_ini_name(u16 k)
{
    if (k == KM_WHEEL_UP)
        return "Wheel Up";
    if (k == KM_WHEEL_DOWN)
        return "Wheel Down";
    if (k > KM_MOUSE && k <= KM_MOUSE + SDL_BUTTON_X2)
        return mouse_name[k - KM_MOUSE];
    const char *s = k && k < SDL_SCANCODE_COUNT ? SDL_GetScancodeName((SDL_Scancode)k) : "";
    return s && *s ? s : "-";
}

static const char *pad_ini_name(u16 p)
{
    if (p == PB_LT)
        return SDL_GetGamepadStringForAxis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER);
    if (p == PB_RT)
        return SDL_GetGamepadStringForAxis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER);
    const char *s = p && p <= SDL_GAMEPAD_BUTTON_COUNT ? SDL_GetGamepadStringForButton((SDL_GamepadButton)(p - 1)) : NULL;
    return s && *s ? s : "-";
}

static u16 key_from_name(const char *s)
{
    if (!_stricmp(s, "Wheel Up"))
        return KM_WHEEL_UP;
    if (!_stricmp(s, "Wheel Down"))
        return KM_WHEEL_DOWN;
    for (u16 b = SDL_BUTTON_LEFT; b <= SDL_BUTTON_X2; b++)
        if (!_stricmp(s, mouse_name[b]))
            return (u16)(KM_MOUSE + b);
    SDL_Scancode sc = SDL_GetScancodeFromName(s);
    return sc == SDL_SCANCODE_UNKNOWN ? 0 : (u16)sc;
}

static u16 pad_from_name(const char *s)
{
    SDL_GamepadAxis ax = SDL_GetGamepadAxisFromString(s);
    if (ax == SDL_GAMEPAD_AXIS_LEFT_TRIGGER)
        return PB_LT;
    if (ax == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)
        return PB_RT;
    SDL_GamepadButton b = SDL_GetGamepadButtonFromString(s);
    return b == SDL_GAMEPAD_BUTTON_INVALID ? 0 : (u16)(b + 1);
}

static void upper(char *s)
{
    static const char *const shorter[][2] = {{"LEFT SHIFT", "L SHIFT"}, {"RIGHT SHIFT", "R SHIFT"},
                                             {"LEFT CTRL", "L CTRL"},   {"RIGHT CTRL", "R CTRL"},
                                             {"LEFT ALT", "L ALT"},     {"RIGHT ALT", "R ALT"},
                                             {"LEFT GUI", "L WIN"},     {"RIGHT GUI", "R WIN"},
                                             {"MOUSE LEFT", "MOUSE L"}, {"MOUSE RIGHT", "MOUSE R"},
                                             {"MOUSE MIDDLE", "MOUSE M"}, {"RETURN", "ENTER"}};
    for (char *c = s; *c; c++)
        *c = (char)toupper((unsigned char)*c);
    for (size_t i = 0; i < sizeof shorter / sizeof *shorter; i++)
        if (!strcmp(s, shorter[i][0])) {
            strcpy(s, shorter[i][1]);
            return;
        }
}

static void slot_text(int pad, u16 v, char *out, size_t n)
{
    if (pad)
        snprintf(out, n, "%s", v == PB_LT ? "LT" : v == PB_RT ? "RT" : v && v <= 15 ? pad_display[v - 1] : pad_ini_name(v));
    else
        snprintf(out, n, "%s", key_ini_name(v));
    upper(out);
}

static void bind_text(int a, int pad, char *out, size_t n)
{
    if (is_fixed(a, pad)) {
        snprintf(out, n, "%s", fix_text[pad ? defs[a].pfix : defs[a].kfix]);
        return;
    }
    const u16 *v = pad ? binds[a].pad : binds[a].key;
    char one[32], two[32];
    if (defs[a].pair && !pad) {
        slot_text(0, v[0], one, sizeof one);
        slot_text(0, v[1], two, sizeof two);
        snprintf(out, n, "%s / %s", one, two);
        return;
    }
    if (!v[0] && !v[1]) {
        snprintf(out, n, "-");
        return;
    }
    slot_text(pad, v[0] ? v[0] : v[1], one, sizeof one);
    if (v[0] && v[1]) {
        slot_text(pad, v[1], two, sizeof two);
        snprintf(out, n, "%s, %s", one, two);
    } else {
        snprintf(out, n, "%s", one);
    }
}

static void first_slot(int a, int pad, char *out, size_t n)
{
    const u16 *v = pad ? binds[a].pad : binds[a].key;
    out[0] = 0;
    if (v[0] || v[1])
        slot_text(pad, v[0] ? v[0] : v[1], out, n);
}

static void join_slots(const int *acts, int n, int pad, int pair, char *out, size_t len)
{
    size_t at = 0;
    out[0] = 0;
    for (int i = 0; i < n; i++) {
        char one[32];
        const u16 *v = pad ? binds[acts[i]].pad : binds[acts[i]].key;
        for (int k = 0; k < (pair ? 2 : 1); k++) {
            if (pair)
                slot_text(pad, v[k], one, sizeof one);
            else
                first_slot(acts[i], pad, one, sizeof one);
            if (!one[0] || !strcmp(one, "-"))
                continue;
            int w = snprintf(out + at, len - at, "%s%s", at ? ", " : "", one);
            if (w < 0 || (size_t)w >= len - at)
                return;
            at += (size_t)w;
        }
    }
}

void controls_use_pad(int on) { pad_prompts = on != 0; }

int controls_pad_prompts(void) { return pad_prompts; }

void controls_prompt(const int *acts, int n, char *out, size_t len)
{
    join_slots(acts, n, pad_prompts, !pad_prompts && n == 1 && defs[acts[0]].pair, out, len);
    if (!out[0])
        snprintf(out, len, "NOT BOUND");
}

static void save_path(char *out, size_t n) { snprintf(out, n, "%s" RT_SEP "controls.ini", rt_save_dir()); }

static void save(void)
{
    char path[MAX_PATH * 2];
    save_path(path, sizeof path);
    FILE *f = fopen(path, "wb");
    if (!f) {
        rt_log("[controls] cannot write controls.ini\n");
        return;
    }
    fputs("; Gangstar Rio controls, written by OPTIONS > CONTROLS. A missing line keeps the default; delete the file to\n"
          "; restore every default. Names: SDL key names, Mouse Left/Middle/Right/4/5, Wheel Up/Down, SDL gamepad names;\n"
          "; - means not bound.\n",
          f);
    for (int a = 0; a < A_COUNT; a++) {
        if (!is_fixed(a, 0) && memcmp(binds[a].key, defs[a].key, sizeof defs[a].key))
            fprintf(f, "%s.%s.key=%s,%s\n", cat_id[defs[a].cat], defs[a].id, key_ini_name(binds[a].key[0]),
                    key_ini_name(binds[a].key[1]));
        if (!is_fixed(a, 1) && memcmp(binds[a].pad, defs[a].pad, sizeof defs[a].pad))
            fprintf(f, "%s.%s.pad=%s,%s\n", cat_id[defs[a].cat], defs[a].id, pad_ini_name(binds[a].pad[0]),
                    pad_ini_name(binds[a].pad[1]));
    }
    if (fclose(f))
        rt_log("[controls] cannot write controls.ini\n");
}

static char *trim(char *s)
{
    while (*s == ' ' || *s == '\t')
        s++;
    size_t n = strlen(s);
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r' || s[n - 1] == '\n'))
        s[--n] = 0;
    return s;
}

static void load_line(char *line)
{
    char *eq = strchr(line, '='), *s = trim(line);
    if (!*s || *s == ';' || !eq)
        return;
    *eq = 0;
    char *name = trim(s), *val = trim(eq + 1), *dot2 = strrchr(name, '.');
    if (!dot2)
        return;
    *dot2 = 0;
    int pad = !strcmp(dot2 + 1, "pad");
    if (!pad && strcmp(dot2 + 1, "key"))
        return;
    for (int a = 0; a < A_COUNT; a++) {
        char full[64];
        snprintf(full, sizeof full, "%s.%s", cat_id[defs[a].cat], defs[a].id);
        if (strcmp(full, name) || is_fixed(a, pad))
            continue;
        char *comma = strchr(val, ',');
        if (comma)
            *comma = 0;
        u16 *slot = pad ? binds[a].pad : binds[a].key;
        const char *v0 = trim(val), *v1 = comma ? trim(comma + 1) : "-";
        slot[0] = strcmp(v0, "-") ? (pad ? pad_from_name(v0) : key_from_name(v0)) : 0;
        slot[1] = strcmp(v1, "-") ? (pad ? pad_from_name(v1) : key_from_name(v1)) : 0;
        return;
    }
    rt_log("[controls] controls.ini: no action %s\n", name);
}

static void load(void)
{
    for (int a = 0; a < A_COUNT; a++) {
        memcpy(binds[a].key, defs[a].key, sizeof binds[a].key);
        memcpy(binds[a].pad, defs[a].pad, sizeof binds[a].pad);
    }
    char path[MAX_PATH * 2], line[256];
    save_path(path, sizeof path);
    FILE *f = fopen(path, "rb");
    if (!f)
        return;
    int n = 0;
    while (fgets(line, sizeof line, f))
        if (strchr(line, '=') && line[0] != ';')
            load_line(line), n++;
    fclose(f);
    rt_log("[controls] controls.ini: %d changed bindings\n", n);
}

static void bind_now(u16 v)
{
    int a = capture, pad = dev, slot = defs[a].pair && !pad ? capture_slot : -1;
    capture = slot == 0 ? a : -1;
    capture_slot = slot == 0;
    version++;
    for (int o = 0; o < A_COUNT; o++) {
        u16 *s = pad ? binds[o].pad : binds[o].key;
        if ((o != a || slot >= 0) && defs[o].cat == defs[a].cat && !is_fixed(o, pad))
            for (int i = 0; i < 2; i++)
                if (s[i] == v && (o != a || i != slot))
                    s[i] = 0;
    }
    u16 *s = pad ? binds[a].pad : binds[a].key;
    if (slot >= 0)
        s[slot] = v;
    else
        s[0] = v, s[1] = 0;
    char t[48];
    slot_text(pad, v, t, sizeof t);
    rt_log("[controls] %s.%s %s = %s\n", cat_id[defs[a].cat], defs[a].id, pad ? "pad" : "key", t);
    if (slot == 0)
        note = "";
    else
        say("SAVED");
    save();
}

int controls_capturing(void) { return capture >= 0; }

void controls_cancel_capture(void)
{
    if (capture < 0)
        return;
    capture = -1;
    capture_slot = 0;
    note = "";
    version++;
}

int controls_capture_event(const SDL_Event *e)
{
    if (capture < 0)
        return 0;
    switch (e->type) {
    case SDL_EVENT_KEY_DOWN:
        if (e->key.repeat)
            return 1;
        if (e->key.scancode == SDL_SCANCODE_ESCAPE)
            controls_cancel_capture();
        else if (!dev && e->key.scancode < SDL_SCANCODE_COUNT)
            bind_now((u16)e->key.scancode);
        return 1;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (!dev && e->button.button >= SDL_BUTTON_LEFT && e->button.button <= SDL_BUTTON_X2)
            bind_now((u16)(KM_MOUSE + e->button.button));
        return 1;
    case SDL_EVENT_MOUSE_WHEEL:
        if (!dev && e->wheel.y != 0)
            bind_now(e->wheel.y > 0 ? KM_WHEEL_UP : KM_WHEEL_DOWN);
        return 1;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        if (dev)
            bind_now((u16)(e->gbutton.button + 1));
        return 1;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        if (dev && e->gaxis.value > TRIGGER_BIND &&
            (e->gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || e->gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER))
            bind_now(e->gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER ? PB_LT : PB_RT);
        return 1;
    case SDL_EVENT_KEY_UP:
    case SDL_EVENT_MOUSE_BUTTON_UP:
    case SDL_EVENT_MOUSE_MOTION:
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
        return 1;
    }
    return 0;
}

void controls_text_color(u32 rgb) { text_color = rgb; }
u32 controls_box_text(void) { return text_color; }

void controls_wheel(int steps)
{
    int to = page + steps, n = pages();
    if (!steps || capture >= 0 || !page_seen || SDL_GetTicks() - page_seen > PAGE_SEEN_MS)
        return;
    to = to < 0 ? 0 : to >= n ? n - 1 : to;
    if (to != page) {
        page = to;
        note = "";
        version++;
    }
}

static void click(int el)
{
    version++;
    note = "";
    if (el >= CTL_DEV && el < CTL_DEV + CTL_DEVICES) {
        dev = el - CTL_DEV;
        capture = -1;
    } else if (el == CTL_PREV || el == CTL_NEXT) {
        int n = pages();
        page = (page + (el == CTL_NEXT ? 1 : n - 1)) % (n ? n : 1);
        capture = -1;
    } else if (el >= CTL_TAB && el < CTL_TAB + CAT_COUNT) {
        cat = el - CTL_TAB, page = 0, capture = -1;
    } else if (el >= CTL_KEY && el < CTL_KEY + CTL_ROWS) {
        int a = row_action(el - CTL_KEY);
        if (a < 0)
            return;
        if (is_fixed(a, dev)) {
            int kind = dev ? defs[a].pfix : defs[a].kfix;
            say(kind == FIX_MOUSE_L || kind == FIX_A ? "FIXED BUTTON" : "FIXED AXIS");
            capture = -1;
        } else {
            capture = capture == a ? -1 : a;
            capture_slot = 0;
        }
    } else if (el == CTL_RESET) {
        capture = -1;
        for (int a = 0; a < A_COUNT; a++)
            if (defs[a].cat == cat) {
                if (dev)
                    memcpy(binds[a].pad, defs[a].pad, sizeof binds[a].pad);
                else
                    memcpy(binds[a].key, defs[a].key, sizeof binds[a].key);
            }
        rt_log("[controls] %s %s bindings reset\n", cat_id[cat], dev ? "pad" : "key");
        say("RESET COMPLETE");
        save();
    }
}

static void text(int el, char *out, size_t n)
{
    out[0] = 0;
    if (el >= CTL_DEV && el < CTL_DEV + CTL_DEVICES) {
        snprintf(out, n, "%s", dev_name[el - CTL_DEV]);
    } else if (el == CTL_STATUS) {
        if (capture >= 0 && defs[capture].pair && !dev)
            snprintf(out, n, "PRESS LEAN %s KEY, ESC CANCELS", capture_slot ? "FORWARD" : "BACK");
        else if (capture >= 0)
            snprintf(out, n, "%s, ESC CANCELS", dev ? "PRESS BUTTON" : "PRESS KEY");
        else if (*note)
            snprintf(out, n, "%s", note);
        else
            snprintf(out, n, "SELECT ACTION TO REBIND");
    } else if (el == CTL_PREV || el == CTL_NEXT) {
        snprintf(out, n, "%s", el == CTL_PREV ? "<" : ">");
    } else if (el == CTL_PAGE) {
        snprintf(out, n, "PAGE %d OF %d", page + 1, pages());
    } else if (el >= CTL_TAB && el < CTL_TAB + CAT_COUNT) {
        snprintf(out, n, "%s", cat_name[el - CTL_TAB]);
    } else if (el >= CTL_LABEL && el < CTL_LABEL + CTL_ROWS) {
        int a = row_action(el - CTL_LABEL);
        if (a >= 0)
            snprintf(out, n, "%s", defs[a].label);
    } else if (el >= CTL_KEY && el < CTL_KEY + CTL_ROWS) {
        int a = row_action(el - CTL_KEY);
        if (a >= 0 && a == capture)
            snprintf(out, n, "...");
        else if (a >= 0)
            bind_text(a, dev, out, n);
    } else if (el == CTL_RESET) {
        snprintf(out, n, "RESET DEFAULTS");
    } else if (el == CTL_SENS) {
        snprintf(out, n, "CONTROL SENSITIVITY");
    }
}

static int selected(int el)
{
    if (el >= CTL_DEV && el < CTL_DEV + CTL_DEVICES)
        return el - CTL_DEV == dev;
    if (el >= CTL_TAB && el < CTL_TAB + CAT_COUNT)
        return el - CTL_TAB == cat;
    return -1;
}

static double number(int el, int op)
{
    int sel = selected(el);
    if (op == CTL_OP_COLOR)
        return sel ? TEXT_ACTIVE : text_color;
    if (op == CTL_OP_ALPHA) {
        if (sel >= 0)
            return sel ? TAB_ON : TAB_OFF;
        if (el >= CTL_KEY && el < CTL_KEY + CTL_ROWS) {
            int a = row_action(el - CTL_KEY);
            return a >= 0 && is_fixed(a, dev) ? FIXED_ALPHA : TAB_ON;
        }
        return TAB_ON;
    }
    if (el == CTL_PREV || el == CTL_NEXT)
        return pages() > 1;
    if ((el >= CTL_LABEL && el < CTL_LABEL + CTL_ROWS) || (el >= CTL_KEY && el < CTL_KEY + CTL_ROWS))
        return row_action((el - CTL_LABEL) % CTL_ROWS) >= 0;
    return 1;
}

static u8 str_obj[STR_SIZE] __attribute__((aligned(8)));
static char str_buf[96];
static u32 ret_val[3], str_val[3];

u32 pc_string_value(const char *s)
{
    u32 len = (u32)strlen(s) + 1, p = GA(s), hash = STR_HASH_UNSET;
    memset(str_obj, 0, sizeof str_obj);
    str_obj[0] = STR_HEAP;
    memcpy(str_obj + 4, &len, 4);
    memcpy(str_obj + 8, &len, 4);
    memcpy(str_obj + 0xc, &p, 4);
    memcpy(str_obj + 0x10, &hash, 4);
    str_val[0] = AS_STRING, str_val[1] = GA(str_obj), str_val[2] = 0;
    return GA(str_val);
}

void pc_ret_string(CPU *c, u32 result, const char *s)
{
    snprintf(str_buf, sizeof str_buf, "%s", s);
    u32 args[2] = {result, pc_string_value(str_buf)};
    rt_guest_call(c, AS_ASSIGN, 2, args);
}

void pc_ret_number(CPU *c, u32 result, double v)
{
    ret_val[0] = AS_NUMBER;
    memcpy(&ret_val[1], &v, 8);
    u32 args[2] = {result, GA(ret_val)};
    rt_guest_call(c, AS_ASSIGN, 2, args);
}

double pc_arg_number(u32 fn, int i)
{
    u32 base = rd32(rd32(fn + FN_ENV)), at = base + (rd32(fn + FN_FIRST_ARG) - (u32)i) * AS_VALUE_SIZE;
    u8 type = *(u8 *)GP(at);
    double d = 0;
    if (type == AS_NUMBER)
        memcpy(&d, GP(at + 4), 8);
    else if (type == AS_BOOL)
        d = *(u8 *)GP(at + 4);
    return d;
}

static void native_pc(CPU *c)
{
    u32 fn = c->r[0], result = rd32(fn + FN_RESULT);
    int el = (int)pc_arg_number(fn, 0), op = (int)pc_arg_number(fn, 1);
    char t[96];
    if (el < 0 || el >= CTL_COUNT) {
        pc_ret_number(c, result, 0);
        return;
    }
    switch (op) {
    case CTL_OP_VERSION:
        page_seen = SDL_GetTicks();
        if (*note && capture < 0 && page_seen >= note_until) {
            note = "";
            version++;
        }
        pc_ret_number(c, result, version);
        break;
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

void pc_native_register(const char *name, RtBridge fn) { rt_call2(NATIVE_REGISTER, GA(name), rt_host_addr(fn, name)); }

void controls_init(void)
{
    load();
    pc_native_register("NativePcControls", native_pc);
}
