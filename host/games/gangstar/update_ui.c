#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "compat.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>

#include "canvas.h"
#include "game_hooks.h"
#include "notes.h"
#include "ns.h"
#include "options.h"
#include "pvrtc.h"
#include "rt.h"
#include "ui.h"
#include "update.h"

#define REF_W 1280.0f
#define REF_H 720.0f
#define CARD_W 940
#define CARD_H 640
#define BANNER_H 58
#define ART_Y 59
#define ART_H 167
#define BODY_X 34
#define BODY_Y 240
#define BODY_W 862
#define BODY_H 276
#define BAR_X 906
#define BAR_W 4
#define FADE_H 14
#define FOOT_Y 524
#define FOOT_END 630
#define STATUS_Y 534
#define PROG_Y 558
#define PROG_H 10
#define BTN_Y 580
#define BTN_H 40
#define NBTN 2
#define BODY_CAP 8192
#define LINE_STEP 40
#define WHEEL_STEP 60
#define RESTART_FRAMES 20
#define REPEAT_FIRST_MS 350
#define REPEAT_MS 60
#define PANEL_ALPHA 0.94f
#define DIM_ALPHA 0.6f
#define SHADOW_ALPHA 0.45f
#define SPLASH_FILE "/_packIos/ipad3/splash.bmp"
#define SPLASH_SIDE 2048u
#define SPLASH_MID 698u
#define SPLASH_BAND (SPLASH_SIDE * ART_H / CARD_W)

static const int btn_x[NBTN] = {220, 480}, btn_w[NBTN] = {240, 240};

static Canvas chrome, card, body;
static u8 *art;
static u32 art_w, art_h;
static int art_tried, open_now, done, free_pending, focus, drag, drag_off;
static int cw, ch, up0, up1, max_scroll, restart_wait, pad_dir_now;
static float s, scroll;
static unsigned pad_prev;
static Uint64 repeat_at;
static GLuint tex;
static char foot_key[320];

static int sc(float v) { return (int)lrintf(v * s); }

static void art_load(void)
{
    if (art_tried)
        return;
    art_tried = 1;
    char path[MAX_PATH];
    u32 n = 0;
    snprintf(path, sizeof path, "%s" SPLASH_FILE, rt_guest_bundle);
    u8 *file = rt_read_file(path, &n), *px = NULL;
    PvrImage im;
    if (pvr_read(file, n, &im) && im.fmt == PVR_PVRTC4 && im.w == SPLASH_SIDE && im.h == SPLASH_SIDE)
        px = pvrtc_rgba(im.data, im.size, 0, SPLASH_SIDE, SPLASH_SIDE);
    free(file);
    if (px && (art = malloc((size_t)SPLASH_SIDE * SPLASH_BAND * 4))) {
        memcpy(art, px + (size_t)(SPLASH_MID - SPLASH_BAND / 2) * SPLASH_SIDE * 4,
               (size_t)SPLASH_SIDE * SPLASH_BAND * 4);
        art_w = SPLASH_SIDE, art_h = SPLASH_BAND;
    }
    free(px);
    if (!art)
        rt_log("[update] no banner art from " SPLASH_FILE " in the game: the patch notes use a plain backdrop\n");
}

static float smooth(float e0, float e1, float v)
{
    float t = (v - e0) / (e1 - e0);
    t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
    return t * t * (3.0f - 2.0f * t);
}

