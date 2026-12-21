#include <stdlib.h>
#include <string.h>
#include "compat.h"

#include "drawlog.h"
#include "fxgl.h"
#include "gles2.h"

#define RECS 1024
#define CASTERS 256
#define ARENA_BYTES (16u << 20)
#define SPAN_MAX (1u << 20)
#define RANGES 1024
#define BUF_GENS 4096

typedef struct {
    u32 prog, wvp_loc, mode, count, type, elements, first, ibuf, nuni, tag;
    uintptr_t idx, uni, ptr[EAGL_ATTRIBS];
    EaglAttrib attr[EAGL_ATTRIBS];
    u32 tex2d[EAGL_UNITS], texcube[EAGL_UNITS];
    u32 caps, blend_src, blend_dst, blend_eq, depth_func, depth_mask, cull, front;
    float dr[2], wvp[16], quad[12];
} Rec;

typedef struct {
    u32 mode, count, type, elements, first, ibuf;
    uintptr_t idx, ptr;
    EaglAttrib pos;
    float wvp[16];
} Caster;

typedef struct {
    uintptr_t idx;
    u32 ibuf, lo, hi;
} Span;

typedef struct {
    uintptr_t idx;
    u32 ibuf, count, type, gen, lo, hi;
} IdxRange;

static Rec recs[RECS];
static Caster casts[CASTERS];
static IdxRange ranges[RANGES];
static volatile LONG buf_gen[BUF_GENS];
static u8 *arena;
static size_t arena_used;
static u32 nrec, ncast;

static u32 type_bytes(u32 t)
{
    return t == GL_FLOAT || t == GL_INT || t == GL_UNSIGNED_INT ? 4 : t == GL_SHORT || t == GL_UNSIGNED_SHORT ? 2 : 1;
}

static u8 *arena_take(size_t n)
{
    if (!arena || n > ARENA_BYTES - arena_used)
        return NULL;
    u8 *d = arena + arena_used;
    arena_used += (n + 15) & ~(size_t)15;
    return d;
}

static uintptr_t arena_put(const void *p, size_t n)
{
    u8 *d = arena_take(n);
    if (d)
        memcpy(d, p, n);
    return (uintptr_t)d;
}

int dl_init(void)
{
    arena = malloc(ARENA_BYTES);
    if (!arena)
        rt_log("[sfx] no memory for the draw log; scene effects off\n");
    return arena != NULL;
}

void dl_reset(void)
{
    nrec = ncast = 0;
    arena_used = 0;
}

void dl_buffer_changed(u32 buf)
{
    if (buf && buf < BUF_GENS)
        InterlockedIncrement(&buf_gen[buf]);
}

u32 dl_records(void) { return nrec; }

u32 dl_casters(void) { return ncast; }

int dl_client_attribs(const EaglState *st)
{
    for (u32 i = 0; i < EAGL_ATTRIBS; i++)
        if (st->attrib[i].enabled && !st->attrib[i].buffer)
            return 1;
    return 0;
}

static void index_span(const u8 *p, u32 count, u32 ib, Span *s)
{
    s->lo = 0xffffffffu;
    s->hi = 0;
    for (u32 i = 0; i < count; i++) {
        u32 v = ib == 1 ? p[i] : ib == 2 ? ((const u16 *)p)[i] : ((const u32 *)p)[i];
        s->lo = v < s->lo ? v : s->lo;
        s->hi = v > s->hi ? v : s->hi;
    }
}

static int ibo_span(const FxDraw *d, Span *s)
{
    u32 ib = type_bytes(d->type), cached = s->ibuf < BUF_GENS, gen = cached ? (u32)buf_gen[s->ibuf] : 0;
    IdxRange *r = &ranges[(s->ibuf * 0x9e3779b1u ^ d->at * 0x85ebca77u ^ d->count) & (RANGES - 1)];
    if (cached && r->ibuf == s->ibuf && r->idx == d->at && r->count == d->count && r->type == d->type &&
        r->gen == gen) {
        s->lo = r->lo, s->hi = r->hi;
        return 1;
    }
    size_t mark = arena_used;
    u8 *p = arena_take((size_t)d->count * ib);
    if (!p)
        return 0;
    q_glGetBufferSubData(GL_ELEMENT_ARRAY_BUFFER, (GLintptr)d->at, (GLsizeiptr)d->count * ib, p);
    index_span(p, d->count, ib, s);
    arena_used = mark;
    if (s->hi - s->lo >= SPAN_MAX)
        return 0;
    if (cached)
        *r = (IdxRange){d->at, s->ibuf, d->count, d->type, gen, s->lo, s->hi};
    return 1;
}

