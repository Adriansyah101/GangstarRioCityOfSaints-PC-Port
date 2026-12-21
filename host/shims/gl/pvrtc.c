#include <emmintrin.h>
#include <stdlib.h>
#include <string.h>
#include "compat.h"

#include "pvrtc.h"

typedef struct {
    const u32 *blk[4];
    int col[4][8];
    u8 val[8 * 16], mode[8 * 16];
} PvState;

#define PVR_HEAD 52u
#define PVR_MAGIC_AT 44
#define PVR_FMT_MASK 0xffu

static const u8 pv_mod[4] = {0, 3, 5, 8};
static const u8 pv_mod_punch[4] = {0, 4, 4, 8};

static u32 pv_twiddle(u32 y, u32 x, u32 nx, u32 ny)
{
    u32 high = ny < nx ? x : y, side = ny < nx ? ny : nx, r = 0;
    int n = 0;
    if (side >= 2)
        for (u32 bit = 1, shift = 1;; shift <<= 2) {
            if (y & bit)
                r |= shift;
            if (x & bit)
                r |= shift * 2;
            bit *= 2;
            n++;
            if (side <= bit)
                break;
        }
    return ((high >> (n & 31)) << ((n * 2) & 31)) | r;
}

static void pv_unpack(PvState *s, int b, const u32 *blk, int is2bit, int bw)
{
    u32 d = blk[1], bits = blk[0], w = d & 0xfffe, hi = d >> 16, mode = d & 1;
    int *c = s->col[b];
    if (!(d & 0x8000)) {
        c[0] = w >> 7 & 0x1e;
        c[1] = w >> 3 & 0x1e;
        c[0] = c[0] >> 4 | c[0];
        c[1] = c[1] >> 4 | c[1];
        c[2] = (int)(d & 0xe) * 2;
        c[2] = c[2] >> 3 | c[2];
        c[3] = w >> 11 & 0xe;
    } else {
        c[0] = w >> 10 & 0x1f;
        c[1] = w >> 5 & 0x1f;
        c[2] = (int)((d & 0x1e) >> 4 | (d & 0x1e));
        c[3] = 0xf;
    }
    if (hi & 0x8000) {
        c[4] = d >> 26 & 0x1f;
        c[5] = d >> 21 & 0x1f;
        c[6] = hi & 0x1f;
        c[7] = 0xf;
    } else {
        int r = d >> 23 & 0x1e, g = d >> 19 & 0x1e;
        c[4] = r >> 4 | r;
        c[5] = g >> 4 | g;
        c[6] = (int)(hi & 0xf) * 2;
        c[6] = c[6] >> 4 | c[6];
        c[7] = d >> 27 & 0xe;
    }
    u8 *val = s->val + (b >> 1) * 4 * 16 + (b & 1) * bw;
    u8 *mod = s->mode + (b >> 1) * 4 * 16 + (b & 1) * bw;
    if (!is2bit) {
        for (int y = 0; y < 4; y++, val += 16, mod += 16)
            for (int x = 0; x < 4; x++, bits >>= 2) {
                mod[x] = (u8)mode;
                val[x] = bits & 3;
            }
    } else if (!mode) {
        for (int y = 0; y < 4; y++, val += 16, mod += 16)
            for (int x = 0; x < 8; x++, bits >>= 1) {
                mod[x] = 0;
                val[x] = bits & 1 ? 3 : 0;
            }
    } else {
        for (int y = 0; y < 4; y++, val += 16, mod += 16)
            for (int x = 0; x < 8; x++) {
                mod[x] = 1;
                if (!((x ^ y) & 1)) {
                    val[x] = bits & 3;
                    bits >>= 2;
                }
            }
    }
}

static u32 pv_window_x(int x, int w, int bw) { return (u32)((int)(((u32)w - 1) & (u32)(x - bw / 2)) / bw); }
static u32 pv_window_y(int y, int h) { return (((u32)y - 2) & ((u32)h - 1)) >> 2; }