static void art_strip(Canvas *c, int y0, int h)
{
    int w = c->w;
    float k = art ? fmaxf((float)w / art_w, (float)h / art_h) : 1.0f;
    float ox = art ? (art_w - w / k) / 2 : 0, oy = art ? (art_h - h / k) / 2 : 0;
    for (int y = 0; y < h && y0 + y < c->h; y++) {
        float v = (float)y / h;
        for (int x = 0; x < w; x++) {
            uint8_t *d = c->px + ((size_t)(y0 + y) * w + x) * 4;
            if (art) {
                float sx = ox + (x + 0.5f) / k - 0.5f, sy = oy + (y + 0.5f) / k - 0.5f;
                sx = sx < 0 ? 0 : sx > art_w - 1.001f ? art_w - 1.001f : sx;
                sy = sy < 0 ? 0 : sy > art_h - 1.001f ? art_h - 1.001f : sy;
                int ix = (int)sx, iy = (int)sy;
                float fx = sx - ix, fy = sy - iy;
                const u8 *p = art + ((size_t)iy * art_w + ix) * 4, *q = p + (size_t)art_w * 4;
                for (int c3 = 0; c3 < 3; c3++)
                    d[c3] = (uint8_t)lrintf((p[c3] * (1 - fx) + p[c3 + 4] * fx) * (1 - fy) +
                                            (q[c3] * (1 - fx) + q[c3 + 4] * fx) * fy);
            } else {
                uint32_t col = cv_mix(OLIVE, CHARCOAL, 0.35f + 0.65f * v);
                d[0] = (uint8_t)(col >> 16);
                d[1] = (uint8_t)(col >> 8);
                d[2] = (uint8_t)col;
            }
            d[3] = 255;
            float av = 0.12f + 0.88f * smooth(0.3f, 1.0f, v), al = 0.8f * (1.0f - smooth(0.0f, 0.55f, (float)x / w));
            cv_blend(d, CHARCOAL, 1.0f - (1.0f - av) * (1.0f - al));
        }
    }
}

static void build_chrome(Canvas *c)
{
    const Release *r = update_release();
    char line[96];
    int t = sc(3) > 2 ? sc(3) : 2, in = sc(7);
    cv_fill(c, 0, 0, c->w, c->h, CHARCOAL, PANEL_ALPHA);
    art_strip(c, sc(ART_Y), sc(ART_H));
    cv_fill(c, 0, 0, c->w, sc(BANNER_H), OLIVE, 1.0f);
    for (int y = 0; y < sc(BANNER_H); y++)
        cv_fill(c, 0, y, c->w, y + 1, CHAR_DEEP, 0.35f * y / sc(BANNER_H));
    cv_fill(c, 0, sc(BANNER_H), c->w, sc(BANNER_H) + 1, LIME, 0.8f);
    snprintf(line, sizeof line, "%s  ->  %s", PORT_VERSION, r->tag);
    cv_text_mid(c, sc(28), sc(BANNER_H) / 2, line, 26 * s, FONT_DISPLAY, BONE, 1.0f);
    int w = cv_text_w(r->info, (int)strlen(r->info), 14 * s, FONT_BOLD);
    cv_text_mid(c, sc(CARD_W - 28) - w, sc(BANNER_H) / 2, r->info, 14 * s, FONT_BOLD, GOLD, 0.95f);
    cv_text_mid(c, sc(BODY_X), sc(ART_Y + 92), "UPDATE AVAILABLE", 13 * s, FONT_BOLD, GOLD, 1.0f);
    cv_text_mid(c, sc(BODY_X) + sc(2), sc(ART_Y + 128) + sc(2), "PATCH NOTES", 42 * s, FONT_DISPLAY, CHAR_DEEP, 0.7f);
    cv_text_mid(c, sc(BODY_X), sc(ART_Y + 128), "PATCH NOTES", 42 * s, FONT_DISPLAY, BONE, 1.0f);
    cv_fill(c, sc(BODY_X), sc(ART_Y + 156), sc(BODY_X + 72), sc(ART_Y + 160), GOLD, 1.0f);
    cv_fill(c, sc(BODY_X), sc(FOOT_Y), sc(BAR_X + BAR_W), sc(FOOT_Y) + 1, LIME, 0.2f);
    cv_outline(c, 0, 0, c->w, c->h, t, MOSS, 1.0f);
    cv_outline(c, in, in, c->w - in, c->h - in, 1, LIME, 0.45f);
}

static int enabled(int b, int ph)
{
    if (ph == UP_DOWNLOADING)
        return b == 1;
    return ph == UP_READY || ph == UP_FAILED || ph == UP_CANCELLED;
}

