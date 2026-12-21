#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "compat.h"

#include "controls.h"
#include "game_hooks.h"
#include "ns.h"
#include "options.h"
#include "rt.h"
#include "swf.h"

#define MAX_DROP 10
#define MAX_SHIFT 8
#define TWIPS 20
#define FIXED_ONE 65536.0f
#define CTL_DEPTH 61
#define PAGE_SCALE 0.80f
#define LABEL_W 520
#define LABEL_H 18
#define LEFT_X 2
#define BOX_X 246
#define COL_DX 440
#define TOP_Y (-324)
#define TAB_Y (-282)
#define ROW_Y (-239)
#define ROW_DY 40
#define BOTTOM_Y 46
#define TAB_DX 170
#define TEXT_DY 8
#define STATUS_X 356
#define BOX_S 0.70f
#define ARROW_SX 0.30f
#define ARROW_TEXT 150
#define PREV_X 297
#define PAGE_X 374
#define NEXT_X 484
#define SENS_Y (BOTTOM_Y + ROW_DY + 8)
#define SLIDER_SCALE 0.6f
#define SLIDER_X 232
#define SLIDER_DY 12
#define GAME_DEPTH 61
#define NATIVE_ROWS 1.5f
#define NATIVE_DY (int)(NATIVE_ROWS * ROW_DY * PAGE_SCALE)

static const int game_place[2][3] = {{-130, 206, 0}, {-203, 36, 72}};
#define VALUE_SX 1.0f
#define ROOT_DEPTH 191
#define QUIT_ICON 17
#define MAIN_BUTTONS 3

typedef struct {
    int drop[MAX_DROP], ndrop;
    int shift_depth[MAX_SHIFT], nshift;
    int32_t shift_y[MAX_SHIFT];
    int fix_depth;
    SwfMatrix fix;
    const SwfBuf *insert;
} SpriteEdit;

static int depth_named(const SwfTag *sprite, const char *name, SwfPlace *out)
{
    SwfTag t;
    SwfPlace pl;
    for (size_t at = 4; at < sprite->len && swf_tag_at(sprite->body + at, sprite->len - at, &t); at += t.total) {
        if (t.code == SWF_SHOW_FRAME || t.code == SWF_END)
            break;
        if (swf_place_read(&t, &pl) && swf_place_named(&pl, name)) {
            if (out)
                *out = pl;
            return pl.depth;
        }
    }
    return -1;
}

static int dropped(const SpriteEdit *e, int depth)
{
    for (int i = 0; i < e->ndrop; i++)
        if (e->drop[i] == depth)
            return 1;
    return 0;
}

static void drop_named(SpriteEdit *e, const SwfTag *sprite, const char *name)
{
    int d = depth_named(sprite, name, NULL);
    if (d >= 0 && e->ndrop < MAX_DROP)
        e->drop[e->ndrop++] = d;
}

static void shift_named(SpriteEdit *e, const SwfTag *sprite, const char *name, int32_t dy)
{
    int d = depth_named(sprite, name, NULL);
    if (d >= 0 && e->nshift < MAX_SHIFT)
        e->shift_depth[e->nshift] = d, e->shift_y[e->nshift++] = dy;
}

static int shifted(const SpriteEdit *e, int depth, int32_t *dy)
{
    for (int i = 0; i < e->nshift; i++)
        if (e->shift_depth[i] == depth) {
            *dy = e->shift_y[i];
            return 1;
        }
    return 0;
}

static void sprite_rewrite(SwfBuf *out, const SwfTag *sprite, const SpriteEdit *e)
{
    SwfBuf body = {0};
    swf_put(&body, sprite->body, 4);
    SwfTag t;
    SwfPlace pl;
    int32_t dy;
    int first_frame = 1;
    for (size_t at = 4; at < sprite->len && swf_tag_at(sprite->body + at, sprite->len - at, &t); at += t.total) {
        if (t.code == SWF_SHOW_FRAME && first_frame && e->insert) {
            swf_put(&body, e->insert->p, e->insert->n);
            body.bad |= e->insert->bad;
        }
        if (t.code == SWF_SHOW_FRAME)
            first_frame = 0;
        if (t.code == SWF_REMOVE2 && t.len >= 2 && dropped(e, t.body[0] | t.body[1] << 8))
            continue;
        if (!swf_place_read(&t, &pl)) {
            swf_tag_copy(&body, &t);
            continue;
        }
        if (dropped(e, pl.depth))
            continue;
        if (pl.has_matrix && shifted(e, pl.depth, &dy)) {
            SwfMatrix m = pl.m;
            m.ty += dy;
            swf_place_write(&body, &t, &pl, &m);
            continue;
        }
        if (pl.depth == e->fix_depth && pl.has_matrix) {
            swf_place_write(&body, &t, &pl, &e->fix);
            continue;
        }
        swf_tag_copy(&body, &t);
    }
    swf_tag_head(out, SWF_SPRITE, body.n);
    swf_put(out, body.p, body.n);
    out->bad |= body.bad;
    free(body.p);
}

