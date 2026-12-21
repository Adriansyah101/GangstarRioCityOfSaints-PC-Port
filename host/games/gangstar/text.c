#include <stdio.h>
#include <string.h>
#include "compat.h"

#include "controls.h"
#include "hooks.h"
#include "rt.h"
#include "text.h"

#define TM_LANGS 0x4u
#define TM_PACKS 0x10u
#define TM_LANG 0x1cu
#define PACK_SIZE 20u
#define PACK_NAME 4u
#define TITLE_INDEX 1u
#define TITLE_ROW 0
#define TEXT_MAX 768
#define HI "<font color=\"#FFFF33\">"
#define LO "</font>"
#define COUNT(a) (int)(sizeof a / sizeof *a)

typedef struct {
    const char *name;
    int n, acts[4];
    const char *key, *pad;
} Token;

static const Token tokens[] = {
    {"move", 4, {A_F_FWD, A_F_LEFT, A_F_BACK, A_F_RIGHT}, NULL, "LEFT STICK"},
    {"look", 0, {0}, "MOUSE", "RIGHT STICK"},
    {"sprint", 1, {A_F_SPRINT}, NULL, NULL},
    {"enter", 1, {A_F_ENTER}, NULL, NULL},
    {"map", 1, {A_M_MAP}, NULL, NULL},
    {"shoot", 1, {A_F_SHOOT}, NULL, NULL},
    {"lock", 1, {A_F_LOCK}, NULL, NULL},
    {"context", 1, {A_F_CONTEXT}, NULL, NULL},
    {"wnext", 1, {A_F_WNEXT}, NULL, NULL},
    {"wprev", 1, {A_F_WPREV}, NULL, NULL},
    {"rnext", 1, {A_M_RNEXT}, NULL, NULL},
    {"rprev", 1, {A_M_RPREV}, NULL, NULL},
    {"zin", 1, {A_F_ZIN}, NULL, NULL},
    {"zout", 1, {A_F_ZOUT}, NULL, NULL},
    {"scope_exit", 1, {A_F_SCOPE_EXIT}, NULL, NULL},
    {"cover", 1, {A_F_COVER}, NULL, NULL},
    {"throw", 1, {A_F_THROW}, NULL, NULL},
    {"getup", 1, {A_F_GETUP}, NULL, NULL},
    {"save", 1, {A_M_SAVE}, NULL, NULL},
    {"cb", 1, {A_C_CB}, NULL, NULL},
    {"gas", 1, {A_C_GAS}, NULL, NULL},
    {"brake", 1, {A_C_BRAKE}, NULL, NULL},
    {"steer", 2, {A_C_LEFT, A_C_RIGHT}, NULL, "LEFT STICK"},
    {"pitch", 2, {A_A_PFWD, A_A_PBACK}, NULL, "LEFT STICK"},
    {"roll", 2, {A_A_RLEFT, A_A_RRIGHT}, NULL, "LEFT STICK"},
    {"altitude", 2, {A_A_UP, A_A_DOWN}, NULL, NULL},
    {"yaw", 2, {A_A_YLEFT, A_A_YRIGHT}, NULL, NULL},
    {"lean", 1, {A_B_LEAN}, NULL, "LEFT STICK"},
    {"jmove", 4, {A_J_FWD, A_J_LEFT, A_J_BACK, A_J_RIGHT}, NULL, "LEFT STICK"},
    {"jclimb", 1, {A_J_CLIMB}, NULL, NULL},
};

typedef struct {
    const char *pack;
    u32 index;
    const char *text, *pad_text;
} PcText;