static void btn_rect(int b, int *x0, int *y0, int *x1, int *y1)
{
    *x0 = sc(btn_x[b]);
    *y0 = sc(BTN_Y);
    *x1 = sc(btn_x[b] + btn_w[b]);
    *y1 = sc(BTN_Y + BTN_H);
}

static void button(Canvas *c, int b, const char *label, int on, int focused)
{
    int x0, y0, x1, y1, primary = b == 0, lit = focused && on, t2 = sc(2) > 1 ? sc(2) : 1;
    btn_rect(b, &x0, &y0, &x1, &y1);
    float a = on ? 1.0f : 0.4f;
    if (lit)
        for (int r = 3; r >= 1; r--)
            cv_outline(c, x0 - sc(2 * r), y0 - sc(2 * r), x1 + sc(2 * r), y1 + sc(2 * r), t2, GOLD, 0.5f / r);
    cv_fill(c, x0, y0, x1, y1, primary ? GOLD : CHAR_DEEP, primary ? a : 0.7f * a);
    if (primary)
        for (int y = y0; y < y1; y++)
            cv_fill(c, x0, y, x1, y + 1, AMBER, 0.6f * (y - y0) / (y1 - y0) * a);
    cv_outline(c, x0, y0, x1, y1, lit ? t2 : 1, primary ? CHAR_DEEP : lit ? GOLD : MOSS, a);
    if (primary)
        cv_outline(c, x0 + sc(4), y0 + sc(4), x1 - sc(4), y1 - sc(4), 1, BONE, 0.45f * a);
    else
        cv_outline(c, x0 + sc(3), y0 + sc(3), x1 - sc(3), y1 - sc(3), 1, LIME, 0.3f * a);
    float em = 19 * s;
    int w = cv_text_w(label, (int)strlen(label), em, FONT_DISPLAY);
    cv_text_mid(c, (x0 + x1 - w) / 2, (y0 + y1) / 2, label, em, FONT_DISPLAY, primary ? CHAR_DEEP : BONE, a);
}

static void steps(Canvas *c, int ph)
{
    static const char *const name[4] = {"DOWNLOAD", "VERIFY SHA-256", "EXTRACT", "RESTART"};
    int cur = ph == UP_DOWNLOADING ? 0 : ph == UP_VERIFYING ? 1 : ph == UP_EXTRACTING ? 2 : 3;
    float em = 11 * s;
    int x = sc(BAR_X + BAR_W), gap = sc(18);
    for (int i = 3; i >= 0; i--) {
        int w = cv_text_w(name[i], (int)strlen(name[i]), em, FONT_BOLD);
        x -= w;
        cv_text_mid(c, x, sc(STATUS_Y + 8), name[i], em, FONT_BOLD, i == cur ? GOLD : i < cur ? BONE : SAGE,
                    i == cur ? 1.0f : i < cur ? 0.8f : 0.4f);
        x -= gap;
    }
}

static void foot_state(int ph, char *status, size_t n, float *frac, uint32_t *col)
{
    long got = 0, total = 0;
    *frac = -1.0f;
    *col = SAGE;
    switch (ph) {
    case UP_DOWNLOADING:
        update_progress(&got, &total);
        if (total > 0) {
            snprintf(status, n, "Downloading   %.1f / %.1f MB", got / 1048576.0, total / 1048576.0);
            *frac = got >= total ? 1.0f : (float)got / (float)total;
        } else {
            snprintf(status, n, "Downloading   %.1f MB", got / 1048576.0);
            *frac = 0.0f;
        }
        return;
    case UP_VERIFYING:
        snprintf(status, n, "Verifying SHA-256");
        *frac = 1.0f;
        return;
    case UP_EXTRACTING:
        snprintf(status, n, "Extracting");
        *frac = 1.0f;
        return;
    case UP_STAGED:
        snprintf(status, n, "Restarting");
        *frac = 1.0f;
        return;
    case UP_FAILED:
        snprintf(status, n, "Update failed: %s", update_error());
        *col = GOLD;
        return;
    case UP_CANCELLED:
        snprintf(status, n, "Download cancelled");
        *col = GOLD;
        return;
    default:
        if (update_note()[0]) {
            snprintf(status, n, "%s", update_note());
            *col = GOLD;
        } else
            snprintf(status, n, "Wheel, arrows or D-pad: scroll    Enter or A: choose    Esc or B: later");
    }
}