static void pv_decode_rows(const u8 *data, int is2bit, int w, int h, u8 *out, int y0, int y1)
{
    const int bw = is2bit ? 8 : 4;
    const int rgb_shift = is2bit ? 2 : 1, a_shift = is2bit ? 1 : 0;
    const u32 nx = (u32)(w / bw) < 2 ? 2 : (u32)(w / bw);
    const u32 ny = h < 8 ? 2 : (u32)(h >> 2);
    PvState s;
    memset(s.blk, 0, sizeof s.blk);
    const __m128i amask = _mm_set_epi16(-1, 0, 0, 0, -1, 0, 0, 0);
    const __m128i rgb_sh = _mm_cvtsi32_si128(rgb_shift), a_sh = _mm_cvtsi32_si128(a_shift);
    const __m128i full_sh = _mm_cvtsi32_si128(is2bit ? 3 : 2);
    __m128i dtop = _mm_setzero_si128(), btop = dtop, dbot = dtop, bbot = dtop;
    for (int ya = y0; ya < y1;) {
        const u32 by = pv_window_y(ya, h), by1 = (by + 1) & (ny - 1);
        int yb = ya + 1;
        while (yb < y1 && pv_window_y(yb, h) == by)
            yb++;
        for (int xa = 0; xa < w;) {
            const u32 bx = pv_window_x(xa, w, bw), bx1 = (bx + 1) & (nx - 1);
            int xb = xa + 1;
            while (xb < w && pv_window_x(xb, w, bw) == bx)
                xb++;
            const u32 *b[4] = {
                (const u32 *)(data + pv_twiddle(by, bx, nx, ny) * 8u),
                (const u32 *)(data + pv_twiddle(by, bx1, nx, ny) * 8u),
                (const u32 *)(data + pv_twiddle(by1, bx, nx, ny) * 8u),
                (const u32 *)(data + pv_twiddle(by1, bx1, nx, ny) * 8u),
            };
            if (memcmp(b, s.blk, sizeof b)) {
                memcpy(s.blk, b, sizeof b);
                __m128i q[4];
                for (int k = 0; k < 4; k++) {
                    pv_unpack(&s, k, b[k], is2bit, bw);
                    q[k] = _mm_packs_epi32(_mm_loadu_si128((const __m128i *)s.col[k]),
                                           _mm_loadu_si128((const __m128i *)(s.col[k] + 4)));
                }
                dtop = _mm_sub_epi16(q[1], q[0]);
                btop = _mm_sll_epi16(q[0], full_sh);
                dbot = _mm_sub_epi16(q[3], q[2]);
                bbot = _mm_sll_epi16(q[2], full_sh);
            }
            for (int y = ya; y < yb; y++) {
                const int row = ((~y & 2) * 2 | (y & 3));
                const __m128i vrow = _mm_set1_epi16((short)(row - 2));
                u8 *o = out + ((size_t)y * (size_t)w + (size_t)xa) * 4;
                for (int x = xa; x < xb; x++, o += 4) {
                    const int col = is2bit ? ((~x & 4) * 2 | (x & 7)) : ((~x & 2) * 2 | (x & 3));
                    const __m128i ucol = _mm_set1_epi16((short)(col - (is2bit ? 4 : 2)));
                    const __m128i top = _mm_add_epi16(_mm_mullo_epi16(dtop, ucol), btop);
                    const __m128i bot = _mm_add_epi16(_mm_mullo_epi16(dbot, ucol), bbot);
                    __m128i c = _mm_add_epi16(_mm_mullo_epi16(_mm_sub_epi16(bot, top), vrow), _mm_slli_epi16(top, 2));
                    c = _mm_or_si128(_mm_andnot_si128(amask, _mm_sra_epi16(c, rgb_sh)),
                                     _mm_and_si128(amask, _mm_sra_epi16(c, a_sh)));
                    c = _mm_add_epi16(c, _mm_or_si128(_mm_andnot_si128(amask, _mm_srai_epi16(c, 5)),
                                                      _mm_and_si128(amask, _mm_srai_epi16(c, 4))));
                    const int i = row * 16 + col;
                    const u8 *val = s.val;
                    int m, punch = 0;
                    if (s.mode[i] && !is2bit) {
                        m = pv_mod_punch[val[i]];
                        punch = val[i] == 2;
                    } else if (s.mode[i] && ((row ^ col) & 1)) {
                        m = (pv_mod[val[i + 16]] + pv_mod[val[i - 16]] + 2 + pv_mod[val[i - 1]] + pv_mod[val[i + 1]]) >> 2;
                    } else {
                        m = pv_mod[val[i]];
                    }
                    const __m128i hi = _mm_unpackhi_epi64(c, c);
                    const __m128i px = _mm_srai_epi16(_mm_add_epi16(_mm_mullo_epi16(_mm_sub_epi16(hi, c),
                                                                                    _mm_set1_epi16((short)m)),
                                                                    _mm_slli_epi16(c, 3)), 3);
                    u32 rgba = (u32)_mm_cvtsi128_si32(_mm_packus_epi16(px, px));
                    if (punch)
                        rgba &= 0x00ffffffu;
                    memcpy(o, &rgba, 4);
                }
            }
            xa = xb;
        }
        ya = yb;
    }
}