static void display_sprite(SwfBuf *out, const SwfTag *sprite, const SwfBuf *insert, int native_dy)
{
    static const char *const natives[] = {"tutoTxt", "btn_tutorial_check", "GPSTxt", "btn_GPS_check",
                                          "notificationTxt", "btn_show_notification"};
    SpriteEdit e = {.fix_depth = -1, .insert = insert};
    SwfPlace row, reset;
    drop_named(&e, sprite, "orienTxt");
    drop_named(&e, sprite, "btn_orientation_0");
    drop_named(&e, sprite, "btn_orientation_2");
    int has_row = depth_named(sprite, "btn_orientation_1", &row) >= 0;
    if (has_row && e.ndrop < MAX_DROP)
        e.drop[e.ndrop++] = row.depth;
    if (has_row && depth_named(sprite, "btn_reset_game", &reset) >= 0)
        shift_named(&e, sprite, "btn_reset_game", row.m.ty - reset.m.ty + NATIVE_DY * TWIPS);
    for (size_t i = 0; i < sizeof natives / sizeof *natives; i++)
        shift_named(&e, sprite, natives[i], (native_dy + NATIVE_DY) * TWIPS);
    sprite_rewrite(out, sprite, &e);
    rt_log("[menus] OPTIONS > GAME: %d orientation parts removed, %d parts moved, VIDEO, VISUALS and GAME PATCH pages added\n",
           e.ndrop, e.nshift);
}

enum { PART_BOX, PART_TEXT, PART_SIBLING };
enum { DO_TEXT = 1, DO_ALPHA = 2, DO_VISIBLE = 4, DO_CLICK = 8, DO_COLOR = 16 };

typedef struct {
    char name[24];
    int el, kind, does, x, y;
    float sx, sy;
} Part;

typedef struct {
    const char *native;
    int box_cid, text_cid, sprite_cid, plus_on;
    int32_t plus_ty;
    SwfMatrix at;
    Part parts[CTL_COUNT + OPT_COUNT];
    int nparts;
} PcPage;

typedef struct {
    PcPage pg;
    int page_cid;
    SwfTag text_src;
    SpriteEdit edit;
} CtlPage;

static void part(PcPage *cp, const char *name, int el, int kind, int does, int x, int y, float sx, float sy)
{
    Part *p = &cp->parts[cp->nparts++];
    snprintf(p->name, sizeof p->name, "%s", name);
    p->el = el, p->kind = kind, p->does = does, p->x = x, p->y = y, p->sx = sx, p->sy = sy;
}

static void ctl_layout(PcPage *cp)
{
    char name[16];
    for (int i = 0; i < CTL_DEVICES; i++) {
        snprintf(name, sizeof name, "pcDev%d", i);
        part(cp, name, CTL_DEV + i, PART_BOX, DO_TEXT | DO_ALPHA | DO_COLOR | DO_CLICK, LEFT_X + i * TAB_DX, TOP_Y,
             BOX_S, BOX_S);
    }
    part(cp, "pcStatus", CTL_STATUS, PART_TEXT, DO_TEXT, STATUS_X, TOP_Y + TEXT_DY, 1, 1);
    for (int i = 0; i < CAT_COUNT; i++) {
        snprintf(name, sizeof name, "pcTab%d", i);
        part(cp, name, CTL_TAB + i, PART_BOX, DO_TEXT | DO_ALPHA | DO_COLOR | DO_CLICK, LEFT_X + i * TAB_DX, TAB_Y,
             BOX_S, BOX_S);
    }
    for (int i = 0; i < CTL_ROWS; i++) {
        int col = i / (CTL_ROWS / 2), row = i % (CTL_ROWS / 2);
        snprintf(name, sizeof name, "pcLbl%d", i);
        part(cp, name, CTL_LABEL + i, PART_TEXT, DO_TEXT | DO_VISIBLE, LEFT_X + col * COL_DX,
             ROW_Y + TEXT_DY + row * ROW_DY, 1, 1);
        snprintf(name, sizeof name, "pcKey%d", i);
        part(cp, name, CTL_KEY + i, PART_BOX, DO_TEXT | DO_ALPHA | DO_VISIBLE | DO_CLICK, BOX_X + col * COL_DX,
             ROW_Y + row * ROW_DY, BOX_S, BOX_S);
    }
    part(cp, "pcReset", CTL_RESET, PART_BOX, DO_TEXT | DO_CLICK, LEFT_X, BOTTOM_Y, BOX_S, BOX_S);
    part(cp, "pcSens", CTL_SENS, PART_TEXT, DO_TEXT, LEFT_X, SENS_Y + TEXT_DY, 1, 1);
    part(cp, "pcPrev", CTL_PREV, PART_BOX, DO_TEXT | DO_VISIBLE | DO_CLICK, PREV_X, BOTTOM_Y, ARROW_SX, BOX_S);
    part(cp, "pcPage", CTL_PAGE, PART_TEXT, DO_TEXT, PAGE_X, BOTTOM_Y + TEXT_DY, 1, 1);
    part(cp, "pcNext", CTL_NEXT, PART_BOX, DO_TEXT | DO_VISIBLE | DO_CLICK, NEXT_X, BOTTOM_Y, ARROW_SX, BOX_S);
}