static void mark(int y0, int y1)
{
    if (up1 < 0)
        return;
    if (up1 <= up0) {
        up0 = y0;
        up1 = y1;
        return;
    }
    up0 = y0 < up0 ? y0 : up0;
    up1 = y1 > up1 ? y1 : up1;
}

static void restore_rows(int y0, int y1)
{
    y0 = y0 < 0 ? 0 : y0;
    y1 = y1 > card.h ? card.h : y1;
    if (y1 > y0)
        memcpy(card.px + (size_t)y0 * card.w * 4, chrome.px + (size_t)y0 * card.w * 4, (size_t)(y1 - y0) * card.w * 4);
}

static void thumb(int *t0, int *t1)
{
    int vh = sc(BODY_H), th = body.h > vh ? vh * vh / body.h : vh;
    th = th < sc(30) ? sc(30) : th;
    *t0 = sc(BODY_Y) + (max_scroll > 0 ? (int)lrintf((vh - th) * scroll / max_scroll) : 0);
    *t1 = *t0 + th;
}

static void compose_body(void)
{
    int y0 = sc(BODY_Y), vh = sc(BODY_H), x0 = sc(BODY_X), off = (int)lrintf(scroll), fade = sc(FADE_H);
    restore_rows(y0, y0 + vh);
    for (int y = 0; y < vh && off + y < body.h && y0 + y < card.h; y++) {
        float f = 1.0f;
        if (off > 0 && y < fade)
            f = (float)y / fade;
        if (off < max_scroll && vh - y < fade)
            f = fminf(f, (float)(vh - y) / fade);
        const uint8_t *p = body.px + (size_t)(off + y) * body.w * 4;
        uint8_t *d = card.px + ((size_t)(y0 + y) * card.w + x0) * 4;
        for (int x = 0; x < body.w && x0 + x < card.w; x++)
            if (p[x * 4 + 3])
                cv_blend(d + x * 4, (uint32_t)p[x * 4] << 16 | (uint32_t)p[x * 4 + 1] << 8 | p[x * 4 + 2],
                         p[x * 4 + 3] / 255.0f * f);
    }
    if (max_scroll > 0) {
        int t0, t1;
        thumb(&t0, &t1);
        cv_fill(&card, sc(BAR_X), y0, sc(BAR_X + BAR_W), y0 + vh, SAGE, 0.14f);
        cv_fill(&card, sc(BAR_X), t0, sc(BAR_X + BAR_W), t1, GOLD, drag ? 1.0f : 0.85f);
    }
    mark(y0, y0 + vh);
}