static const PcText pc_text[] = {
    {"init", TITLE_INDEX, "Click or press Enter to continue", "Press A to continue"},
    {"global", 30, "Click " HI "OK" LO " to " HI "Decrease Wanted Level" LO ".",
     "Select " HI "OK" LO " to " HI "Decrease Wanted Level" LO "."},
    {"global", 261, "Use {move} to walk or run and {look} to look around. When running, " HI "hold" LO
                    " {sprint} to sprint.", NULL},
    {"global", 263, "If you can't see the spot you should go to, you can always refer to the " HI "mini-map" LO
                    ". Press {map} to " HI "enlarge it" LO " and enter the in-game menu.", NULL},
    {"global", 265, "Press {enter} to enter or exit a car.", NULL},
    {"global", 267, "Use {gas} to accelerate, {brake} to brake or reverse and {steer} to steer. Keys and buttons can be "
                    "changed in the " HI "Controls" LO " options.", NULL},
    {"global", 269, "Use {pitch} to move the helicopter forward or backwards and {roll} to tilt it sideways. Use "
                    "{altitude} to adjust altitude and {yaw} to rotate the helicopter on itself.", NULL},
    {"global", 271, "Use {pitch} to raise or lower the nose and {roll} to roll your plane. Use {altitude} to adjust the "
                    "speed.", NULL},
    {"global", 275, "Aim with {look} and press {shoot} to shoot.\nPress {lock} to lock or unlock the target in the "
                    "middle of the view.", NULL},
    {"global", 277, "Press {shoot} to punch. The closest target will be automatically selected.", NULL},
    {"global", 279, "Yellow markers are shops. Press {context} at the " HI "icon" LO " to enter.", NULL},
    {"global", 281, "Use {wnext} and {wprev} to browse through and equip weapons.", NULL},
    {"global", 283, "Press {rnext} or {rprev} to change radio stations.", NULL},
    {"global", 299, "To activate the rifle scope mode, press {shoot}.", NULL},
    {"global", 301, "Use {zin} and {zout} to zoom in and out. Press {shoot} to\nshoot and {scope_exit} to return to "
                    "normal view mode.", NULL},
    {"global", 303, "Press {cover} to take cover behind certain objects. You may then still shoot or walk while in "
                    "cover. Press {cover} again to exit.", NULL},
    {"global", 305, HI "Hold" LO " and " HI "release" LO " {throw} to throw a grenade. The " HI "longer" LO
                    " you hold it, the " HI "further" LO " you'll throw the grenade.", NULL},
    {"global", 307, "Lean back or forward with {lean} to do tricks like " HI "wheelies" LO " and " HI "stoppies" LO
                    ".", NULL},
    {"global", 309, "Some missions have " HI "save points" LO ". When you fail such a mission, you can continue from "
                    "that save point instead of restarting from the beginning. Press {save} to restart from a save "
                    "point when you have one.", NULL},
    {"global", 311, "Press {sprint} when moving towards gaps and obstacles to go over them by either jumping or "
                    "climbing.", NULL},
    {"global", 315, "To quickly get up, press {getup} repeatedly as fast as you can. If you get up fast enough when "
                    "pursued by the police, you will avoid being arrested.", NULL},
    {"global", 596, "Use {jmove} to tilt your body and {jclimb} to propel yourself forward.", NULL},
    {"menu", 129, "Use {move} to " HI "walk" LO " or " HI "run" LO ".\nUse {look} to look around.\nWhen running, " HI
                  "hold" LO " {sprint} to sprint.", NULL},
    {"menu", 130, "Press {sprint} when moving towards gaps and obstacles to pass over them by either jumping or "
                  "climbing.", NULL},
    {"menu", 133, "Press {enter} to enter or exit a vehicle.", NULL},
    {"menu", 135, "Use {steer} to turn. Keys and buttons can be changed in the " HI "Controls" LO " options.", NULL},
    {"menu", 137, "Use {gas} to move forward and {brake} to brake or move backward.", NULL},
    {"menu", 139, "Use {pitch} to move your aircraft forward or backwards and {roll} to tilt it. Use {altitude} to "
                  "adjust altitude and {yaw} to rotate the helicopter on itself.", NULL},
    {"menu", 142, "\nAim at your target and press {lock} to lock onto it. Press it again to unlock.", NULL},
    {"menu", 144, "\nPress {shoot} to shoot or punch the target.", NULL},
    {"menu", 146, "Use {wnext} and {wprev} to browse through available weapons.", NULL},
    {"menu", 149, "Yellow markers are shops. Press {context} at the " HI "icon" LO " to enter.", NULL},
    {"menu", 152, "Press {rnext} or {rprev} to change radio stations.", NULL},
    {"menu", 153, "Some special cars will have CBs. If one rings, press {cb} to launch special side missions.", NULL},
    {"menu", 159, "Once you buy a car, you will own it. Click an owned car to make it the active car. When you activate "
                  "a car, it will appear in the nearest parking spot for your convenience. This car will also appear "
                  "near your safehouse entrance for as long as it remains the active car. Only one car can be active "
                  "at any time.",
     "Once you buy a car, you will own it. Select an owned car to make it the active car. When you activate a car, it "
     "will appear in the nearest parking spot for your convenience. This car will also appear near your safehouse "
     "entrance for as long as it remains the active car. Only one car can be active at any time."},
};

