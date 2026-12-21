#include <math.h>
#include <stdlib.h>
#include "compat.h"

#include "cursor.h"
#include "rt.h"
#include "ui.h"

#define CUR_MIN 24
#define CUR_MAX 160
#define CUR_LINES 13.8f
#define ART_HEAD 4
#define LOBES 3.0f
#define TIP_ALPHA 128
#define PI_F 3.14159265f

typedef struct {
    int w, h;
    const Uint8 *px;
} Art;

static int art_load(Art *a)
{
    HRSRC r = FindResource(NULL, TEXT("CURSOR_ART"), RT_RCDATA);
    HGLOBAL g = r ? LoadResource(NULL, r) : NULL;
    const Uint8 *p = g ? LockResource(g) : NULL;
    DWORD n = r ? SizeofResource(NULL, r) : 0;
    if (!p || n < ART_HEAD)
        return 0;
    a->w = p[0] | p[1] << 8;
    a->h = p[2] | p[3] << 8;
    a->px = p + ART_HEAD;
    return a->w > 0 && a->h > 0 && n == ART_HEAD + (DWORD)a->w * (DWORD)a->h * 4;
}

static float lanczos(float x)
{
    x = fabsf(x);
    if (x < 1e-6f)
        return 1;
    if (x >= LOBES)
        return 0;
    float p = PI_F * x;
    return LOBES * sinf(p) * sinf(p / LOBES) / (p * p);
}

static void filter(const float *line, size_t step, int n, float scale, int i, float *dst)
{
    float s = fminf(scale, 1), c = ((float)i + 0.5f) / scale - 0.5f, r = LOBES / s, total = 0;
    float acc[4] = {0};
    for (int j = (int)ceilf(c - r); j <= (int)floorf(c + r); j++) {
        float wgt = lanczos(((float)j - c) * s);
        total += wgt;
        if (j < 0 || j >= n)
            continue;
        for (int k = 0; k < 4; k++)
            acc[k] += wgt * line[(size_t)j * step + (size_t)k];
    }
    for (int k = 0; k < 4; k++)
        dst[k] = total != 0 ? acc[k] / total : 0;
}

static Uint8 alpha_at(const SDL_Surface *s, int x, int y)
{
    return ((const Uint8 *)s->pixels)[(size_t)y * (size_t)s->pitch + 4 * (size_t)x + 3];
}

static void tip(const SDL_Surface *s, int *hx, int *hy)
{
    int best = s->w + s->h, n = 0;
    for (int y = 0; y < s->h; y++)
        for (int x = 0; x < s->w; x++)
            if (alpha_at(s, x, y) >= TIP_ALPHA && x + y <= best) {
                n = x + y < best ? 1 : n + 1;
                best = x + y;
            }
    for (int y = 0, k = 0; y < s->h; y++) {
        int x = best - y;
        if (x >= 0 && x < s->w && alpha_at(s, x, y) >= TIP_ALPHA && k++ == n / 2) {
            *hx = x;
            *hy = y;
            return;
        }
    }
}

static SDL_Cursor *build(const Art *a, int size, int *ow, int *hx, int *hy)
{
    SDL_Cursor *cur = NULL;
    SDL_Surface *s = NULL;
    int w = (int)fmaxf(roundf((float)a->w * (float)size / (float)a->h), 1), h = size;
    float *src = malloc((size_t)a->w * (size_t)a->h * 4 * sizeof *src);
    float *tmp = malloc((size_t)w * (size_t)a->h * 4 * sizeof *tmp);
    float *out = malloc((size_t)w * (size_t)h * 4 * sizeof *out);
    if (!src || !tmp || !out)
        goto cleanup;
    for (size_t i = 0; i < (size_t)a->w * (size_t)a->h; i++) {
        float al = a->px[i * 4 + 3] / 255.0f;
        for (size_t k = 0; k < 3; k++)
            src[i * 4 + k] = a->px[i * 4 + k] / 255.0f * al;
        src[i * 4 + 3] = al;
    }
    for (int y = 0; y < a->h; y++)
        for (int x = 0; x < w; x++)
            filter(src + (size_t)y * (size_t)a->w * 4, 4, a->w, (float)w / (float)a->w, x,
                   tmp + ((size_t)y * (size_t)w + (size_t)x) * 4);
    for (int x = 0; x < w; x++)
        for (int y = 0; y < h; y++)
            filter(tmp + (size_t)x * 4, (size_t)w * 4, a->h, (float)h / (float)a->h, y,
                   out + ((size_t)y * (size_t)w + (size_t)x) * 4);
    s = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_RGBA32);
    if (!s)
        goto cleanup;
    for (int y = 0; y < h; y++) {
        Uint8 *row = (Uint8 *)s->pixels + (size_t)y * (size_t)s->pitch;
        for (int x = 0; x < w; x++) {
            const float *p = out + ((size_t)y * (size_t)w + (size_t)x) * 4;
            float al = fminf(fmaxf(p[3], 0), 1);
            for (int k = 0; k < 3; k++)
                row[4 * x + k] = (Uint8)lroundf(al > 0 ? fminf(fmaxf(p[k], 0), al) / al * 255 : 0);
            row[4 * x + 3] = (Uint8)lroundf(al * 255);
        }
    }
    tip(s, hx, hy);
    *ow = w;
    cur = SDL_CreateColorCursor(s, *hx, *hy);
cleanup:
    SDL_DestroySurface(s);
    free(out);
    free(tmp);
    free(src);
    return cur;
}

void cursor_tick(void)
{
    static SDL_Cursor *cur;
    static Art art;
    static int size_now, failed;
    int w = 0, h = 0, cw = 0, hx = 0, hy = 0;
    if (failed || !ui_window || !SDL_GetWindowSizeInPixels(ui_window, &w, &h) || h <= 0)
        return;
    if (!art.px && !art_load(&art)) {
        rt_log("[cursor] custom cursor off: no CURSOR_ART resource\n");
        failed = 1;
        return;
    }
    float scale = SDL_GetWindowDisplayScale(ui_window);
    float want = fmaxf((float)h / CUR_LINES, CUR_MIN * (scale > 0 ? scale : 1));
    int size = (int)fminf(fmaxf(roundf(want), CUR_MIN), CUR_MAX);
    if (size == size_now)
        return;
    SDL_Cursor *c = build(&art, size, &cw, &hx, &hy);
    if (!c) {
        rt_log("[cursor] custom cursor off: %s\n", SDL_GetError());
        failed = 1;
        return;
    }
    SDL_SetCursor(c);
    if (cur)
        SDL_DestroyCursor(cur);
    cur = c;
    size_now = size;
    rt_log("[cursor] %dx%d pixels, hotspot %d,%d\n", cw, size, hx, hy);
}