static int span_of(const FxDraw *d, int need_range, Span *s)
{
    *s = (Span){0, 0, 0, 0};
    if (!d->count)
        return 0;
    if (!d->elements) {
        s->lo = d->at;
        s->hi = d->at + d->count - 1;
        return 1;
    }
    if (d->st->element_buffer) {
        s->ibuf = d->st->element_buffer;
        s->idx = d->at;
        return !need_range || ibo_span(d, s);
    }
    if (!d->at)
        return 0;
    u32 ib = type_bytes(d->type);
    const u8 *p = GP(d->at);
    if (need_range) {
        index_span(p, d->count, ib, s);
        if (s->hi - s->lo >= SPAN_MAX)
            return 0;
    }
    s->idx = arena_put(p, (size_t)d->count * ib);
    return s->idx != 0;
}

static int attr_copy(const EaglAttrib *a, const Span *s, uintptr_t *out)
{
    if (a->buffer) {
        *out = a->pointer;
        return 1;
    }
    u32 elem = a->size * type_bytes(a->type), stride = a->stride ? a->stride : elem;
    uintptr_t c = arena_put((const u8 *)GP(a->pointer) + (size_t)s->lo * stride, (size_t)(s->hi - s->lo) * stride + elem);
    *out = c ? c - (uintptr_t)s->lo * stride : 0;
    return c != 0;
}

static int snapshot(Rec *r)
{
    u32 n = gles2_uniform_slots(r->prog), kind, len, cnt = 0;
    size_t total = 0;
    for (u32 l = 0; l < n; l++)
        if (gles2_uniform_value(r->prog, l, &kind, &len))
            total += 12 + ((len + 3) & ~3u), cnt++;
    u8 *o = arena_take(total);
    if (!o && total)
        return 0;
    r->uni = (uintptr_t)o;
    r->nuni = cnt;
    for (u32 l = 0; l < n; l++) {
        const void *v = gles2_uniform_value(r->prog, l, &kind, &len);
        if (!v)
            continue;
        u32 hd[3] = {l, kind, len};
        memcpy(o, hd, sizeof hd);
        memcpy(o + 12, v, len);
        o += 12 + ((len + 3) & ~3u);
    }
    return 1;
}

int dl_vertex(const FxDraw *d, u32 n, float *xyz)
{
    if (!d->pos)
        return 0;
    const EaglAttrib *a = &d->st->attrib[d->pos - 1];
    if (!a->enabled || a->buffer || a->type != GL_FLOAT || a->size < 3)
        return 0;
    u32 v = d->at + n;
    if (d->elements) {
        if (d->st->element_buffer || !d->at || n >= d->count)
            return 0;
        u32 ib = type_bytes(d->type);
        const u8 *p = GP(d->at);
        v = ib == 1 ? p[n] : ib == 2 ? ((const u16 *)p)[n] : ((const u32 *)p)[n];
    }
    memcpy(xyz, GP(a->pointer + v * (a->stride ? a->stride : a->size * 4)), 12);
    return 1;
}

void dl_mark(const FxDraw *d, u32 tag, const float *quad)
{
    if (nrec >= RECS)
        return;
    Rec *r = &recs[nrec++];
    r->tag = tag;
    memcpy(r->wvp, d->wvp, sizeof r->wvp);
    memcpy(r->dr, d->dr, sizeof r->dr);
    memcpy(r->quad, quad, sizeof r->quad);
}

void dl_record(const FxDraw *d)
{
    const EaglState *st = d->st;
    if (nrec >= RECS)
        return;
    Rec *r = &recs[nrec];
    size_t mark = arena_used;
    Span s;
    r->prog = d->prog, r->wvp_loc = d->wvp_loc, r->tag = 0;
    memcpy(r->wvp, d->wvp, sizeof r->wvp);
    memcpy(r->dr, d->dr, sizeof r->dr);
    if (!span_of(d, dl_client_attribs(st), &s))
        goto drop;
    r->mode = d->mode, r->count = d->count, r->type = d->type, r->elements = d->elements, r->first = d->at;
    r->ibuf = s.ibuf, r->idx = s.idx;
    memcpy(r->attr, st->attrib, sizeof r->attr);
    for (u32 i = 0; i < EAGL_ATTRIBS; i++)
        if (st->attrib[i].enabled && !attr_copy(&st->attrib[i], &s, &r->ptr[i]))
            goto drop;
    memcpy(r->tex2d, st->tex2d, sizeof r->tex2d);
    memcpy(r->texcube, st->texcube, sizeof r->texcube);
    r->caps = st->caps, r->blend_src = st->blend_src, r->blend_dst = st->blend_dst, r->blend_eq = st->blend_eq;
    r->depth_func = st->depth_func, r->depth_mask = st->depth_mask, r->cull = st->cull, r->front = st->front;
    if (!snapshot(r))
        goto drop;
    nrec++;
    return;
drop:
    arena_used = mark;
}