static void as_member(SwfBuf *b, const char *name)
{
    as_push(b, "s", "this");
    as_op(b, AS_GET_VARIABLE);
    as_push(b, "s", name);
    as_op(b, AS_GET_MEMBER);
}

static void as_parent_member(SwfBuf *b, const char *name)
{
    as_member(b, "_parent");
    as_push(b, "s", name);
    as_op(b, AS_GET_MEMBER);
}

static void as_native(SwfBuf *b, const char *native, int el, int op)
{
    as_push(b, "iiis", op, el, 2, native);
    as_op(b, AS_CALL_FUNCTION);
}

static void as_set(SwfBuf *b, const char *native, const Part *p, const char *field, int op)
{
    if (p->kind == PART_SIBLING)
        as_parent_member(b, p->name);
    else
        as_member(b, p->name);
    if (p->kind == PART_BOX && (op == CTL_OP_TEXT || op == CTL_OP_COLOR)) {
        as_push(b, "s", "txt");
        as_op(b, AS_GET_MEMBER);
    }
    as_push(b, "s", field);
    as_native(b, native, p->el, op);
    as_op(b, AS_SET_MEMBER);
}

static void as_text_xscale(SwfBuf *b, int scale)
{
    as_push(b, "rsrsrs", 2, "_x", 2, "_x", 2, "_width");
    as_op(b, AS_GET_MEMBER);
    as_push(b, "i", scale - 100);
    as_op(b, AS_MULTIPLY);
    as_push(b, "i", 200);
    as_op(b, AS_DIVIDE);
    as_store_register(b, 3);
    as_op(b, AS_POP);
    as_op(b, AS_GET_MEMBER);
    as_push(b, "r", 3);
    as_op(b, AS_SUBTRACT);
    as_op(b, AS_SET_MEMBER);
    as_push(b, "rsi", 2, "_xscale", scale);
    as_op(b, AS_SET_MEMBER);
}

