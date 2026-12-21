#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include "swf.h"

typedef struct { const uint8_t *p; size_t n, bit; } Bits;

static uint32_t ubits(Bits *r, int k)
{
    uint32_t v = 0;
    while (k-- > 0) {
        size_t at = r->bit >> 3;
        uint32_t b = at < r->n ? (r->p[at] >> (7 - (r->bit & 7))) & 1u : 0;
        v = v << 1 | b;
        r->bit++;
    }
    return v;
}

static int32_t sbits(Bits *r, int k)
{
    if (k <= 0)
        return 0;
    uint32_t v = ubits(r, k);
    if (k < 32 && (v >> (k - 1) & 1u))
        v |= ~0u << k;
    return (int32_t)v;
}

void swf_put(SwfBuf *b, const void *s, size_t n)
{
    if (b->bad)
        return;
    if (b->n + n > b->cap) {
        size_t cap = b->cap ? b->cap : 4096;
        while (cap < b->n + n)
            cap *= 2;
        uint8_t *p = realloc(b->p, cap);
        if (!p) {
            b->bad = 1;
            return;
        }
        b->p = p, b->cap = cap;
    }
    memcpy(b->p + b->n, s, n);
    b->n += n;
}

void swf_put8(SwfBuf *b, unsigned v)
{
    uint8_t c = (uint8_t)v;
    swf_put(b, &c, 1);
}

void swf_put16(SwfBuf *b, unsigned v)
{
    uint8_t c[2] = {(uint8_t)v, (uint8_t)(v >> 8)};
    swf_put(b, c, 2);
}

void swf_put32(SwfBuf *b, uint32_t v)
{
    uint8_t c[4] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24)};
    swf_put(b, c, 4);
}

void swf_put_str(SwfBuf *b, const char *s) { swf_put(b, s, strlen(s) + 1); }

void swf_tag_head(SwfBuf *b, int code, size_t len)
{
    if (len < 0x3f && code != SWF_SPRITE) {
        swf_put16(b, (unsigned)(code << 6 | (int)len));
        return;
    }
    swf_put16(b, (unsigned)(code << 6 | 0x3f));
    swf_put32(b, (uint32_t)len);
}

void swf_tag_copy(SwfBuf *b, const SwfTag *t)
{
    swf_tag_head(b, t->code, t->len);
    swf_put(b, t->body, t->len);
}

int swf_tag_at(const uint8_t *p, size_t n, SwfTag *t)
{
    if (n < 2)
        return 0;
    unsigned h = (unsigned)(p[0] | p[1] << 8);
    size_t len = h & 0x3f, head = 2;
    if (len == 0x3f) {
        if (n < 6)
            return 0;
        len = (size_t)p[2] | (size_t)p[3] << 8 | (size_t)p[4] << 16 | (size_t)p[5] << 24;
        head = 6;
    }
    if (len > n - head)
        return 0;
    t->code = (int)(h >> 6), t->body = p + head, t->len = len, t->total = head + len;
    return 1;
}

size_t swf_body_start(const uint8_t *file, size_t n)
{
    if (n < 9 || memcmp(file, "FWS", 3))
        return 0;
    size_t bits = 5 + 4 * (size_t)(file[8] >> 3), at = 8 + (bits + 7) / 8 + 4;
    return at <= n ? at : 0;
}

int swf_export_cid(const uint8_t *file, size_t n, const char *name)
{
    SwfTag t;
    for (size_t at = swf_body_start(file, n); at && swf_tag_at(file + at, n - at, &t); at += t.total) {
        if (t.code == SWF_END)
            break;
        if (t.code != SWF_EXPORT || t.len < 2)
            continue;
        size_t q = 2, count = (size_t)(t.body[0] | t.body[1] << 8);
        for (size_t i = 0; i < count && q + 2 < t.len; i++) {
            int cid = t.body[q] | t.body[q + 1] << 8;
            const char *s = (const char *)t.body + q + 2;
            size_t k = strnlen(s, t.len - q - 2);
            if (k == strlen(name) && !memcmp(s, name, k))
                return cid;
            q += 2 + k + 1;
        }
    }
    return -1;
}

