#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "compat.h"

#include "canvas.h"

#define FONT_CACHE 16

static wchar_t *to_wide(const char *s, int len, int *wn)
{
    wchar_t *w = malloc(((size_t)len + 1) * sizeof *w);
    if (!w)
        return NULL;
    *wn = len ? MultiByteToWideChar(CP_UTF8, 0, s, len, w, len) : 0;
    return w;
}

static HFONT font_get(float em, int font)
{
    static struct {
        int px, font;
        HFONT f;
    } cache[FONT_CACHE];
    static unsigned next;
    int px = (int)lrintf(em);
    for (int i = 0; i < FONT_CACHE; i++)
        if (cache[i].f && cache[i].px == px && cache[i].font == font)
            return cache[i].f;
    HFONT f = CreateFontW(-px, 0, 0, 0, font == FONT_BOLD ? FW_BOLD : FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS,
                          CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS,
                          font == FONT_DISPLAY ? L"Impact" : L"Arial");
    if (!f)
        return NULL;
    unsigned slot = next++ % FONT_CACHE;
    if (cache[slot].f)
        DeleteObject(cache[slot].f);
    cache[slot].px = px;
    cache[slot].font = font;
    cache[slot].f = f;
    return f;
}

static uint8_t *raster(const char *s, int len, float em, int font, int bw, int bh)
{
    BITMAPINFO bi = {{sizeof(BITMAPINFOHEADER), bw, -bh, 1, 32, BI_RGB, 0, 0, 0, 0, 0}, {{0, 0, 0, 0}}};
    void *bits = NULL;
    int wn = 0;
    wchar_t *w = to_wide(s, len, &wn);
    HDC dc = w ? CreateCompatibleDC(NULL) : NULL;
    HBITMAP bm = dc ? CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0) : NULL;
    uint8_t *cov = bm ? malloc((size_t)bw * bh) : NULL;
    if (!cov)
        goto done;
    HGDIOBJ obm = SelectObject(dc, bm);
    HGDIOBJ of = SelectObject(dc, font_get(em, font));
    SetTextColor(dc, RGB(255, 255, 255));
    SetBkMode(dc, TRANSPARENT);
    TextOutW(dc, (int)(em / 2), (int)(em / 2), w, wn);
    GdiFlush();
    const uint8_t *p = bits;
    for (size_t i = 0; i < (size_t)bw * bh; i++)
        cov[i] = p[i * 4 + 1];
    SelectObject(dc, of);
    SelectObject(dc, obm);
done:
    if (bm)
        DeleteObject(bm);
    if (dc)
        DeleteDC(dc);
    free(w);
    return cov;
}

static int width(const char *s, int len, float em, int font)
{
    int wn = 0;
    SIZE sz = {0, 0};
    wchar_t *w = to_wide(s, len, &wn);
    HDC dc = w ? CreateCompatibleDC(NULL) : NULL;
    if (dc) {
        HGDIOBJ of = SelectObject(dc, font_get(em, font));
        GetTextExtentPoint32W(dc, w, wn, &sz);
        SelectObject(dc, of);
        DeleteDC(dc);
    }
    free(w);
    return (int)sz.cx;
}

void cv_blend(uint8_t *d, uint32_t rgb, float a)
{
    if (a <= 0.0f)
        return;
    if (a > 1.0f)
        a = 1.0f;
    float oa = a + d[3] / 255.0f * (1.0f - a), k = a / oa;
    d[0] = (uint8_t)lrintf(d[0] + ((float)(rgb >> 16 & 255) - d[0]) * k);
    d[1] = (uint8_t)lrintf(d[1] + ((float)(rgb >> 8 & 255) - d[1]) * k);
    d[2] = (uint8_t)lrintf(d[2] + ((float)(rgb & 255) - d[2]) * k);
    d[3] = (uint8_t)lrintf(oa * 255.0f);
}

int cv_new(Canvas *c, int w, int h)
{
    c->px = w > 0 && h > 0 && (size_t)w <= SIZE_MAX / 4 / (size_t)h ? calloc((size_t)w * h, 4) : NULL;
    c->w = c->px ? w : 0;
    c->h = c->px ? h : 0;
    return c->px != NULL;
}

void cv_free(Canvas *c)
{
    free(c->px);
    memset(c, 0, sizeof *c);
}

void cv_fill(Canvas *c, int x0, int y0, int x1, int y1, uint32_t rgb, float a)
{
    if (!c)
        return;
    x0 = x0 < 0 ? 0 : x0;
    y0 = y0 < 0 ? 0 : y0;
    x1 = x1 > c->w ? c->w : x1;
    y1 = y1 > c->h ? c->h : y1;
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++)
            cv_blend(c->px + ((size_t)y * c->w + x) * 4, rgb, a);
}

void cv_outline(Canvas *c, int x0, int y0, int x1, int y1, int t, uint32_t rgb, float a)
{
    cv_fill(c, x0, y0, x1, y0 + t, rgb, a);
    cv_fill(c, x0, y1 - t, x1, y1, rgb, a);
    cv_fill(c, x0, y0 + t, x0 + t, y1 - t, rgb, a);
    cv_fill(c, x1 - t, y0 + t, x1, y1 - t, rgb, a);
}

int cv_text_w(const char *s, int n, float em, int font) { return n > 0 ? width(s, n, em, font) : 0; }

void cv_text(Canvas *c, int tx, int top, const char *s, int n, float em, int font, uint32_t rgb, float a)
{
    if (!c || n <= 0)
        return;
    int pad = (int)(em / 2), bw = cv_text_w(s, n, em, font) + 2 * pad + (int)em, bh = (int)(em * 2) + 2;
    uint8_t *cov = raster(s, n, em, font, bw, bh);
    if (!cov)
        return;
    for (int y = 0; y < bh; y++) {
        int cy = top - pad + y;
        if (cy < 0 || cy >= c->h)
            continue;
        for (int x = 0; x < bw; x++) {
            int cx = tx - pad + x;
            uint8_t v = cov[(size_t)y * bw + x];
            if (v && cx >= 0 && cx < c->w)
                cv_blend(c->px + ((size_t)cy * c->w + cx) * 4, rgb, a * v / 255.0f);
        }
    }
    free(cov);
}

static int cap_top(int mid, float em) { return mid - (int)lrintf(0.55f * em); }

void cv_text_mid(Canvas *c, int tx, int mid, const char *s, float em, int font, uint32_t rgb, float a)
{
    cv_text(c, tx, cap_top(mid, em), s, (int)strlen(s), em, font, rgb, a);
}

uint32_t cv_mix(uint32_t a, uint32_t b, float t)
{
    uint32_t o = 0;
    for (int k = 0; k < 24; k += 8)
        o |= (uint32_t)lrintf((float)(a >> k & 255) + ((float)(b >> k & 255) - (float)(a >> k & 255)) * t) << k;
    return o;
}