static void compose_footer(int ph, int force)
{
    char status[200], key[320];
    float frac;
    uint32_t col;
    foot_state(ph, status, sizeof status, &frac, &col);
    int busy = ph == UP_DOWNLOADING || ph == UP_VERIFYING || ph == UP_EXTRACTING || ph == UP_STAGED;
    int barw = frac >= 0 ? (int)lrintf(frac * (sc(BAR_X + BAR_W) - sc(BODY_X))) : -1;
    snprintf(key, sizeof key, "%d|%d|%d|%s", ph, focus, barw, status);
    if (!force && !strcmp(key, foot_key))
        return;
    snprintf(foot_key, sizeof foot_key, "%s", key);
    restore_rows(sc(FOOT_Y) + 1, sc(FOOT_END));
    cv_text_mid(&card, sc(BODY_X), sc(STATUS_Y + 8), status, 13 * s, ph == UP_FAILED ? FONT_BOLD : FONT_TEXT, col, 1.0f);
    if (busy)
        steps(&card, ph);
    if (barw >= 0) {
        int x0 = sc(BODY_X), x1 = sc(BAR_X + BAR_W), y0 = sc(PROG_Y), y1 = sc(PROG_Y + PROG_H);
        cv_fill(&card, x0, y0, x1, y1, CHAR_DEEP, 1.0f);
        for (int x = 0; x < barw; x++)
            cv_fill(&card, x0 + x, y0, x0 + x + 1, y1, cv_mix(MOSS, GOLD, (float)x / (x1 - x0)), 1.0f);
        cv_fill(&card, x0, y0, x0 + barw, y0 + (y1 - y0) / 2, BONE, 0.18f);
        cv_outline(&card, x0, y0, x1, y1, 1, OLIVE, 0.9f);
    }
    button(&card, 0, ph == UP_FAILED ? "TRY AGAIN" : "UPDATE NOW", enabled(0, ph), focus == 0);
    button(&card, 1, ph == UP_DOWNLOADING ? "CANCEL" : "LATER", enabled(1, ph), focus == 1);
    mark(sc(FOOT_Y), sc(FOOT_END));
}

static void set_scroll(float v)
{
    v = v < 0 ? 0 : v > max_scroll ? (float)max_scroll : v;
    if ((int)lrintf(v) != (int)lrintf(scroll)) {
        scroll = v;
        compose_body();
    }
    scroll = v;
}

static int build(int W, int H)
{
    float old = s;
    s = fminf(W / REF_W, H / REF_H);
    s = s < 0.5f ? 0.5f : s;
    cv_free(&chrome);
    cv_free(&card);
    cv_free(&body);
    if (!cv_new(&chrome, sc(CARD_W), sc(CARD_H)) || !cv_new(&card, chrome.w, chrome.h))
        return 0;
    art_load();
    build_chrome(&chrome);
    memcpy(card.px, chrome.px, (size_t)card.w * card.h * 4);
    const char *md = update_release()->body ? update_release()->body : "";
    int h = notes_layout(md, NULL, s, sc(BODY_W));
    h = h < 1 ? 1 : h > BODY_CAP ? BODY_CAP : h;
    if (!cv_new(&body, sc(BODY_W), h))
        return 0;
    notes_layout(md, &body, s, sc(BODY_W));
    max_scroll = body.h > sc(BODY_H) ? body.h - sc(BODY_H) : 0;
    scroll = old > 0 ? scroll * s / old : 0;
    scroll = scroll > max_scroll ? (float)max_scroll : scroll;
    cw = W;
    ch = H;
    compose_body();
    compose_footer(update_poll(), 1);
    up0 = 0;
    up1 = -1;
    return 1;
}

static void close_ui(void)
{
    open_now = 0;
    done = 1;
    free_pending = 1;
    drag = 0;
    rt_log("[update] patch notes closed\n");
}

static void act(int b)
{
    int ph = update_poll();
    if (!enabled(b, ph))
        return;
    if (b == 0) {
        update_begin();
        focus = 1;
    } else if (ph == UP_DOWNLOADING)
        update_cancel();
    else
        close_ui();
}

static void focus_step(int d)
{
    int ph = update_poll();
    for (int k = 1; k <= NBTN; k++) {
        int b = ((focus + d * k) % NBTN + NBTN) % NBTN;
        if (enabled(b, ph)) {
            focus = b;
            return;
        }
    }
}

static int hit_button(float x, float y)
{
    int ph = update_poll();
    for (int b = 0; b < NBTN; b++) {
        int x0, y0, x1, y1;
        btn_rect(b, &x0, &y0, &x1, &y1);
        if (x >= x0 && x < x1 && y >= y0 && y < y1 && enabled(b, ph))
            return b;
    }
    return -1;
}

static void to_card(float wx, float wy, float *x, float *y)
{
    float d = SDL_GetWindowPixelDensity(ui_window);
    d = d > 0.0f ? d : 1.0f;
    *x = wx * d - (float)((cw - card.w) / 2);
    *y = wy * d - (float)((ch - card.h) / 2);
}