static void page_actions(SwfBuf *b, const PcPage *cp)
{
    for (int i = 0; i < cp->nparts; i++) {
        const Part *p = &cp->parts[i];
        if (p->kind != PART_BOX || p->sx == p->sy)
            continue;
        int text = p->sx < p->sy ? ARROW_TEXT : 100;
        as_member(b, p->name);
        as_push(b, "s", "txt");
        as_op(b, AS_GET_MEMBER);
        as_store_register(b, 2);
        as_op(b, AS_POP);
        as_text_xscale(b, (int)(text * p->sy / p->sx));
        as_push(b, "rsi", 2, "_yscale", text);
        as_op(b, AS_SET_MEMBER);
    }
    SwfBuf upd = {0};
    as_member(&upd, "pcVersion");
    as_native(&upd, cp->native, 0, CTL_OP_VERSION);
    as_store_register(&upd, 1);
    as_op(&upd, AS_EQUALS2);
    size_t skip = as_if(&upd);
    as_push(&upd, "s", "this");
    as_op(&upd, AS_GET_VARIABLE);
    as_push(&upd, "sr", "pcVersion", 1);
    as_op(&upd, AS_SET_MEMBER);
    for (int i = 0; i < cp->nparts; i++) {
        const Part *p = &cp->parts[i];
        if (p->kind == PART_SIBLING)
            continue;
        if (p->does & DO_TEXT)
            as_set(&upd, cp->native, p, "text", CTL_OP_TEXT);
        if (p->does & DO_ALPHA)
            as_set(&upd, cp->native, p, "_alpha", CTL_OP_ALPHA);
        if (p->does & DO_VISIBLE)
            as_set(&upd, cp->native, p, "_visible", CTL_OP_VISIBLE);
        if (p->does & DO_COLOR)
            as_set(&upd, cp->native, p, "textColor", CTL_OP_COLOR);
    }
    as_land(&upd, skip);
    for (int i = 0; i < cp->nparts; i++)
        if (cp->parts[i].kind == PART_SIBLING)
            as_set(&upd, cp->native, &cp->parts[i], "_visible", CTL_OP_VISIBLE);
    if (cp->plus_on) {
        as_parent_member(&upd, "slider1");
        as_push(&upd, "s", "plus_btn");
        as_op(&upd, AS_GET_MEMBER);
        as_push(&upd, "sii", "_y", cp->plus_ty, TWIPS);
        as_op(&upd, AS_DIVIDE);
        as_op(&upd, AS_SET_MEMBER);
    }
    as_push(b, "s", "this");
    as_op(b, AS_GET_VARIABLE);
    as_push(b, "s", "onEnterFrame");
    as_function(b, &upd);
    as_op(b, AS_SET_MEMBER);
    free(upd.p);
    for (int i = 0; i < cp->nparts; i++) {
        const Part *p = &cp->parts[i];
        if (!(p->does & DO_CLICK))
            continue;
        SwfBuf fn = {0};
        as_push(&fn, "bsis", 0, "menu_list", 2, "NativePlaySound");
        as_op(&fn, AS_CALL_FUNCTION);
        as_op(&fn, AS_POP);
        as_native(&fn, cp->native, p->el, CTL_OP_CLICK);
        as_op(&fn, AS_POP);
        as_member(b, p->name);
        as_push(b, "s", "onRelease");
        as_function(b, &fn);
        as_op(b, AS_SET_MEMBER);
        free(fn.p);
    }
    as_op(b, AS_END);
}

static SwfMatrix matrix(int x, int y, float sx, float sy)
{
    SwfMatrix m = {0};
    m.has_scale = sx != 1 || sy != 1;
    m.sx = (int32_t)(sx * FIXED_ONE), m.sy = (int32_t)(sy * FIXED_ONE);
    m.tx = x * TWIPS, m.ty = y * TWIPS;
    return m;
}

static void page_sprite(SwfBuf *out, const PcPage *cp)
{
    SwfBuf body = {0}, act = {0};
    swf_put16(&body, (unsigned)cp->sprite_cid);
    swf_put16(&body, 1);
    for (int i = 0; i < cp->nparts; i++) {
        const Part *p = &cp->parts[i];
        SwfMatrix m = matrix(p->x, p->y, p->sx, p->sy);
        if (p->kind != PART_SIBLING)
            swf_place_new(&body, i + 1, p->kind == PART_BOX ? cp->box_cid : cp->text_cid, p->name, &m);
    }
    page_actions(&act, cp);
    swf_tag_head(&body, SWF_DO_ACTION, act.n);
    swf_put(&body, act.p, act.n);
    body.bad |= act.bad;
    swf_tag_head(&body, SWF_SHOW_FRAME, 0);
    swf_tag_head(&body, SWF_END, 0);
    swf_tag_head(out, SWF_SPRITE, body.n);
    swf_put(out, body.p, body.n);
    out->bad |= body.bad;
    free(act.p);
    free(body.p);
}

static void ctl_defs(SwfBuf *out, const CtlPage *cp)
{
    if (!swf_edittext_clone(out, &cp->text_src, cp->pg.text_cid, LABEL_W, LABEL_H))
        out->bad = 1;
    page_sprite(out, &cp->pg);
}

static int first_child(const SwfTag *sprite, SwfPlace *pl)
{
    SwfTag t;
    for (size_t at = 4; at < sprite->len && swf_tag_at(sprite->body + at, sprite->len - at, &t); at += t.total) {
        if (t.code == SWF_SHOW_FRAME || t.code == SWF_END)
            return 0;
        if (swf_place_read(&t, pl) && pl->has_matrix && pl->cid > 0)
            return 1;
    }
    return 0;
}