static int defines_cid(int code)
{
    static const int codes[] = {2, 6, 7, 10, 11, 14, 20, 21, 22, 32, 33, 34, 35, 36, 37, 39, 46, 48, 60, 75, 83, 84, 87, 90};
    for (size_t i = 0; i < sizeof codes / sizeof *codes; i++)
        if (codes[i] == code)
            return 1;
    return 0;
}

int swf_max_cid(const uint8_t *file, size_t n)
{
    int best = 0;
    SwfTag t;
    for (size_t at = swf_body_start(file, n); at && swf_tag_at(file + at, n - at, &t); at += t.total) {
        if (t.code == SWF_END)
            break;
        if (defines_cid(t.code) && t.len >= 2) {
            int cid = t.body[0] | t.body[1] << 8;
            if (cid > best)
                best = cid;
        }
    }
    return best;
}

static void matrix_read(Bits *r, SwfMatrix *m)
{
    memset(m, 0, sizeof *m);
    if ((m->has_scale = (int)ubits(r, 1)) != 0) {
        int k = (int)ubits(r, 5);
        m->sx = sbits(r, k), m->sy = sbits(r, k);
    }
    if ((m->has_rot = (int)ubits(r, 1)) != 0) {
        int k = (int)ubits(r, 5);
        m->r0 = sbits(r, k), m->r1 = sbits(r, k);
    }
    int k = (int)ubits(r, 5);
    m->tx = sbits(r, k), m->ty = sbits(r, k);
    r->bit = (r->bit + 7) & ~(size_t)7;
}

static void cxform_skip(Bits *r)
{
    int add = (int)ubits(r, 1), mult = (int)ubits(r, 1), k = (int)ubits(r, 4);
    r->bit += (size_t)k * 4 * (size_t)(add + mult);
    r->bit = (r->bit + 7) & ~(size_t)7;
}

int swf_place_read(const SwfTag *t, SwfPlace *o)
{
    memset(o, 0, sizeof *o);
    o->code = t->code, o->cid = -1;
    const uint8_t *b = t->body;
    size_t q;
    if (t->code == SWF_PLACE2) {
        if (t->len < 3)
            return 0;
        o->flags = b[0], o->depth = b[1] | b[2] << 8, q = 3;
    } else if (t->code == SWF_PLACE3) {
        if (t->len < 4)
            return 0;
        o->flags = b[0], o->depth = b[2] | b[3] << 8, q = 4;
        if (b[1] & 0x08)
            q += strnlen((const char *)b + q, t->len - q) + 1;
    } else {
        return 0;
    }
    if (o->flags & 0x02) {
        if (q + 2 > t->len)
            return 0;
        o->cid = b[q] | b[q + 1] << 8;
        q += 2;
    }
    Bits r = {b, t->len, q * 8};
    o->matrix_at = q;
    if ((o->has_matrix = (o->flags & 0x04) != 0) != 0)
        matrix_read(&r, &o->m);
    o->matrix_end = r.bit / 8;
    if (o->flags & 0x08)
        cxform_skip(&r);
    q = r.bit / 8;
    if (o->flags & 0x10)
        q += 2;
    if ((o->flags & 0x20) && q < t->len) {
        o->name = (const char *)b + q;
        o->name_len = strnlen(o->name, t->len - q);
    }
    return q <= t->len;
}

typedef struct { SwfBuf *b; uint32_t acc; int k; } BitOut;

static void put_bits(BitOut *w, uint32_t v, int k)
{
    while (k-- > 0) {
        w->acc = w->acc << 1 | (v >> k & 1u);
        if (++w->k == 8) {
            swf_put8(w->b, w->acc);
            w->acc = 0, w->k = 0;
        }
    }
}

static int bits_for(int32_t a, int32_t b)
{
    int k = 1;
    while (k < 31 && (a < -(1 << (k - 1)) || a >= 1 << (k - 1) || b < -(1 << (k - 1)) || b >= 1 << (k - 1)))
        k++;
    return a || b ? k : 0;
}