static void drag_to(float y)
{
    int t0, t1, vh = sc(BODY_H);
    thumb(&t0, &t1);
    int room = vh - (t1 - t0);
    if (room > 0)
        set_scroll((y - drag_off - sc(BODY_Y)) * max_scroll / room);
}

static void key(const SDL_KeyboardEvent *k)
{
    float page = sc(BODY_H) * 0.9f;
    switch (k->scancode) {
    case SDL_SCANCODE_UP: set_scroll(scroll - sc(LINE_STEP)); break;
    case SDL_SCANCODE_DOWN: set_scroll(scroll + sc(LINE_STEP)); break;
    case SDL_SCANCODE_PAGEUP: set_scroll(scroll - page); break;
    case SDL_SCANCODE_PAGEDOWN: set_scroll(scroll + page); break;
    case SDL_SCANCODE_HOME: set_scroll(0); break;
    case SDL_SCANCODE_END: set_scroll((float)max_scroll); break;
    case SDL_SCANCODE_LEFT: focus_step(-1); break;
    case SDL_SCANCODE_RIGHT: focus_step(1); break;
    case SDL_SCANCODE_TAB: focus_step(k->mod & SDL_KMOD_SHIFT ? -1 : 1); break;
    case SDL_SCANCODE_RETURN:
    case SDL_SCANCODE_KP_ENTER:
    case SDL_SCANCODE_SPACE: act(focus); break;
    case SDL_SCANCODE_ESCAPE: act(1); break;
    default: break;
    }
}

int update_ui_event(const SDL_Event *e)
{
    if (!open_now || !cw)
        return 0;
    float x, y;
    switch (e->type) {
    case SDL_EVENT_KEY_DOWN:
        if (!e->key.repeat || e->key.scancode == SDL_SCANCODE_UP || e->key.scancode == SDL_SCANCODE_DOWN ||
            e->key.scancode == SDL_SCANCODE_PAGEUP || e->key.scancode == SDL_SCANCODE_PAGEDOWN)
            key(&e->key);
        return 1;
    case SDL_EVENT_MOUSE_MOTION: {
        to_card(e->motion.x, e->motion.y, &x, &y);
        if (drag)
            drag_to(y);
        int b = hit_button(x, y);
        if (b >= 0)
            focus = b;
        return 1;
    }
    case SDL_EVENT_MOUSE_BUTTON_DOWN: {
        if (e->button.button != SDL_BUTTON_LEFT)
            return 1;
        to_card(e->button.x, e->button.y, &x, &y);
        int b = hit_button(x, y), t0, t1;
        thumb(&t0, &t1);
        if (b >= 0) {
            focus = b;
            act(b);
        } else if (max_scroll > 0 && x >= sc(BAR_X - 6) && x < sc(BAR_X + BAR_W + 6) && y >= sc(BODY_Y) &&
                   y < sc(BODY_Y + BODY_H)) {
            if (y >= t0 && y < t1) {
                drag = 1;
                drag_off = (int)y - t0;
            } else
                set_scroll(scroll + (y < t0 ? -1.0f : 1.0f) * sc(BODY_H) * 0.9f);
        }
        return 1;
    }
    case SDL_EVENT_MOUSE_BUTTON_UP:
        drag = 0;
        return 1;
    case SDL_EVENT_MOUSE_WHEEL: {
        float d = e->wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -e->wheel.y : e->wheel.y;
        set_scroll(scroll - d * sc(WHEEL_STEP));
        return 1;
    }
    default:
        return 0;
    }
}