static int32_t frame_dy(const uint8_t *f, size_t n, int cid)
{
    int32_t dy = 0;
    SwfTag s;
    SwfPlace pl;
    for (int level = 0; level < 2 && swf_find_def(f, n, cid, &s) && s.code == SWF_SPRITE && first_child(&s, &pl);
         level++) {
        dy += pl.m.ty;
        cid = pl.cid;
    }
    return dy;
}

static int ctl_prepare(const uint8_t *f, size_t n, CtlPage *cp)
{
    memset(cp, 0, sizeof *cp);
    SwfTag page, label, bar, box, box_text;
    SwfPlace calib, left, sens, slider, minus, plus, box_txt;
    if ((cp->page_cid = swf_export_cid(f, n, "menu_controls")) < 0 || !swf_find_def(f, n, cp->page_cid, &page) ||
        depth_named(&page, "btn_calibration", &calib) < 0 || depth_named(&page, "left_btn", &left) < 0 ||
        depth_named(&page, "txt_controls_sensitivity", &sens) < 0 || depth_named(&page, "slider1", &slider) < 0 ||
        !swf_find_def(f, n, sens.cid, &label) || !swf_find_def(f, n, slider.cid, &bar) ||
        depth_named(&bar, "minus_btn", &minus) < 0 || depth_named(&bar, "plus_btn", &plus) < 0)
        return 0;
    int text_src = swf_first_child(&label);
    if (text_src < 0 || !swf_find_def(f, n, text_src, &cp->text_src) || cp->text_src.code != SWF_EDIT_TEXT)
        return 0;
    uint32_t rgb;
    if (swf_find_def(f, n, calib.cid, &box) && depth_named(&box, "txt", &box_txt) >= 0 &&
        swf_find_def(f, n, box_txt.cid, &box_text) && swf_edittext_color(&box_text, &rgb))
        controls_text_color(rgb);
    static const char *const old[] = {"frame_mc",          "left_btn",   "right_btn",       "txtanim",
                                      "squares_mc",        "btn_calibration", "wheelieTxt", "btn_wheelie_check",
                                      "txt_controls_sensitivity"};
    for (size_t i = 0; i < sizeof old / sizeof *old; i++)
        drop_named(&cp->edit, &page, old[i]);
    PcPage *pg = &cp->pg;
    pg->native = "NativePcControls";
    pg->box_cid = calib.cid;
    pg->text_cid = swf_max_cid(f, n) + 1;
    pg->sprite_cid = pg->text_cid + 1;
    pg->at = matrix(0, 0, PAGE_SCALE, PAGE_SCALE);
    pg->at.tx = left.m.tx, pg->at.ty = calib.m.ty;
    pg->plus_on = 1;
    pg->plus_ty = minus.m.ty + frame_dy(f, n, minus.cid) - frame_dy(f, n, plus.cid);
    cp->edit.fix_depth = slider.depth;
    cp->edit.fix = matrix(0, 0, SLIDER_SCALE, SLIDER_SCALE);
    cp->edit.fix.tx = pg->at.tx + (int32_t)(SLIDER_X * PAGE_SCALE * TWIPS) - (int32_t)(minus.m.tx * SLIDER_SCALE);
    cp->edit.fix.ty =
        pg->at.ty + (int32_t)((SENS_Y + SLIDER_DY) * PAGE_SCALE * TWIPS) - (int32_t)(minus.m.ty * SLIDER_SCALE);
    ctl_layout(pg);
    return 1;
}

static void game_layout(PcPage *pg, const SwfTag *display)
{
    static const char *const natives[] = {"tutoTxt", "btn_tutorial_check", "GPSTxt", "btn_GPS_check",
                                          "btn_reset_game"};
    char name[24];
    part(pg, "pgStatus", OPT_STATUS, PART_TEXT, DO_TEXT, LEFT_X, TOP_Y + TEXT_DY, 1, 1);
    for (int i = 0; i < OPT_TABS; i++) {
        snprintf(name, sizeof name, "pgTab%d", i);
        part(pg, name, OPT_TAB + i, PART_BOX, DO_TEXT | DO_ALPHA | DO_COLOR | DO_CLICK, LEFT_X + i * TAB_DX, TAB_Y,
             BOX_S, BOX_S);
    }
    for (int i = 0; i < OPT_ROWS; i++) {
        int y = ROW_Y + i * ROW_DY;
        snprintf(name, sizeof name, "pgLbl%d", i);
        part(pg, name, OPT_LABEL + i, PART_TEXT, DO_TEXT | DO_VISIBLE, LEFT_X, y + TEXT_DY, 1, 1);
        snprintf(name, sizeof name, "pgVal%d", i);
        part(pg, name, OPT_VALUE + i, PART_BOX, DO_TEXT | DO_ALPHA | DO_VISIBLE | DO_CLICK, BOX_X, y, VALUE_SX,
             BOX_S);
    }
    part(pg, "pgReset", OPT_RESET, PART_BOX, DO_TEXT | DO_VISIBLE | DO_CLICK, LEFT_X, BOTTOM_Y, BOX_S, BOX_S);
    part(pg, "pgPrev", OPT_PREV, PART_BOX, DO_TEXT | DO_VISIBLE | DO_CLICK, PREV_X, BOTTOM_Y, ARROW_SX, BOX_S);
    part(pg, "pgPage", OPT_PAGE, PART_TEXT, DO_TEXT, PAGE_X, BOTTOM_Y + TEXT_DY, 1, 1);
    part(pg, "pgNext", OPT_NEXT, PART_BOX, DO_TEXT | DO_VISIBLE | DO_CLICK, NEXT_X, BOTTOM_Y, ARROW_SX, BOX_S);
    for (size_t i = 0; i < sizeof natives / sizeof *natives; i++)
        if (depth_named(display, natives[i], NULL) >= 0)
            part(pg, natives[i], OPT_NATIVE, PART_SIBLING, DO_VISIBLE, 0, 0, 1, 1);
}