void swf_matrix_put(SwfBuf *b, const SwfMatrix *m)
{
    BitOut w = {b, 0, 0};
    put_bits(&w, (uint32_t)m->has_scale, 1);
    if (m->has_scale) {
        int k = bits_for(m->sx, m->sy);
        put_bits(&w, (uint32_t)k, 5);
        put_bits(&w, (uint32_t)m->sx, k);
        put_bits(&w, (uint32_t)m->sy, k);
    }
    put_bits(&w, (uint32_t)m->has_rot, 1);
    if (m->has_rot) {
        int k = bits_for(m->r0, m->r1);
        put_bits(&w, (uint32_t)k, 5);
        put_bits(&w, (uint32_t)m->r0, k);
        put_bits(&w, (uint32_t)m->r1, k);
    }
    int k = bits_for(m->tx, m->ty);
    put_bits(&w, (uint32_t)k, 5);
    put_bits(&w, (uint32_t)m->tx, k);
    put_bits(&w, (uint32_t)m->ty, k);
    if (w.k)
        put_bits(&w, 0, 8 - w.k);
}

void swf_place_write(SwfBuf *b, const SwfTag *t, const SwfPlace *pl, const SwfMatrix *m)
{
    SwfBuf body = {0};
    swf_put(&body, t->body, pl->matrix_at);
    if (!pl->has_matrix)
        body.p[0] |= 0x04;
    swf_matrix_put(&body, m);
    swf_put(&body, t->body + pl->matrix_end, t->len - pl->matrix_end);
    if (body.bad) {
        b->bad = 1;
    } else {
        swf_tag_head(b, t->code, body.n);
        swf_put(b, body.p, body.n);
    }
    free(body.p);
}

void swf_place_new(SwfBuf *b, int depth, int cid, const char *name, const SwfMatrix *m)
{
    SwfBuf body = {0};
    swf_put8(&body, 0x02u | 0x04u | (name ? 0x20u : 0));
    swf_put16(&body, (unsigned)depth);
    swf_put16(&body, (unsigned)cid);
    swf_matrix_put(&body, m);
    if (name)
        swf_put_str(&body, name);
    if (body.bad) {
        b->bad = 1;
    } else {
        swf_tag_head(b, SWF_PLACE2, body.n);
        swf_put(b, body.p, body.n);
    }
    free(body.p);
}

int swf_place_named(const SwfPlace *pl, const char *name)
{
    return pl->name && pl->name_len == strlen(name) && !memcmp(pl->name, name, pl->name_len);
}

int swf_find_def(const uint8_t *file, size_t n, int cid, SwfTag *out)
{
    for (size_t at = swf_body_start(file, n); at && swf_tag_at(file + at, n - at, out); at += out->total) {
        if (out->code == SWF_END)
            break;
        if (defines_cid(out->code) && out->len >= 2 && (out->body[0] | out->body[1] << 8) == cid)
            return 1;
    }
    return 0;
}

int swf_first_child(const SwfTag *sprite)
{
    SwfTag t;
    SwfPlace pl;
    for (size_t at = 4; at < sprite->len && swf_tag_at(sprite->body + at, sprite->len - at, &t); at += t.total)
        if (swf_place_read(&t, &pl) && pl.cid >= 0)
            return pl.cid;
    return -1;
}

static void rect_put(SwfBuf *b, int32_t x0, int32_t x1, int32_t y0, int32_t y1)
{
    int k = bits_for(x0, x1), k2 = bits_for(y0, y1);
    k = k2 > k ? k2 : k;
    BitOut w = {b, 0, 0};
    put_bits(&w, (uint32_t)k, 5);
    put_bits(&w, (uint32_t)x0, k);
    put_bits(&w, (uint32_t)x1, k);
    put_bits(&w, (uint32_t)y0, k);
    put_bits(&w, (uint32_t)y1, k);
    if (w.k)
        put_bits(&w, 0, 8 - w.k);
}

typedef struct {
    int32_t x0, y0;
    unsigned f1, f2, font;
    const uint8_t *color, *layout;
} EditHead;