static void pad_tick(int dir, unsigned buttons)
{
    Uint64 now = SDL_GetTicks();
    int fire = 0;
    if (dir != pad_dir_now) {
        pad_dir_now = dir;
        repeat_at = now + REPEAT_FIRST_MS;
        fire = dir;
    } else if ((dir == UPAD_UP || dir == UPAD_DOWN) && now >= repeat_at) {
        repeat_at = now + REPEAT_MS;
        fire = dir;
    }
    if (fire == UPAD_UP || fire == UPAD_DOWN)
        set_scroll(scroll + (fire == UPAD_UP ? -1.0f : 1.0f) * sc(LINE_STEP));
    else if (fire)
        focus_step(fire == UPAD_LEFT ? -1 : 1);
    unsigned press = buttons & ~pad_prev;
    pad_prev = buttons;
    if (press & UPAD_A)
        act(focus);
    else if (press & UPAD_B)
        act(1);
}

static void release_all(void)
{
    if (tex)
        glDeleteTextures(1, &tex);
    tex = 0;
    cv_free(&chrome);
    cv_free(&card);
    cv_free(&body);
    free(art);
    art = NULL;
    art_tried = 0;
    free_pending = 0;
}

static void quad(int W, int H, float x0, float y0, float x1, float y1)
{
    float l = 2 * x0 / W - 1, r = 2 * x1 / W - 1, t = 1 - 2 * y0 / H, b = 1 - 2 * y1 / H;
    glBegin(GL_QUADS);
    glTexCoord2f(0, 0), glVertex2f(l, t);
    glTexCoord2f(1, 0), glVertex2f(r, t);
    glTexCoord2f(1, 1), glVertex2f(r, b);
    glTexCoord2f(0, 1), glVertex2f(l, b);
    glEnd();
}

void game_overlay(int W, int H)
{
    if (!open_now) {
        if (free_pending)
            release_all();
        return;
    }
    if (W <= 0 || H <= 0)
        return;
    if ((W != cw || H != ch) && !build(W, H)) {
        rt_log("[update] no memory for the patch notes at %dx%d\n", W, H);
        close_ui();
        return;
    }
    compose_footer(update_poll(), 0);
    if (!tex) {
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        up0 = 0;
        up1 = -1;
    }
    glBindTexture(GL_TEXTURE_2D, tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    if (up1 < 0) {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, card.w, card.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, card.px);
        up0 = up1 = 0;
    } else if (up1 > up0) {
        int y0 = up0 < 0 ? 0 : up0, y1 = up1 > card.h ? card.h : up1;
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, y0, card.w, y1 - y0, GL_RGBA, GL_UNSIGNED_BYTE,
                        card.px + (size_t)y0 * card.w * 4);
        up0 = up1 = 0;
    }
    glViewport(0, 0, W, H);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_TEXTURE_2D);
    glColor4f(0, 0, 0, DIM_ALPHA);
    quad(W, H, 0, 0, (float)W, (float)H);
    float cx = (float)((W - card.w) / 2), cy = (float)((H - card.h) / 2);
    glColor4f(0, 0, 0, SHADOW_ALPHA);
    quad(W, H, cx + sc(6), cy + sc(8), cx + card.w + sc(6), cy + card.h + sc(8));
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glColor4f(1, 1, 1, 1);
    quad(W, H, cx, cy, cx + card.w, cy + card.h);
    glDisable(GL_BLEND);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
}

static void open_ui(unsigned buttons)
{
    open_now = 1;
    focus = 0;
    scroll = 0;
    s = 0;
    cw = ch = 0;
    foot_key[0] = 0;
    pad_dir_now = 0;
    pad_prev = buttons;
    rt_log("[update] patch notes for %s shown on the main menu\n", update_release()->tag);
}

int update_ui_tick(int pad_dir, unsigned pad_buttons)
{
    int ph = update_poll();
    if (!open_now) {
        if (!done && ph == UP_READY && options_main_menu())
            open_ui(pad_buttons);
        return open_now;
    }
    if (!cw)
        return 1;
    pad_tick(pad_dir, pad_buttons);
    if (!open_now)
        return 0;
    ph = update_poll();
    if (ph != UP_STAGED)
        restart_wait = 0;
    else if (++restart_wait == RESTART_FRAMES)
        update_install();
    if (!enabled(focus, update_poll()))
        focus_step(1);
    return 1;
}