typedef struct {
    const u8 *data;
    u8 *out;
    int is2bit, w, h, nbands;
    volatile LONG next, refs;
    HANDLE done;
} PvJob;
#define PV_BAND 16

static void pv_bands(PvJob *j)
{
    for (;;) {
        int b = (int)InterlockedIncrement(&j->next) - 1;
        if (b >= j->nbands)
            return;
        int y0 = b * PV_BAND, y1 = y0 + PV_BAND > j->h ? j->h : y0 + PV_BAND;
        pv_decode_rows(j->data, j->is2bit, j->w, j->h, j->out, y0, y1);
    }
}

static void CALLBACK pv_worker(PTP_CALLBACK_INSTANCE inst, void *arg)
{
    (void)inst;
    PvJob *j = arg;
    pv_bands(j);
    if (!InterlockedDecrement(&j->refs))
        SetEvent(j->done);
}

static int pv_helpers(void)
{
    static int n = -1;
    if (n < 0) {
        SYSTEM_INFO si;
        GetSystemInfo(&si);
        n = (int)si.dwNumberOfProcessors - 1;
        n = n > 6 ? 6 : n < 0 ? 0 : n;
    }
    return n;
}

static void pv_decode(const u8 *data, int is2bit, int w, int h, u8 *out)
{
    PvJob j = {data, out, is2bit, w, h, (h + PV_BAND - 1) / PV_BAND, 0, 1, NULL};
    int threads = (size_t)w * (size_t)h >= 65536 ? pv_helpers() : 0;
    if (threads > j.nbands - 1)
        threads = j.nbands - 1;
    if (threads > 0)
        j.done = CreateEventA(NULL, TRUE, FALSE, NULL);
    for (int i = 0; j.done && i < threads; i++) {
        InterlockedIncrement(&j.refs);
        if (!TrySubmitThreadpoolCallback(pv_worker, &j, NULL)) {
            InterlockedDecrement(&j.refs);
            break;
        }
    }
    pv_bands(&j);
    if (InterlockedDecrement(&j.refs))
        WaitForSingleObject(j.done, INFINITE);
    if (j.done)
        CloseHandle(j.done);
}

static u32 pad_w(int is2bit, u32 w) { return w < (is2bit ? 16u : 8u) ? (is2bit ? 16u : 8u) : w; }
static u32 pad_h(u32 h) { return h < 8 ? 8 : h; }

int pvr_read(const u8 *file, u32 len, PvrImage *im)
{
    u32 hd[PVR_HEAD / 4];
    if (!file || len < PVR_HEAD)
        return 0;
    memcpy(hd, file, sizeof hd);
    if (hd[0] != PVR_HEAD || memcmp(file + PVR_MAGIC_AT, "PVR!", 4) || hd[5] > len - PVR_HEAD)
        return 0;
    im->data = file + PVR_HEAD;
    im->h = hd[1];
    im->w = hd[2];
    im->fmt = hd[4] & PVR_FMT_MASK;
    im->size = hd[5];
    return 1;
}

u32 pvrtc_size(int is2bit, u32 w, u32 h) { return pad_w(is2bit, w) * pad_h(h) / (is2bit ? 4 : 2); }

u8 *pvrtc_rgba(const u8 *data, u32 size, int is2bit, u32 w, u32 h)
{
    if (!w || !h || w > 8192 || h > 8192 || (w & (w - 1)) || (h & (h - 1)) || size < pvrtc_size(is2bit, w, h))
        return NULL;
    u32 pw = pad_w(is2bit, w), ph = pad_h(h);
    u8 *rgba = malloc((size_t)pw * ph * 4);
    if (!rgba)
        return NULL;
    pv_decode(data, is2bit, (int)pw, (int)ph, rgba);
    if (w != pw)
        for (u32 y = 1; y < h; y++)
            memmove(rgba + (size_t)y * w * 4, rgba + (size_t)y * pw * 4, (size_t)w * 4);
    return rgba;
}