static int game_prepare(const uint8_t *f, size_t n, const CtlPage *cp, int display_cid, int file, PcPage *pg)
{
    SwfTag display;
    memset(pg, 0, sizeof *pg);
    if (!swf_find_def(f, n, display_cid, &display))
        return 0;
    pg->native = "NativePcGame";
    pg->box_cid = cp->pg.box_cid;
    pg->text_cid = cp->pg.text_cid;
    pg->sprite_cid = cp->pg.sprite_cid + 1;
    pg->at = matrix(0, 0, PAGE_SCALE, PAGE_SCALE);
    pg->at.tx = game_place[file][0] * TWIPS, pg->at.ty = game_place[file][1] * TWIPS;
    game_layout(pg, &display);
    return 1;
}

static void title_watch(SwfBuf *b)
{
    as_native(b, "NativePcGame", OPT_TITLE, CTL_OP_VISIBLE);
    as_store_register(b, 2);
    as_member(b, "seen");
    as_op(b, AS_EQUALS2);
    size_t same = as_if(b);
    as_push(b, "s", "this");
    as_op(b, AS_GET_VARIABLE);
    as_push(b, "sr", "seen", 2);
    as_op(b, AS_SET_MEMBER);
    as_push(b, "r", 2);
    as_op(b, AS_NOT);
    size_t off = as_if(b);
    as_member(b, "_parent");
    static const char *const path[] = {"menu_splash", "msg", "mc_txt", "txt"};
    for (size_t i = 0; i < sizeof path / sizeof *path; i++) {
        as_push(b, "s", path[i]);
        as_op(b, AS_GET_MEMBER);
    }
    as_push(b, "s", "text");
    as_native(b, "NativePcGame", OPT_TITLE, CTL_OP_TEXT);
    as_op(b, AS_SET_MEMBER);
    as_land(b, off);
    as_land(b, same);
}

static void quit_button(SwfBuf *b)
{
    as_parent_member(b, "bg");
    as_push(b, "s", "_buttonsSets");
    as_op(b, AS_GET_MEMBER);
    as_push(b, "s", "main");
    as_op(b, AS_GET_MEMBER);
    as_store_register(b, 3);
    as_push(b, "s", "length");
    as_op(b, AS_GET_MEMBER);
    as_push(b, "i", MAIN_BUTTONS);
    as_op(b, AS_EQUALS2);
    as_op(b, AS_NOT);
    size_t full = as_if(b);
    as_push(b, "ss", "pcQuit", "this");
    as_op(b, AS_GET_VARIABLE);
    as_push(b, "i", 2);
    as_op(b, AS_INIT_ARRAY);
    as_native(b, "NativePcGame", OPT_QUIT, CTL_OP_TEXT);
    as_push(b, "ii", QUIT_ICON, 3);
    as_op(b, AS_INIT_ARRAY);
    as_push(b, "irs", 1, 3, "push");
    as_op(b, AS_CALL_METHOD);
    as_op(b, AS_POP);
    as_parent_member(b, "bg");
    as_push(b, "s", "_currentMenu");
    as_op(b, AS_GET_MEMBER);
    as_push(b, "s", "main");
    as_op(b, AS_EQUALS2);
    as_op(b, AS_NOT);
    size_t away = as_if(b);
    as_push(b, "i", 0);
    as_parent_member(b, "bg");
    as_push(b, "s", "showButtons");
    as_op(b, AS_CALL_METHOD);
    as_op(b, AS_POP);
    as_land(b, away);
    as_land(b, full);
}