static int edittext_head(const SwfTag *src, EditHead *h)
{
    Bits r = {src->body, src->len, 16};
    int k = (int)ubits(&r, 5);
    h->x0 = sbits(&r, k);
    sbits(&r, k);
    h->y0 = sbits(&r, k);
    sbits(&r, k);
    size_t q = (r.bit + 7) / 8;
    if (q + 2 > src->len)
        return 0;
    h->f1 = src->body[q], h->f2 = src->body[q + 1];
    q += 2;
    if (!(h->f1 & 0x01) || q + 4 > src->len)
        return 0;
    h->font = (unsigned)(src->body[q] | src->body[q + 1] << 8);
    q += 4;
    h->color = src->body + q;
    if (!(h->f1 & 0x04) || q + 4 > src->len)
        return 0;
    q += 4;
    if (h->f1 & 0x02)
        q += 2;
    h->layout = src->body + q;
    return (h->f2 & 0x20) && q + 9 <= src->len;
}

int swf_edittext_color(const SwfTag *src, uint32_t *rgb)
{
    EditHead h;
    if (src->code != SWF_EDIT_TEXT || !edittext_head(src, &h))
        return 0;
    *rgb = (uint32_t)h.color[0] << 16 | (uint32_t)h.color[1] << 8 | h.color[2];
    return 1;
}

int swf_edittext_clone(SwfBuf *b, const SwfTag *src, int cid, int width_px, int height_px)
{
    EditHead h;
    if (!edittext_head(src, &h))
        return 0;
    SwfBuf body = {0};
    swf_put16(&body, (unsigned)cid);
    rect_put(&body, h.x0, h.x0 + width_px * 20, h.y0, h.y0 + height_px * 30);
    swf_put8(&body, (h.f1 & ~(0x80u | 0x40u | 0x20u | 0x02u)) | 0x08u);
    swf_put8(&body, h.f2 & ~0x02u);
    swf_put16(&body, h.font);
    swf_put16(&body, (unsigned)(height_px * 20));
    swf_put(&body, h.color, 4);
    swf_put8(&body, 0);
    swf_put(&body, h.layout + 1, 8);
    swf_put8(&body, 0);
    int ok = !body.bad;
    if (ok) {
        swf_tag_head(b, SWF_EDIT_TEXT, body.n);
        swf_put(b, body.p, body.n);
    }
    free(body.p);
    return ok;
}

void as_push(SwfBuf *b, const char *fmt, ...)
{
    SwfBuf items = {0};
    va_list ap;
    va_start(ap, fmt);
    for (const char *f = fmt; *f; f++) {
        if (*f == 's') {
            swf_put8(&items, 0);
            swf_put_str(&items, va_arg(ap, const char *));
        } else if (*f == 'i') {
            swf_put8(&items, 7);
            swf_put32(&items, (uint32_t)va_arg(ap, int));
        } else if (*f == 'r') {
            swf_put8(&items, 4);
            swf_put8(&items, (unsigned)va_arg(ap, int));
        } else if (*f == 'b') {
            swf_put8(&items, 5);
            swf_put8(&items, (unsigned)(va_arg(ap, int) != 0));
        }
    }
    va_end(ap);
    swf_put8(b, 0x96);
    swf_put16(b, (unsigned)items.n);
    swf_put(b, items.p, items.n);
    b->bad |= items.bad;
    free(items.p);
}

void as_op(SwfBuf *b, int code) { swf_put8(b, (unsigned)code); }

void as_store_register(SwfBuf *b, int reg)
{
    swf_put8(b, AS_STORE_REGISTER);
    swf_put16(b, 1);
    swf_put8(b, (unsigned)reg);
}

size_t as_if(SwfBuf *b)
{
    swf_put8(b, AS_IF);
    swf_put16(b, 2);
    swf_put16(b, 0);
    return b->n;
}

void as_land(SwfBuf *b, size_t at)
{
    if (b->bad || at < 2 || at > b->n)
        return;
    int16_t off = (int16_t)(b->n - at);
    b->p[at - 2] = (uint8_t)off;
    b->p[at - 1] = (uint8_t)((uint16_t)off >> 8);
}

void as_function(SwfBuf *b, const SwfBuf *body)
{
    swf_put8(b, 0x9b);
    swf_put16(b, 5);
    swf_put8(b, 0);
    swf_put16(b, 0);
    swf_put16(b, (unsigned)body->n);
    swf_put(b, body->p, body->n);
    b->bad |= body->bad;
}