static char out_text[COUNT(pc_text)][TEXT_MAX];
static int title_wait, logged, last_shown = -1;

int text_title_waiting(void) { return title_wait; }

void recomp_title_done(void) { title_wait = 0; }

void recomp_tip_begin(void) { last_shown = -1; }

int text_take_shown(void)
{
    int i = last_shown;
    last_shown = -1;
    return i;
}

static size_t put(char *out, size_t at, const char *s)
{
    size_t n = strlen(s);
    if (at + n >= TEXT_MAX)
        n = at + 1 < TEXT_MAX ? TEXT_MAX - 1 - at : 0;
    memcpy(out + at, s, n);
    out[at + n] = 0;
    return at + n;
}

static size_t put_escaped(char *out, size_t at, const char *s)
{
    char one[2] = {0};
    for (; *s; s++) {
        one[0] = *s;
        at = put(out, at, *s == '<' ? "&lt;" : *s == '>' ? "&gt;" : *s == '&' ? "&amp;" : one);
    }
    return at;
}

static size_t put_token(char *out, size_t at, const char *name, size_t len)
{
    char keys[160];
    for (int i = 0; i < COUNT(tokens); i++) {
        const Token *t = &tokens[i];
        if (strlen(t->name) != len || memcmp(t->name, name, len))
            continue;
        const char *fixed = controls_pad_prompts() ? t->pad : t->key;
        if (fixed)
            snprintf(keys, sizeof keys, "%s", fixed);
        else
            controls_prompt(t->acts, t->n, keys, sizeof keys);
        at = put(out, at, HI);
        at = put_escaped(out, at, keys);
        return put(out, at, LO);
    }
    rt_log("[text] no token {%.*s}\n", (int)len, name);
    return at;
}

static void expand(const char *src, char *out)
{
    size_t at = 0;
    out[0] = 0;
    while (*src) {
        const char *end = *src == '{' ? strchr(src, '}') : NULL;
        if (end) {
            at = put_token(out, at, src + 1, (size_t)(end - src - 1));
            src = end + 1;
        } else {
            char one[2] = {*src++, 0};
            at = put(out, at, one);
        }
    }
}

u32 recomp_text(u32 mgr, u32 pack, u32 index, u32 text)
{
    u32 langs = LD32(mgr + TM_LANGS), lang = LD32(mgr + TM_LANG);
    const char *lang_name = langs ? (const char *)GP(LD32(langs + lang * 4u)) : NULL;
    if (!logged) {
        logged = 1;
        rt_log("[text] language \"%s\"; PC prompts for english\n", lang_name ? lang_name : "");
    }
    if (!lang_name || _stricmp(lang_name, "english"))
        return text;
    const char *pack_name = (const char *)GP(LD32(LD32(mgr + TM_PACKS) + pack * PACK_SIZE + PACK_NAME));
    for (int i = 0; i < COUNT(pc_text); i++) {
        if (pc_text[i].index != index || _stricmp(pc_text[i].pack, pack_name))
            continue;
        if (index == TITLE_INDEX)
            title_wait = 1;
        last_shown = i;
        return GA(text_expand(i));
    }
    return text;
}

const char *text_expand(int i)
{
    const PcText *t = &pc_text[i];
    expand(controls_pad_prompts() && t->pad_text ? t->pad_text : t->text, out_text[i]);
    return out_text[i];
}

const char *text_title(void) { return text_expand(TITLE_ROW); }