static void main_watch(SwfBuf *b)
{
    as_parent_member(b, "bg");
    as_push(b, "s", "_currentMenu");
    as_op(b, AS_GET_MEMBER);
    as_push(b, "s", "main");
    as_op(b, AS_EQUALS2);
    as_op(b, AS_NOT);
    size_t away = as_if(b);
    as_native(b, "NativePcGame", OPT_MAIN, CTL_OP_VISIBLE);
    as_op(b, AS_POP);
    as_land(b, away);
}

static void quit_marker(SwfBuf *b, int shown)
{
    as_parent_member(b, "quit_btn");
    as_push(b, "sb", "_visible", shown);
    as_op(b, AS_SET_MEMBER);
}

static void quit_function(SwfBuf *b)
{
    SwfBuf body = {0};
    quit_marker(&body, 1);
    as_push(&body, "i", 0);
    as_member(&body, "_parent");
    as_push(&body, "s", "release_device_btn_back");
    as_op(&body, AS_CALL_METHOD);
    as_op(&body, AS_POP);
    quit_marker(&body, 0);
    as_push(b, "s", "this");
    as_op(b, AS_GET_VARIABLE);
    as_push(b, "s", "pcQuit");
    as_function(b, &body);
    as_op(b, AS_SET_MEMBER);
    free(body.p);
}

static void root_sprite(SwfBuf *out, int cid)
{
    SwfBuf body = {0}, act = {0}, upd = {0};
    as_member(&upd, "_parent");
    as_push(&upd, "s", "btn_gameloft_live");
    as_op(&upd, AS_GET_MEMBER);
    as_store_register(&upd, 1);
    as_push(&upd, "s", "_alpha");
    as_native(&upd, "NativePcGame", OPT_LIVE, CTL_OP_VISIBLE);
    as_push(&upd, "i", 100);
    as_op(&upd, AS_MULTIPLY);
    as_op(&upd, AS_SET_MEMBER);
    as_native(&upd, "NativePcGame", OPT_LIVE, CTL_OP_VISIBLE);
    size_t skip = as_if(&upd);
    as_push(&upd, "rsb", 1, "_visible", 0);
    as_op(&upd, AS_SET_MEMBER);
    as_land(&upd, skip);
    title_watch(&upd);
    main_watch(&upd);
    quit_button(&upd);
    quit_function(&act);
    as_push(&act, "s", "this");
    as_op(&act, AS_GET_VARIABLE);
    as_push(&act, "s", "onEnterFrame");
    as_function(&act, &upd);
    as_op(&act, AS_SET_MEMBER);
    as_op(&act, AS_END);
    swf_put16(&body, (unsigned)cid);
    swf_put16(&body, 1);
    swf_tag_head(&body, SWF_DO_ACTION, act.n);
    swf_put(&body, act.p, act.n);
    body.bad |= act.bad;
    swf_tag_head(&body, SWF_SHOW_FRAME, 0);
    swf_tag_head(&body, SWF_END, 0);
    swf_tag_head(out, SWF_SPRITE, body.n);
    swf_put(out, body.p, body.n);
    out->bad |= body.bad;
    SwfMatrix m = matrix(0, 0, 1, 1);
    swf_place_new(out, ROOT_DEPTH, cid, "pcRoot", &m);
    free(upd.p);
    free(act.p);
    free(body.p);
}

static void ctl_sprite(SwfBuf *out, const SwfTag *sprite, CtlPage *cp)
{
    SwfBuf place = {0};
    swf_place_new(&place, CTL_DEPTH, cp->pg.sprite_cid, "pcControls", &cp->pg.at);
    cp->edit.insert = &place;
    sprite_rewrite(out, sprite, &cp->edit);
    free(place.p);
    rt_log("[menus] OPTIONS > CONTROLS: touch layout and wheelie switch removed (%d parts), key binding page added\n",
           cp->edit.ndrop);
}