void dl_caster(const FxDraw *d)
{
    if (ncast >= CASTERS || !d->pos || !d->wvp)
        return;
    const EaglAttrib *a = &d->st->attrib[d->pos - 1];
    if (!a->enabled)
        return;
    Caster *c = &casts[ncast];
    size_t mark = arena_used;
    Span s;
    if (!span_of(d, !a->buffer, &s) || !attr_copy(a, &s, &c->ptr)) {
        arena_used = mark;
        return;
    }
    c->mode = d->mode, c->count = d->count, c->type = d->type, c->elements = d->elements, c->first = d->at;
    c->ibuf = s.ibuf, c->idx = s.idx, c->pos = *a;
    memcpy(c->wvp, d->wvp, sizeof c->wvp);
    ncast++;
}

static void reapply(u32 prog)
{
    u32 n = gles2_uniform_slots(prog), kind, len;
    for (u32 l = 0; l < n; l++) {
        const void *v = gles2_uniform_value(prog, l, &kind, &len);
        if (v)
            gles2_uniform_apply(kind, l, v, len);
    }
}

static void replay_one(const Rec *r, DlView *view)
{
    float m[16];
    const u8 *u = (const u8 *)r->uni;
    q_glUseProgram(r->prog);
    for (u32 i = 0; i < r->nuni; i++) {
        u32 hd[3];
        memcpy(hd, u, sizeof hd);
        gles2_uniform_apply(hd[1], hd[0], u + 12, hd[2]);
        u += 12 + ((hd[2] + 3) & ~3u);
    }
    view(r->wvp, m);
    q_glUniformMatrix4fv((GLint)r->wvp_loc - 1, 1, GL_FALSE, m);
    for (u32 t = 0; t < EAGL_UNITS; t++) {
        q_glActiveTexture(GL_TEXTURE0 + t);
        glBindTexture(GL_TEXTURE_2D, r->tex2d[t]);
        glBindTexture(GL_TEXTURE_CUBE_MAP, r->texcube[t]);
    }
    for (u32 i = 0; i < EAGL_ATTRIBS; i++) {
        const EaglAttrib *a = &r->attr[i];
        if (!a->enabled) {
            q_glDisableVertexAttribArray(i);
            continue;
        }
        q_glBindBuffer(GL_ARRAY_BUFFER, a->buffer);
        q_glVertexAttribPointer(i, (GLint)a->size, a->type, (GLboolean)a->normalized, (GLsizei)a->stride,
                                (const void *)r->ptr[i]);
        q_glEnableVertexAttribArray(i);
    }
    fx_cap(GL_BLEND, r->caps & FX_CAP_BLEND);
    fx_cap(GL_DEPTH_TEST, r->caps & FX_CAP_DEPTH);
    fx_cap(GL_CULL_FACE, r->caps & FX_CAP_CULL);
    glBlendFunc(r->blend_src, r->blend_dst);
    q_glBlendEquation(r->blend_eq);
    glDepthFunc(r->depth_func);
    glDepthMask((GLboolean)r->depth_mask);
    glCullFace(r->cull);
    glFrontFace(r->front == GL_CW ? GL_CCW : GL_CW);
    glDepthRange(r->dr[0], r->dr[1]);
    if (r->elements) {
        q_glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, r->ibuf);
        glDrawElements(r->mode, (GLsizei)r->count, r->type, (const void *)r->idx);
    } else {
        glDrawArrays(r->mode, (GLint)r->first, (GLsizei)r->count);
    }
}

void dl_replay(const FxDraw *d, DlView *view, DlMarkDraw *mark)
{
    u32 used[RECS], nused = 0;
    for (u32 i = 0; i < nrec; i++) {
        const Rec *r = &recs[i];
        if (r->tag) {
            mark(d, r->tag, r->wvp, r->dr, r->quad);
            continue;
        }
        u32 k = 0;
        while (k < nused && used[k] != r->prog)
            k++;
        if (k == nused)
            used[nused++] = r->prog;
        replay_one(r, view);
    }
    for (u32 i = 0; i < nused; i++) {
        q_glUseProgram(used[i]);
        reapply(used[i]);
    }
}

void dl_draw_casters(DlView *view, int loc)
{
    float m[16];
    for (u32 i = 0; i < ncast; i++) {
        const Caster *k = &casts[i];
        view(k->wvp, m);
        q_glUniformMatrix4fv(loc, 1, GL_FALSE, m);
        q_glBindBuffer(GL_ARRAY_BUFFER, k->pos.buffer);
        q_glVertexAttribPointer(0, (GLint)k->pos.size, k->pos.type, (GLboolean)k->pos.normalized,
                                (GLsizei)k->pos.stride, (const void *)k->ptr);
        if (k->elements) {
            q_glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, k->ibuf);
            glDrawElements(k->mode, (GLsizei)k->count, k->type, (const void *)k->idx);
        } else {
            glDrawArrays(k->mode, (GLint)k->first, (GLsizei)k->count);
        }
    }
}