static uint8_t *patch(const uint8_t *f, size_t n, int file, size_t *out_n)
{
    size_t start = swf_body_start(f, n);
    int display = swf_export_cid(f, n, "menu_display");
    CtlPage cp;
    PcPage gp;
    int ctl = ctl_prepare(f, n, &cp), game = ctl && display >= 0 && game_prepare(f, n, &cp, display, file, &gp);
    if (!start || !game)
        return NULL;
    SwfBuf out = {0};
    swf_put(&out, f, start);
    SwfTag t;
    size_t at = start;
    int live = file == 0;
    while (at < n && swf_tag_at(f + at, n - at, &t)) {
        int cid = t.len >= 2 ? t.body[0] | t.body[1] << 8 : -1;
        if (t.code == SWF_SHOW_FRAME && live) {
            live = 0;
            root_sprite(&out, gp.sprite_cid + 1);
            rt_log("[menus] main menu: Gameloft LIVE! button follows HIDE_GLIVE, title prompt follows the last input "
                   "device, EXIT button added\n");
            swf_tag_copy(&out, &t);
        } else if (t.code == SWF_SPRITE && cid == display) {
            SwfBuf place = {0};
            page_sprite(&out, &gp);
            swf_place_new(&place, GAME_DEPTH, gp.sprite_cid, "pcGame", &gp.at);
            display_sprite(&out, &t, &place, game_place[file][2]);
            free(place.p);
        } else if (t.code == SWF_SPRITE && cid == cp.page_cid) {
            ctl_defs(&out, &cp);
            ctl_sprite(&out, &t, &cp);
        } else {
            swf_tag_copy(&out, &t);
        }
        at += t.total;
        if (t.code == SWF_END)
            break;
    }
    if (out.bad || out.n < 8) {
        free(out.p);
        return NULL;
    }
    uint32_t len = (uint32_t)out.n;
    memcpy(out.p + 4, &len, 4);
    *out_n = out.n;
    return out.p;
}

static uint8_t *read_all(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    uint8_t *p = NULL;
    long len = fseek(f, 0, SEEK_END) ? -1 : ftell(f);
    if (len > 0 && !fseek(f, 0, SEEK_SET) && (p = malloc((size_t)len)) != NULL &&
        fread(p, 1, (size_t)len, f) != (size_t)len) {
        free(p);
        p = NULL;
    }
    fclose(f);
    *n = p ? (size_t)len : 0;
    return p;
}

static int write_all(const char *path, const uint8_t *p, size_t n)
{
    FILE *f = fopen(path, "wb");
    if (!f)
        return 0;
    int ok = fwrite(p, 1, n, f) == n;
    return fclose(f) == 0 && ok;
}

static const char *const patched[] = {"main.abc", "igm.abc"};
static char done_path[2][MAX_PATH];
static INIT_ONCE done_once[2] = {INIT_ONCE_STATIC_INIT, INIT_ONCE_STATIC_INIT};

typedef struct { int i; const char *src; } PatchJob;

static BOOL CALLBACK make_patched(INIT_ONCE *o, void *arg, void **ctx)
{
    (void)o, (void)ctx;
    const PatchJob *job = arg;
    int i = job->i;
    char dir[MAX_PATH * 2], dst[MAX_PATH * 2];
    snprintf(dir, sizeof dir, "%s" RT_SEP "menus", rt_cache_dir());
    CreateDirectoryA(dir, NULL);
    snprintf(dst, sizeof dst, "%s" RT_SEP "%s", dir, patched[i]);
    size_t n = 0, out_n = 0;
    uint8_t *f = read_all(job->src, &n), *p = f ? patch(f, n, i, &out_n) : NULL;
    if (p && strlen(dst) < sizeof done_path[i] && write_all(dst, p, out_n)) {
        snprintf(done_path[i], sizeof done_path[i], "%s", dst);
        rt_log("[menus] %s patched: %u -> %u bytes\n", patched[i], (unsigned)n, (unsigned)out_n);
    } else {
        rt_log("[menus] %s left as shipped (read %u bytes, patch %s)\n", patched[i], (unsigned)n,
               p ? "not written" : "failed");
    }
    free(f);
    free(p);
    return TRUE;
}

void game_bundle_redirect(char *path, size_t n)
{
    static const char dir[] = RT_SEP "_packRes" RT_SEP;
    size_t len = strlen(path);
    for (int i = 0; i < 2; i++) {
        size_t k = strlen(patched[i]);
        if (len < k + sizeof dir - 1 || _stricmp(path + len - k, patched[i]) ||
            _strnicmp(path + len - k - (sizeof dir - 1), dir, sizeof dir - 1))
            continue;
        PatchJob job = {i, path};
        InitOnceExecuteOnce(&done_once[i], make_patched, &job, NULL);
        if (done_path[i][0] && strlen(done_path[i]) < n)
            snprintf(path, n, "%s", done_path[i]);
        return;
    }
}
