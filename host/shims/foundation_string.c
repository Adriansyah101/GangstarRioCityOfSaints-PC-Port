#include <ctype.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "compat.h"

#include "loader.h"
#include "macho.h"
#include "ns.h"

typedef struct { u32 isa, flags; char *p; u32 n, cap; } Str;
#define STR(o) ((Str *)GP(o))
#define F_CONST 0x7C8u
#define F_IMM 0x10u
#define F_MUT 0x11u

static u32 cls_str, cls_mstr, cls_cf, cls_const, cls_cset;

void buf_put(Buf *b, const void *s, u32 n)
{
    if (b->n + n + 1 > b->cap) {
        u32 cap = b->cap ? b->cap : 64;
        while (cap < b->n + n + 1)
            cap *= 2;
        b->p = rt_grow(b->p, cap, 1, "string");
        b->cap = cap;
    }
    memcpy(b->p + b->n, s, n);
    b->n += n;
    b->p[b->n] = 0;
}

void buf_puts(Buf *b, const char *s) { buf_put(b, s, (u32)strlen(s)); }

void buf_printf(Buf *b, const char *fmt, ...)
{
    char tmp[512];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(tmp, sizeof tmp, fmt, ap);
    va_end(ap);
    if (n < (int)sizeof tmp) {
        buf_put(b, tmp, (u32)n);
        return;
    }
    char *big = malloc((size_t)n + 1);
    va_start(ap, fmt);
    vsnprintf(big, (size_t)n + 1, fmt, ap);
    va_end(ap);
    buf_put(b, big, (u32)n);
    free(big);
}

void buf_free(Buf *b)
{
    free(b->p);
    b->p = NULL;
    b->n = b->cap = 0;
}

u32 ns_class(const char *name) { return objc_class_addr(objc_host_class(name)); }

id ns_alloc(u32 cls, u32 bytes)
{
    u32 size = objc_instance_size(cls);
    return objc_alloc_instance(cls, bytes > size ? bytes - size : 0);
}

void ns_methods(const char *cls, const NsMethod *m)
{
    for (; m->sel; m++)
        objc_add_method(cls, m->sel, m->fn, m->cls);
}

id ns_cluster_alloc(u32 self, const char *const *names, u32 concrete, u32 bytes)
{
    for (int i = 0; names[i]; i++)
        if (self == ns_class(names[i]))
            return ns_alloc(concrete, bytes);
    return objc_alloc_instance(self, 0);
}

static int is_ascii(const char *p, u32 n)
{
    for (u32 i = 0; i < n; i++)
        if ((u8)p[i] >= 0x80)
            return 0;
    return 1;
}

static u32 utf8_dec(const u8 *p, u32 n, u32 *len)
{
    u32 c = p[0];
    if (c < 0x80 || n < 2) { *len = 1; return c; }
    if ((c & 0xE0) == 0xC0) { *len = 2; return (c & 0x1F) << 6 | (p[1] & 0x3F); }
    if ((c & 0xF0) == 0xE0 && n >= 3) { *len = 3; return (c & 0x0F) << 12 | (p[1] & 0x3F) << 6 | (p[2] & 0x3F); }
    if ((c & 0xF8) == 0xF0 && n >= 4) {
        *len = 4;
        return (c & 0x07) << 18 | (p[1] & 0x3F) << 12 | (p[2] & 0x3F) << 6 | (p[3] & 0x3F);
    }
    *len = 1;
    return c;
}

static u32 utf8_enc(u32 cp, char *o)
{
    if (cp < 0x80) { o[0] = (char)cp; return 1; }
    if (cp < 0x800) { o[0] = (char)(0xC0 | cp >> 6); o[1] = (char)(0x80 | (cp & 0x3F)); return 2; }
    if (cp < 0x10000) {
        o[0] = (char)(0xE0 | cp >> 12); o[1] = (char)(0x80 | (cp >> 6 & 0x3F)); o[2] = (char)(0x80 | (cp & 0x3F));
        return 3;
    }
    o[0] = (char)(0xF0 | cp >> 18); o[1] = (char)(0x80 | (cp >> 12 & 0x3F));
    o[2] = (char)(0x80 | (cp >> 6 & 0x3F)); o[3] = (char)(0x80 | (cp & 0x3F));
    return 4;
}

static u32 len16(const char *p, u32 n)
{
    if (is_ascii(p, n))
        return n;
    u32 units = 0;
    for (u32 i = 0, l; i < n; i += l)
        units += utf8_dec((const u8 *)p + i, n - i, &l) >= 0x10000 ? 2 : 1;
    return units;
}

static u32 off16(const char *p, u32 n, u32 idx)
{
    u32 i = 0, units = 0, l;
    while (i < n && units < idx) {
        units += utf8_dec((const u8 *)p + i, n - i, &l) >= 0x10000 ? 2 : 1;
        i += l;
    }
    return i;
}

static u32 idx16(const char *p, u32 n, u32 off)
{
    u32 i = 0, units = 0, l;
    while (i < off && i < n) {
        units += utf8_dec((const u8 *)p + i, n - i, &l) >= 0x10000 ? 2 : 1;
        i += l;
    }
    return units;
}

static u16 *to16(const char *p, u32 n, u32 *out)
{
    u16 *w = malloc(2 * (size_t)n + 2);
    u32 k = 0;
    for (u32 i = 0, l; i < n; i += l) {
        u32 cp = utf8_dec((const u8 *)p + i, n - i, &l);
        if (cp >= 0x10000) {
            cp -= 0x10000;
            w[k++] = (u16)(0xD800 | cp >> 10);
            w[k++] = (u16)(0xDC00 | (cp & 0x3FF));
        } else {
            w[k++] = (u16)cp;
        }
    }
    *out = k;
    return w;
}

static void from16(Buf *b, const u16 *w, u32 n)
{
    for (u32 i = 0; i < n; i++) {
        u32 cp = w[i];
        if (cp >= 0xD800 && cp < 0xDC00 && i + 1 < n && w[i + 1] >= 0xDC00 && w[i + 1] < 0xE000)
            cp = 0x10000 + ((cp - 0xD800) << 10) + (w[++i] - 0xDC00);
        char o[4];
        buf_put(b, o, utf8_enc(cp, o));
    }
}

enum { E_ASCII = 1, E_UTF8 = 4, E_LATIN1 = 5, E_UTF16 = 10, E_CP1252 = 12, E_MACROMAN = 30,
       E_UTF16BE = 0x90000100, E_UTF16LE = 0x94000100 };

static int wide_enc(u32 enc) { return enc == E_UTF16 || enc == E_UTF16LE || enc == E_UTF16BE; }

static u32 enc_from_cf(u32 e)
{
    switch (e) {
    case 0x08000100: return E_UTF8;
    case 0x0600: return E_ASCII;
    case 0x0201: return E_LATIN1;
    case 0x0500: return E_CP1252;
    case 0: return E_MACROMAN;
    case 0x0100: return E_UTF16;
    case 0x10000100: return E_UTF16BE;
    case 0x14000100: return E_UTF16LE;
    default: return E_UTF8;
    }
}

static int decode_bytes(Buf *b, const u8 *p, u32 n, u32 enc)
{
    if (enc == E_UTF16 || enc == E_UTF16LE || enc == E_UTF16BE) {
        int be = enc == E_UTF16BE;
        if (n >= 2 && enc == E_UTF16 && ((p[0] == 0xFE && p[1] == 0xFF) || (p[0] == 0xFF && p[1] == 0xFE))) {
            be = p[0] == 0xFE;
            p += 2;
            n -= 2;
        }
        u32 k = n / 2;
        u16 *w = malloc(2 * (size_t)k + 2);
        for (u32 i = 0; i < k; i++)
            w[i] = be ? (u16)(p[2 * i] << 8 | p[2 * i + 1]) : (u16)(p[2 * i] | p[2 * i + 1] << 8);
        from16(b, w, k);
        free(w);
        return 1;
    }
    if (enc == E_LATIN1 || enc == E_CP1252 || enc == E_MACROMAN) {
        for (u32 i = 0; i < n; i++) {
            char o[4];
            buf_put(b, o, utf8_enc(p[i], o));
        }
        return 1;
    }
    if (n >= 3 && p[0] == 0xEF && p[1] == 0xBB && p[2] == 0xBF) {
        p += 3;
        n -= 3;
    }
    buf_put(b, p, n);
    return 1;
}

static void encode_str(Buf *b, const char *p, u32 n, u32 enc)
{
    if (enc == E_UTF16 || enc == E_UTF16LE || enc == E_UTF16BE) {
        u32 k;
        u16 *w = to16(p, n, &k);
        for (u32 i = 0; i < k; i++) {
            u8 two[2] = {(u8)(enc == E_UTF16BE ? w[i] >> 8 : w[i]), (u8)(enc == E_UTF16BE ? w[i] : w[i] >> 8)};
            buf_put(b, two, 2);
        }
        free(w);
        return;
    }
    if (enc == E_UTF8 || is_ascii(p, n)) {
        buf_put(b, p, n);
        return;
    }
    for (u32 i = 0, l; i < n; i += l) {
        u32 cp = utf8_dec((const u8 *)p + i, n - i, &l);
        char ch = (char)(cp < 0x100 && enc != E_ASCII ? cp : (cp < 0x80 ? cp : '?'));
        buf_put(b, &ch, 1);
    }
}

int ns_is_string(id o)
{
    if (!o)
        return 0;
    u32 isa = rd32(o);
    return isa == cls_cf || isa == cls_const;
}

static void str_set(id s, const char *p, u32 n)
{
    Str *t = STR(s);
    if (t->flags == F_CONST)
        rt_fatal("changing a constant string");
    if (n + 1 > t->cap) {
        u32 cap = n + 1 < 16 ? 16 : n + 1;
        char *q = malloc(cap);
        memcpy(q, p, n);
        free(t->cap ? t->p : NULL);
        t->p = q;
        t->cap = cap;
    } else {
        memmove(t->p, p, n);
    }
    t->p[n] = 0;
    t->n = n;
}

static id str_make(const char *p, u32 n, int mut)
{
    id s = ns_alloc(cls_cf, sizeof(Str));
    STR(s)->flags = mut ? F_MUT : F_IMM;
    str_set(s, p ? p : "", p ? n : 0);
    return s;
}

id ns_string_new(const char *utf8, u32 bytes) { return str_make(utf8, bytes, 0); }
id ns_string(const char *utf8) { return objc_autorelease(str_make(utf8, (u32)strlen(utf8), 0)); }

id ns_stringf(const char *fmt, ...)
{
    Buf b = {0};
    char tmp[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(tmp, sizeof tmp, fmt, ap);
    va_end(ap);
    buf_puts(&b, tmp);
    id s = objc_autorelease(str_make(b.p, b.n, 0));
    buf_free(&b);
    return s;
}

static void ns_string_append(id s, const char *p, u32 n)
{
    Str *t = STR(s);
    if (t->n + n + 1 > t->cap) {
        u32 cap = t->cap < 16 ? 16 : t->cap;
        while (cap < t->n + n + 1)
            cap *= 2;
        char *q = malloc(cap);
        memcpy(q, t->p, t->n);
        free(t->cap ? t->p : NULL);
        t->p = q;
        t->cap = cap;
    }
    memmove(t->p + t->n, p, n);
    t->n += n;
    t->p[t->n] = 0;
}

static __thread int in_primitive;

const char *ns_utf8(id s)
{
    if (!s)
        return "";
    if (ns_is_string(s))
        return STR(s)->p;
    if (in_primitive || !objc_is_kind(s, cls_str))
        return "";
    in_primitive = 1;
    u32 n = msg0(s, "length");
    u16 *w = malloc(2 * (size_t)n + 2);
    for (u32 i = 0; i < n; i++)
        w[i] = (u16)msg1(s, "characterAtIndex:", i);
    in_primitive = 0;
    Buf b = {0};
    from16(&b, w, n);
    free(w);
    id t = objc_autorelease(str_make(b.p ? b.p : "", b.n, 0));
    buf_free(&b);
    return STR(t)->p;
}

u32 ns_utf8_len(id s)
{
    if (ns_is_string(s))
        return STR(s)->n;
    return (u32)strlen(ns_utf8(s));
}

int ns_str_eq(id a, id b)
{
    if (a == b)
        return 1;
    if (!a || !b)
        return 0;
    u32 na = ns_utf8_len(a), nb = ns_utf8_len(b);
    return na == nb && !memcmp(ns_utf8(a), ns_utf8(b), na);
}

u32 ns_hash_bytes(const void *p, u32 n)
{
    u32 h = 2166136261u;
    for (u32 i = 0; i < n; i++)
        h = (h ^ ((const u8 *)p)[i]) * 16777619u;
    return h;
}

const char *ns_describe(id o)
{
    if (!o)
        return "(null)";
    if (ns_is_string(o))
        return STR(o)->p;
    id d = msg0(o, "description");
    return d ? ns_utf8(d) : "(null)";
}

void ns_fix_cfstrings(void)
{
    const macho_sect *s = macho_sect_named(rt_macho(), "__DATA", "__cfstring");
    u32 n16 = 0;
    for (u32 a = s ? s->addr : 0; s && a + 16 <= s->addr + s->size; a += 16) {
        Str *t = STR(a);
        if (t->flags != 0x7D0)
            continue;
        Buf b = {0};
        from16(&b, (const u16 *)t->p, t->n);
        t->p = b.p ? b.p : strdup("");
        t->n = b.n;
        t->flags = F_CONST;
        n16++;
    }
    rt_log("[ns] %u UTF-16 constant strings converted\n", n16);
}

void ns_format(Buf *out, const char *fmt, const u32 *w)
{
    u32 wi = 0;
    for (const char *f = fmt; *f;) {
        if (*f != '%') {
            const char *e = strchr(f, '%');
            u32 n = e ? (u32)(e - f) : (u32)strlen(f);
            buf_put(out, f, n);
            f += n;
            continue;
        }
        const char *start = f++;
        if (*f == '%') {
            buf_put(out, "%", 1);
            f++;
            continue;
        }
        const char *q = f;
        while (isdigit((u8)*q))
            q++;
        if (*q == '$' && q > f) {
            wi = (u32)atoi(f) - 1;
            f = q + 1;
        }
        char spec[48];
        u32 k = 0;
        spec[k++] = '%';
        while (*f && strchr("-+ #0'", *f)) {
            if (*f != '\'' && k < 40)
                spec[k++] = *f;
            f++;
        }
        int has_star = 0, star_w = 0, star_p = -1;
        if (*f == '*') {
            has_star = 1;
            star_w = (s32)w[wi++];
            f++;
        } else {
            while (isdigit((u8)*f) && k < 40)
                spec[k++] = *f++;
        }
        if (*f == '.') {
            f++;
            if (*f == '*') {
                star_p = (s32)w[wi++];
                f++;
            } else {
                int p = 0;
                while (isdigit((u8)*f))
                    p = p * 10 + (*f++ - '0');
                star_p = p;
            }
        }
        int ll = 0;
        for (;;) {
            if (*f == 'l' && f[1] == 'l') { ll = 1; f += 2; }
            else if (*f == 'q' || *f == 'j' || *f == 'L') { ll = *f != 'L'; f++; }
            else if (strchr("hlzt", *f) && *f) f++;
            else break;
        }
        char conv = *f ? *f++ : 0;
        char tmp[64];
        if (has_star) {
            snprintf(tmp, sizeof tmp, "%d", star_w);
            for (char *t = tmp; *t && k < 40; t++)
                spec[k++] = *t;
        }
        if (star_p >= 0 && conv != '@') {
            snprintf(tmp, sizeof tmp, ".%d", star_p);
            for (char *t = tmp; *t && k < 40; t++)
                spec[k++] = *t;
        }
        switch (conv) {
        case '@': {
            const char *d = ns_describe(w[wi++]);
            if (star_p >= 0) {
                u32 n = (u32)strlen(d);
                buf_put(out, d, n < (u32)star_p ? n : (u32)star_p);
            } else {
                buf_puts(out, d);
            }
            break;
        }
        case 'd': case 'i': case 'o': case 'u': case 'x': case 'X': case 'D': case 'U': case 'O':
            if (conv >= 'A' && conv <= 'Z' && conv != 'X')
                conv = (char)tolower(conv), ll = 0;
            if (ll) {
                u64 v = (u64)w[wi] | (u64)w[wi + 1] << 32;
                wi += 2;
                spec[k++] = 'l';
                spec[k++] = 'l';
                spec[k++] = conv;
                spec[k] = 0;
                buf_printf(out, spec, v);
            } else {
                spec[k++] = conv;
                spec[k] = 0;
                buf_printf(out, spec, w[wi++]);
            }
            break;
        case 'c':
            spec[k++] = 'c';
            spec[k] = 0;
            buf_printf(out, spec, (int)(u8)w[wi++]);
            break;
        case 'C': {
            char o[4];
            buf_put(out, o, utf8_enc(w[wi++] & 0xFFFF, o));
            break;
        }
        case 'f': case 'F': case 'e': case 'E': case 'g': case 'G': case 'a': case 'A': {
            double d = bits2d((u64)w[wi] | (u64)w[wi + 1] << 32);
            wi += 2;
            spec[k++] = conv;
            spec[k] = 0;
            buf_printf(out, spec, d);
            break;
        }
        case 's': {
            u32 p = w[wi++];
            spec[k++] = 's';
            spec[k] = 0;
            buf_printf(out, spec, p ? (const char *)GP(p) : "(null)");
            break;
        }
        case 'S': {
            u32 p = w[wi++];
            u32 n = 0;
            if (p)
                while (((const u16 *)GP(p))[n])
                    n++;
            from16(out, p ? (const u16 *)GP(p) : NULL, n);
            break;
        }
        case 'p':
            buf_printf(out, "0x%x", w[wi++]);
            break;
        case 'n':
            wi++;
            break;
        default:
            buf_put(out, start, (u32)(f - start));
            break;
        }
    }
}

static id format_words(const char *fmt, const u32 *w, int mut)
{
    Buf b = {0};
    ns_format(&b, fmt, w);
    id s = str_make(b.p, b.n, mut);
    buf_free(&b);
    return s;
}

void h_NSLog(u32 fmt, const u32 *va)
{
    Buf b = {0};
    ns_format(&b, ns_utf8(fmt), va);
    rt_log("[NSLog] %s\n", b.p ? b.p : "");
    buf_free(&b);
}

typedef struct { u32 isa; u8 *bits; } CSet;

static id cset_new(void)
{
    id o = ns_alloc(cls_cset, sizeof(CSet));
    ((CSet *)GP(o))->bits = calloc(1, 8192);
    return o;
}
static void cset_add(id o, u32 cp)
{
    if (cp < 0x10000)
        ((CSet *)GP(o))->bits[cp >> 3] |= (u8)(1 << (cp & 7));
}
static int cset_has(id o, u32 cp)
{
    if (!o || rd32(o) != cls_cset)
        return 0;
    return cp < 0x10000 && (((CSet *)GP(o))->bits[cp >> 3] >> (cp & 7) & 1);
}
static void cset_add_str(id o, id s)
{
    const char *p = ns_utf8(s);
    u32 n = ns_utf8_len(s);
    for (u32 i = 0, l; i < n; i += l)
        cset_add(o, utf8_dec((const u8 *)p + i, n - i, &l));
}

static id cset_where(int (*pred)(int))
{
    id o = cset_new();
    for (u32 c = 0; c < 128; c++)
        if (pred((int)c))
            cset_add(o, c);
    return objc_autorelease(o);
}
static int p_ws(int c) { return c == ' ' || c == '\t'; }
static int p_wsnl(int c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == 0x0B || c == 0x0C; }
static int p_nl(int c) { return c == '\n' || c == '\r'; }

static void cs_whitespace(CPU *c)
{
    id o = cset_where(p_ws);
    cset_add(o, 0xA0);
    ret_i(c, o);
}
static void cs_whitespace_nl(CPU *c)
{
    id o = cset_where(p_wsnl);
    cset_add(o, 0xA0);
    cset_add(o, 0x85);
    cset_add(o, 0x2028);
    cset_add(o, 0x2029);
    ret_i(c, o);
}
static void cs_newline(CPU *c) { ret_i(c, cset_where(p_nl)); }
static void cs_digits(CPU *c) { ret_i(c, cset_where(isdigit)); }
static void cs_letters(CPU *c) { ret_i(c, cset_where(isalpha)); }
static void cs_alnum(CPU *c) { ret_i(c, cset_where(isalnum)); }
static void cs_upper(CPU *c) { ret_i(c, cset_where(isupper)); }
static void cs_lower(CPU *c) { ret_i(c, cset_where(islower)); }
static void cs_punct(CPU *c) { ret_i(c, cset_where(ispunct)); }
static void cs_with_string(CPU *c)
{
    id o = cset_new();
    cset_add_str(o, ARG(0));
    ret_i(c, objc_autorelease(o));
}
static void cs_with_range(CPU *c)
{
    id o = cset_new();
    for (u32 i = 0; i < ARG(1); i++)
        cset_add(o, ARG(0) + i);
    ret_i(c, objc_autorelease(o));
}
static void cs_alloc(CPU *c) { ret_i(c, cset_new()); }
static void cs_member(CPU *c) { ret_i(c, cset_has(SELF, ARG(0) & 0xFFFF)); }
static void cs_add_string(CPU *c) { cset_add_str(SELF, ARG(0)); }
static void cs_add_range(CPU *c)
{
    for (u32 i = 0; i < ARG(1); i++)
        cset_add(SELF, ARG(0) + i);
}
static void cs_remove_string(CPU *c)
{
    const char *p = ns_utf8(ARG(0));
    u32 n = ns_utf8_len(ARG(0));
    for (u32 i = 0, l; i < n; i += l) {
        u32 cp = utf8_dec((const u8 *)p + i, n - i, &l);
        if (cp < 0x10000)
            ((CSet *)GP(SELF))->bits[cp >> 3] &= (u8)~(1 << (cp & 7));
    }
}
static void cs_inverted(CPU *c)
{
    id o = cset_new();
    for (u32 i = 0; i < 8192; i++)
        ((CSet *)GP(o))->bits[i] = (u8)~((CSet *)GP(SELF))->bits[i];
    ret_i(c, objc_autorelease(o));
}
static void cs_union(CPU *c)
{
    if (rd32(ARG(0)) == cls_cset)
        for (u32 i = 0; i < 8192; i++)
            ((CSet *)GP(SELF))->bits[i] |= ((CSet *)GP(ARG(0)))->bits[i];
}
static void cs_copy(CPU *c)
{
    id o = cset_new();
    memcpy(((CSet *)GP(o))->bits, ((CSet *)GP(SELF))->bits, 8192);
    ret_i(c, o);
}
static void cs_dealloc(CPU *c)
{
    free(((CSet *)GP(SELF))->bits);
    objc_free_instance(SELF);
}

static const char *const str_cluster[] = {"NSString", "NSMutableString", "__NSCFString", NULL};

static void s_alloc(CPU *c)
{
    id o = ns_cluster_alloc(SELF, str_cluster, cls_cf, sizeof(Str));
    if (rd32(o) == cls_cf) {
        STR(o)->flags = SELF == cls_mstr ? F_MUT : F_IMM;
        str_set(o, "", 0);
    }
    ret_i(c, o);
}

static int fillable(id s) { return s && rd32(s) == cls_cf; }

static void fill(id s, const char *p, u32 n)
{
    if (fillable(s))
        str_set(s, p, n);
}

static int is_mut_cls(u32 cls) { return cls == cls_mstr; }

static id make_for(u32 cls, const char *p, u32 n)
{
    if (cls != cls_str && cls != cls_mstr && cls != cls_cf) {
        id o = msg0(cls, "alloc");
        o = msg1(o, "initWithString:", objc_autorelease(str_make(p, n, 0)));
        return objc_autorelease(o);
    }
    return objc_autorelease(str_make(p, n, is_mut_cls(cls)));
}

static void s_string(CPU *c) { ret_i(c, make_for(SELF, "", 0)); }
static void s_withString(CPU *c)
{
    id s = ARG(0);
    ret_i(c, make_for(SELF, ns_utf8(s), ns_utf8_len(s)));
}
static void s_withUTF8(CPU *c)
{
    u32 p = ARG(0);
    ret_i(c, p ? make_for(SELF, (const char *)GP(p), (u32)strlen(GP(p))) : 0);
}
static void s_withCStringEnc(CPU *c)
{
    u32 p = ARG(0);
    if (!p) {
        ret_i(c, 0);
        return;
    }
    Buf b = {0};
    decode_bytes(&b, GP(p), (u32)strlen(GP(p)), ARG(1) ? ARG(1) : E_UTF8);
    ret_i(c, make_for(SELF, b.p ? b.p : "", b.n));
    buf_free(&b);
}
static void s_withFormat(CPU *c)
{
    u32 w[VA_WORDS];
    id s = format_words(ns_utf8(ARG(0)), va_words(c, 3, w), is_mut_cls(SELF));
    ret_i(c, objc_autorelease(s));
}
static void s_withCharacters(CPU *c)
{
    Buf b = {0};
    from16(&b, (const u16 *)GP(ARG(0)), ARG(1));
    ret_i(c, make_for(SELF, b.p ? b.p : "", b.n));
    buf_free(&b);
}
static void s_withCapacity(CPU *c) { ret_i(c, objc_autorelease(str_make("", 0, 1))); }

static int read_text(const char *path, u32 enc, Buf *b)
{
    u32 n;
    u8 *d = rt_read_file(path, &n);
    if (!d)
        return 0;
    if (n >= 2 && ((d[0] == 0xFF && d[1] == 0xFE) || (d[0] == 0xFE && d[1] == 0xFF)))
        enc = E_UTF16;
    decode_bytes(b, d, n, enc ? enc : E_UTF8);
    free(d);
    return 1;
}

static void s_withContentsOfFile(CPU *c)
{
    Buf b = {0};
    if (!read_text(ns_utf8(ARG(0)), ARG(1), &b)) {
        if (ARG(2))
            wr32(ARG(2), 0);
        ret_i(c, 0);
        return;
    }
    ret_i(c, make_for(SELF, b.p ? b.p : "", b.n));
    buf_free(&b);
}
static void s_withContentsOfFileUsed(CPU *c)
{
    if (ARG(1))
        wr32(ARG(1), E_UTF8);
    Buf b = {0};
    if (!read_text(ns_utf8(ARG(0)), 0, &b)) {
        ret_i(c, 0);
        return;
    }
    ret_i(c, make_for(SELF, b.p ? b.p : "", b.n));
    buf_free(&b);
}
static void s_withContentsOfURL(CPU *c)
{
    id url = ARG(0);
    const char *u = url ? ns_utf8(msg0(url, "path")) : "";
    Buf b = {0};
    if (!*u || !read_text(u, ARG(1), &b)) {
        ret_i(c, 0);
        return;
    }
    ret_i(c, make_for(SELF, b.p ? b.p : "", b.n));
    buf_free(&b);
}
static void s_defaultCStringEncoding(CPU *c) { ret_i(c, E_UTF8); }

static void s_init(CPU *c) { fill(SELF, "", 0); }
static void s_initWithString(CPU *c) { fill(SELF, ns_utf8(ARG(0)), ns_utf8_len(ARG(0))); }
static void s_initWithUTF8(CPU *c)
{
    u32 p = ARG(0);
    if (!p) {
        objc_release(SELF);
        ret_i(c, 0);
        return;
    }
    fill(SELF, GP(p), (u32)strlen(GP(p)));
}
static void s_initWithCStringEnc(CPU *c)
{
    u32 p = ARG(0);
    if (!p) {
        objc_release(SELF);
        ret_i(c, 0);
        return;
    }
    Buf b = {0};
    decode_bytes(&b, GP(p), (u32)strlen(GP(p)), c->r[1] == sel_get("initWithCString:") ? E_UTF8 : ARG(1));
    fill(SELF, b.p ? b.p : "", b.n);
    buf_free(&b);
}
static void s_initWithBytes(CPU *c)
{
    Buf b = {0};
    decode_bytes(&b, GP(ARG(0)), ARG(1), ARG(2));
    fill(SELF, b.p ? b.p : "", b.n);
    buf_free(&b);
}
static void s_initWithData(CPU *c)
{
    u32 n = 0;
    const u8 *p = ARG(0) ? ns_data_bytes(ARG(0), &n) : NULL;
    Buf b = {0};
    decode_bytes(&b, p ? p : (const u8 *)"", n, ARG(1));
    fill(SELF, b.p ? b.p : "", b.n);
    buf_free(&b);
}
static void s_initWithCharacters(CPU *c)
{
    Buf b = {0};
    from16(&b, (const u16 *)GP(ARG(0)), ARG(1));
    fill(SELF, b.p ? b.p : "", b.n);
    buf_free(&b);
}
static void s_initWithFormat(CPU *c)
{
    u32 w[VA_WORDS];
    Buf b = {0};
    ns_format(&b, ns_utf8(ARG(0)), va_words(c, 3, w));
    fill(SELF, b.p ? b.p : "", b.n);
    buf_free(&b);
}
static void s_initWithFormatArgs(CPU *c)
{
    Buf b = {0};
    ns_format(&b, ns_utf8(ARG(0)), (const u32 *)GP(ARG(1)));
    fill(SELF, b.p ? b.p : "", b.n);
    buf_free(&b);
}
static void s_initWithContentsOfFile(CPU *c)
{
    Buf b = {0};
    if (!read_text(ns_utf8(ARG(0)), ARG(1), &b)) {
        objc_release(SELF);
        ret_i(c, 0);
        return;
    }
    fill(SELF, b.p ? b.p : "", b.n);
    buf_free(&b);
}
static void s_initWithCapacity(CPU *c)
{
    if (fillable(SELF))
        STR(SELF)->flags = F_MUT;
}

static void s_dealloc(CPU *c)
{
    if (STR(SELF)->cap)
        free(STR(SELF)->p);
    objc_free_instance(SELF);
}
static void s_const_retain(CPU *c) { (void)c; }
static void s_const_rc(CPU *c) { ret_i(c, 0x7fffffff); }

#define TXT(o) ns_utf8(o)
#define TLEN(o) ns_utf8_len(o)

static void s_length(CPU *c) { ret_i(c, len16(TXT(SELF), TLEN(SELF))); }
static void s_characterAtIndex(CPU *c)
{
    const char *p = TXT(SELF);
    u32 n = TLEN(SELF), idx = ARG(0);
    if (is_ascii(p, n)) {
        ret_i(c, idx < n ? (u8)p[idx] : 0);
        return;
    }
    u32 k;
    u16 *w = to16(p, n, &k);
    ret_i(c, idx < k ? w[idx] : 0);
    free(w);
}
static void s_UTF8String(CPU *c) { ret_i(c, GA(TXT(SELF))); }
static void s_cStringUsingEncoding(CPU *c)
{
    u32 enc = c->r[1] == sel_get("cStringUsingEncoding:") ? ARG(0) : E_UTF8;
    if ((enc == E_UTF8 || enc == E_ASCII || is_ascii(TXT(SELF), TLEN(SELF))) && !wide_enc(enc)) {
        ret_i(c, GA(TXT(SELF)));
        return;
    }
    Buf b = {0};
    encode_str(&b, TXT(SELF), TLEN(SELF), enc);
    buf_put(&b, "\0\0", 2);
    id d = objc_autorelease(ns_data_new(b.p, b.n));
    buf_free(&b);
    ret_i(c, GA(ns_data_bytes(d, NULL)));
}
static void s_getCString(CPU *c)
{
    int full = c->r[1] == sel_get("getCString:maxLength:encoding:");
    u32 dst = ARG(0), max = full ? ARG(1) : 0x7fffffff, enc = full ? ARG(2) : E_UTF8;
    Buf b = {0};
    encode_str(&b, TXT(SELF), TLEN(SELF), enc);
    if (b.n + 1 > max) {
        buf_free(&b);
        ret_i(c, 0);
        return;
    }
    memcpy(GP(dst), b.p ? b.p : "", b.n);
    ((char *)GP(dst))[b.n] = 0;
    buf_free(&b);
    ret_i(c, 1);
}
static void s_getCharacters(CPU *c)
{
    u32 k;
    u16 *w = to16(TXT(SELF), TLEN(SELF), &k);
    u32 loc = 0, len = k;
    if (c->r[1] == sel_get("getCharacters:range:")) {
        loc = ARG(1);
        len = ARG(2);
    }
    if (loc + len <= k)
        memcpy(GP(ARG(0)), w + loc, 2 * (size_t)len);
    free(w);
}
static void s_lengthOfBytes(CPU *c)
{
    Buf b = {0};
    encode_str(&b, TXT(SELF), TLEN(SELF), ARG(0));
    ret_i(c, b.n);
    buf_free(&b);
}
static void s_maxLengthOfBytes(CPU *c) { ret_i(c, 3 * len16(TXT(SELF), TLEN(SELF)) + 1); }
static void s_getBytesFull(CPU *c)
{
    u32 buf = ARG(0), max = ARG(1), used = ARG(2), enc = ARG(3), loc = ARG(5), len = ARG(6), rem = ARG(7);
    const char *p = TXT(SELF);
    u32 n = TLEN(SELF), a = off16(p, n, loc), e = off16(p, n, loc + len);
    Buf b = {0};
    encode_str(&b, p + a, e - a, enc);
    u32 k = b.n < max ? b.n : max;
    if (buf)
        memcpy(GP(buf), b.p ? b.p : "", k);
    if (used)
        wr32(used, k);
    if (rem) {
        wr32(rem, loc + len);
        wr32(rem + 4, 0);
    }
    buf_free(&b);
    ret_i(c, 1);
}
static void s_description(CPU *c) { (void)c; }
static void s_copy(CPU *c)
{
    id s = SELF;
    if (fillable(s) && STR(s)->flags == F_MUT)
        ret_i(c, str_make(STR(s)->p, STR(s)->n, 0));
    else if (ns_is_string(s))
        ret_i(c, objc_retain(s));
    else
        ret_i(c, str_make(TXT(s), TLEN(s), 0));
}
static void s_mutableCopy(CPU *c) { ret_i(c, str_make(TXT(SELF), TLEN(SELF), 1)); }
static void s_hash(CPU *c) { ret_i(c, ns_hash_bytes(TXT(SELF), TLEN(SELF))); }
static void s_isEqual(CPU *c)
{
    id o = ARG(0);
    ret_i(c, o == SELF || (o && (ns_is_string(o) || objc_is_kind(o, cls_str)) && ns_str_eq(SELF, o)));
}
static void s_isEqualToString(CPU *c) { ret_i(c, ns_str_eq(SELF, ARG(0))); }

static int ci_cmp(const char *a, u32 na, const char *b, u32 nb)
{
    for (u32 i = 0; i < na && i < nb; i++) {
        int x = tolower((u8)a[i]), y = tolower((u8)b[i]);
        if (x != y)
            return x < y ? -1 : 1;
    }
    return na < nb ? -1 : na > nb;
}

static int num_cmp(const char *a, u32 na, const char *b, u32 nb, int ci)
{
    u32 i = 0, j = 0;
    while (i < na && j < nb) {
        if (isdigit((u8)a[i]) && isdigit((u8)b[j])) {
            u32 i0 = i, j0 = j;
            while (i < na && a[i] == '0') i++;
            while (j < nb && b[j] == '0') j++;
            u32 is = i, js = j;
            while (i < na && isdigit((u8)a[i])) i++;
            while (j < nb && isdigit((u8)b[j])) j++;
            if (i - is != j - js)
                return i - is < j - js ? -1 : 1;
            int d = memcmp(a + is, b + js, i - is);
            if (d)
                return d < 0 ? -1 : 1;
            (void)i0; (void)j0;
            continue;
        }
        int x = ci ? tolower((u8)a[i]) : (u8)a[i], y = ci ? tolower((u8)b[j]) : (u8)b[j];
        if (x != y)
            return x < y ? -1 : 1;
        i++, j++;
    }
    return (na - i) < (nb - j) ? -1 : (na - i) > (nb - j);
}

static int str_cmp(id a, id b, u32 opts)
{
    const char *p = TXT(a), *q = TXT(b);
    u32 n = TLEN(a), m = TLEN(b);
    if (opts & 64)
        return num_cmp(p, n, q, m, opts & 1);
    if (opts & 1)
        return ci_cmp(p, n, q, m);
    int d = memcmp(p, q, n < m ? n : m);
    return d ? (d < 0 ? -1 : 1) : (n < m ? -1 : n > m);
}
static void s_compare(CPU *c)
{
    u32 opts = c->r[1] == sel_get("compare:") ? 0 : ARG(1);
    ret_i(c, (u32)str_cmp(SELF, ARG(0), opts));
}
static void s_caseInsensitiveCompare(CPU *c) { ret_i(c, (u32)str_cmp(SELF, ARG(0), 1)); }
static void s_hasPrefix(CPU *c)
{
    u32 n = TLEN(SELF), m = TLEN(ARG(0));
    ret_i(c, m <= n && m && !memcmp(TXT(SELF), TXT(ARG(0)), m));
}
static void s_hasSuffix(CPU *c)
{
    u32 n = TLEN(SELF), m = TLEN(ARG(0));
    ret_i(c, m <= n && m && !memcmp(TXT(SELF) + n - m, TXT(ARG(0)), m));
}

static NSRange str_find(id s, id needle, u32 opts, u32 rloc, u32 rlen)
{
    NSRange r = {NS_NOT_FOUND, 0};
    const char *p = TXT(s), *q = TXT(needle);
    u32 n = TLEN(s), m = TLEN(needle);
    u32 a = off16(p, n, rloc), e = rlen == 0xFFFFFFFFu ? n : off16(p, n, rloc + rlen);
    if (!m || e - a < m)
        return r;
    int ci = opts & 1, back = opts & 4, anch = opts & 8;
    for (u32 k = 0; k + m <= e - a; k++) {
        u32 i = back ? e - m - k : a + k;
        int eq = ci ? !ci_cmp(p + i, m, q, m) : !memcmp(p + i, q, m);
        if (eq) {
            r.loc = idx16(p, n, i);
            r.len = len16(q, m);
            return r;
        }
        if (anch)
            break;
    }
    return r;
}

static void s_rangeOfString(CPU *c)
{
    SEL sel = c->r[2];
    u32 opts = sel == sel_get("rangeOfString:") ? 0 : ST_ARG(1);
    u32 loc = 0, len = 0xFFFFFFFFu;
    if (sel == sel_get("rangeOfString:options:range:")) {
        loc = ST_ARG(2);
        len = ST_ARG(3);
    }
    NSRange r = str_find(ST_SELF, ST_ARG(0), opts, loc, len);
    wr32(ST_RET, r.loc);
    wr32(ST_RET + 4, r.len);
}
static void s_rangeOfCharacterFromSet(CPU *c)
{
    const char *p = TXT(ST_SELF);
    u32 n = TLEN(ST_SELF), opts = c->r[2] == sel_get("rangeOfCharacterFromSet:") ? 0 : ST_ARG(1);
    u32 loc = NS_NOT_FOUND, len = 0, found = NS_NOT_FOUND;
    for (u32 i = 0, l; i < n; i += l) {
        u32 cp = utf8_dec((const u8 *)p + i, n - i, &l);
        if (cset_has(ST_ARG(0), cp)) {
            found = i;
            len = cp >= 0x10000 ? 2 : 1;
            if (!(opts & 4))
                break;
        }
    }
    if (found != NS_NOT_FOUND)
        loc = idx16(p, n, found);
    wr32(ST_RET, loc);
    wr32(ST_RET + 4, loc == NS_NOT_FOUND ? 0 : len);
}

static id sub(id s, u32 loc, u32 len)
{
    const char *p = TXT(s);
    u32 n = TLEN(s), a = off16(p, n, loc), e = off16(p, n, loc + len);
    if (e < a)
        e = a;
    return objc_autorelease(str_make(p + a, e - a, 0));
}
static void s_substringFromIndex(CPU *c)
{
    u32 L = len16(TXT(SELF), TLEN(SELF));
    ret_i(c, sub(SELF, ARG(0), ARG(0) <= L ? L - ARG(0) : 0));
}
static void s_substringToIndex(CPU *c) { ret_i(c, sub(SELF, 0, ARG(0))); }
static void s_substringWithRange(CPU *c) { ret_i(c, sub(SELF, ARG(0), ARG(1))); }

static id concat(const char *a, u32 na, const char *b, u32 nb)
{
    id s = str_make(a, na, 0);
    ns_string_append(s, b, nb);
    return objc_autorelease(s);
}
static void s_byAppendingString(CPU *c) { ret_i(c, concat(TXT(SELF), TLEN(SELF), TXT(ARG(0)), TLEN(ARG(0)))); }
static void s_byAppendingFormat(CPU *c)
{
    u32 w[VA_WORDS];
    Buf b = {0};
    ns_format(&b, TXT(ARG(0)), va_words(c, 3, w));
    ret_i(c, concat(TXT(SELF), TLEN(SELF), b.p ? b.p : "", b.n));
    buf_free(&b);
}

static id replace_all(id s, id find, id repl, u32 opts, u32 *count)
{
    const char *p = TXT(s), *q = TXT(find), *r = TXT(repl);
    u32 n = TLEN(s), m = TLEN(find), rn = TLEN(repl);
    Buf b = {0};
    u32 k = 0;
    for (u32 i = 0; i < n;) {
        if (m && i + m <= n && ((opts & 1) ? !ci_cmp(p + i, m, q, m) : !memcmp(p + i, q, m))) {
            buf_put(&b, r, rn);
            i += m;
            k++;
        } else {
            buf_put(&b, p + i, 1);
            i++;
        }
    }
    if (count)
        *count = k;
    id t = str_make(b.p ? b.p : "", b.n, 0);
    buf_free(&b);
    return t;
}
static void s_byReplacingOccurrences(CPU *c)
{
    u32 opts = c->r[1] == sel_get("stringByReplacingOccurrencesOfString:withString:") ? 0 : ARG(2);
    ret_i(c, objc_autorelease(replace_all(SELF, ARG(0), ARG(1), opts, NULL)));
}
static void s_byReplacingRange(CPU *c)
{
    const char *p = TXT(SELF);
    u32 n = TLEN(SELF), a = off16(p, n, ARG(0)), e = off16(p, n, ARG(0) + ARG(1));
    id s = str_make(p, a, 0);
    ns_string_append(s, TXT(ARG(2)), TLEN(ARG(2)));
    ns_string_append(s, p + e, n - e);
    ret_i(c, objc_autorelease(s));
}
static void s_byTrimming(CPU *c)
{
    const char *p = TXT(SELF);
    u32 n = TLEN(SELF), a = 0, e = n, l;
    while (a < e && cset_has(ARG(0), utf8_dec((const u8 *)p + a, e - a, &l)))
        a += l;
    while (e > a) {
        u32 b = e - 1;
        while (b > a && ((u8)p[b] & 0xC0) == 0x80)
            b--;
        if (!cset_has(ARG(0), utf8_dec((const u8 *)p + b, e - b, &l)))
            break;
        e = b;
    }
    ret_i(c, objc_autorelease(str_make(p + a, e - a, 0)));
}
static void s_byPadding(CPU *c)
{
    u32 want = ARG(0), start = ARG(2);
    const char *p = TXT(SELF), *pad = TXT(ARG(1));
    u32 n = TLEN(SELF), pn = TLEN(ARG(1)), L = len16(p, n);
    if (want <= L) {
        ret_i(c, sub(SELF, 0, want));
        return;
    }
    id s = str_make(p, n, 0);
    for (u32 i = 0; i < want - L && pn; i++)
        ns_string_append(s, pad + (start + i) % pn, 1);
    ret_i(c, objc_autorelease(s));
}
static void s_components(CPU *c)
{
    const char *p = TXT(SELF), *q = TXT(ARG(0));
    u32 n = TLEN(SELF), m = TLEN(ARG(0));
    id a = ns_array_new(NULL, 0);
    u32 s = 0;
    for (u32 i = 0; m && i + m <= n;) {
        if (!memcmp(p + i, q, m)) {
            ns_array_add(a, objc_autorelease(str_make(p + s, i - s, 0)));
            i += m;
            s = i;
        } else {
            i++;
        }
    }
    ns_array_add(a, objc_autorelease(str_make(p + s, n - s, 0)));
    ret_i(c, objc_autorelease(a));
}
static void s_componentsBySet(CPU *c)
{
    const char *p = TXT(SELF);
    u32 n = TLEN(SELF), s = 0, l;
    id a = ns_array_new(NULL, 0);
    for (u32 i = 0; i < n; i += l)
        if (cset_has(ARG(0), utf8_dec((const u8 *)p + i, n - i, &l))) {
            ns_array_add(a, objc_autorelease(str_make(p + s, i - s, 0)));
            s = i + l;
        }
    ns_array_add(a, objc_autorelease(str_make(p + s, n - s, 0)));
    ret_i(c, objc_autorelease(a));
}
static void map_case(CPU *c, int up)
{
    id s = str_make(TXT(SELF), TLEN(SELF), 0);
    Str *t = STR(s);
    int word_start = 1;
    for (u32 i = 0; i < t->n; i++) {
        u8 ch = (u8)t->p[i];
        if (up == 2) {
            t->p[i] = (char)(word_start ? toupper(ch) : tolower(ch));
            word_start = isspace(ch);
        } else if (ch < 0x80) {
            t->p[i] = (char)(up ? toupper(ch) : tolower(ch));
        }
    }
    ret_i(c, objc_autorelease(s));
}
static void s_lower(CPU *c) { map_case(c, 0); }
static void s_upper(CPU *c) { map_case(c, 1); }
static void s_capitalized(CPU *c) { map_case(c, 2); }

static const char *skip_ws(const char *p)
{
    while (isspace((u8)*p))
        p++;
    return p;
}
static void s_intValue(CPU *c)
{
    long long v = strtoll(skip_ws(TXT(SELF)), NULL, 10);
    ret_i(c, (u32)(v > 0x7fffffff ? 0x7fffffff : v < -0x7fffffffLL - 1 ? 0x80000000u : (u32)v));
}
static void s_longLongValue(CPU *c) { ret_l(c, (u64)strtoll(skip_ws(TXT(SELF)), NULL, 10)); }
static void s_floatValue(CPU *c) { ret_f(c, (float)strtod(skip_ws(TXT(SELF)), NULL)); }
static void s_doubleValue(CPU *c) { ret_d(c, strtod(skip_ws(TXT(SELF)), NULL)); }
static void s_boolValue(CPU *c)
{
    const char *p = skip_ws(TXT(SELF));
    if (*p == '+' || *p == '-')
        p++;
    while (*p == '0')
        p++;
    ret_i(c, *p && strchr("YyTt123456789", *p) != NULL);
}

static void s_dataUsingEncoding(CPU *c)
{
    Buf b = {0};
    encode_str(&b, TXT(SELF), TLEN(SELF), ARG(0));
    ret_i(c, objc_autorelease(ns_data_new(b.p ? b.p : "", b.n)));
    buf_free(&b);
}
static void s_writeToFile(CPU *c)
{
    u32 enc = c->r[1] == sel_get("writeToFile:atomically:") ? E_UTF8 : ARG(2);
    Buf b = {0};
    encode_str(&b, TXT(SELF), TLEN(SELF), enc);
    ret_i(c, rt_write_file(TXT(ARG(0)), b.p ? b.p : "", b.n));
    buf_free(&b);
}

static u32 trim_slashes(const char *p, u32 n)
{
    while (n > 1 && p[n - 1] == '/')
        n--;
    return n;
}
static void s_lastPathComponent(CPU *c)
{
    const char *p = TXT(SELF);
    u32 n = trim_slashes(p, TLEN(SELF)), s = n;
    if (n == 1 && p[0] == '/') {
        ret_i(c, ns_string("/"));
        return;
    }
    while (s > 0 && p[s - 1] != '/')
        s--;
    ret_i(c, objc_autorelease(str_make(p + s, n - s, 0)));
}
static void s_deletingLastPathComponent(CPU *c)
{
    const char *p = TXT(SELF);
    u32 n = trim_slashes(p, TLEN(SELF)), s = n;
    while (s > 0 && p[s - 1] != '/')
        s--;
    if (s == 0) {
        ret_i(c, ns_string(""));
        return;
    }
    s = trim_slashes(p, s);
    if (s > 1 && p[s - 1] == '/')
        s--;
    ret_i(c, objc_autorelease(str_make(p, s, 0)));
}
static u32 ext_dot(const char *p, u32 n)
{
    for (u32 i = n; i > 0; i--) {
        if (p[i - 1] == '/')
            return n;
        if (p[i - 1] == '.')
            return i - 1 > 0 && p[i - 2] != '/' ? i - 1 : n;
    }
    return n;
}
static void s_pathExtension(CPU *c)
{
    const char *p = TXT(SELF);
    u32 n = trim_slashes(p, TLEN(SELF)), d = ext_dot(p, n);
    ret_i(c, objc_autorelease(str_make(d < n ? p + d + 1 : "", d < n ? n - d - 1 : 0, 0)));
}
static void s_deletingPathExtension(CPU *c)
{
    const char *p = TXT(SELF);
    u32 n = trim_slashes(p, TLEN(SELF));
    ret_i(c, objc_autorelease(str_make(p, ext_dot(p, n), 0)));
}
static id path_join(const char *a, u32 na, const char *b, u32 nb)
{
    na = trim_slashes(a, na);
    while (nb && b[0] == '/' && na)
        b++, nb--;
    id s = str_make(a, na, 0);
    if (na && nb && a[na - 1] != '/')
        ns_string_append(s, "/", 1);
    ns_string_append(s, b, trim_slashes(b, nb));
    return objc_autorelease(s);
}
static void s_appendingPathComponent(CPU *c)
{
    ret_i(c, path_join(TXT(SELF), TLEN(SELF), TXT(ARG(0)), TLEN(ARG(0))));
}
static void s_appendingPathExtension(CPU *c)
{
    const char *p = TXT(SELF);
    id s = str_make(p, trim_slashes(p, TLEN(SELF)), 0);
    ns_string_append(s, ".", 1);
    ns_string_append(s, TXT(ARG(0)), TLEN(ARG(0)));
    ret_i(c, objc_autorelease(s));
}
static void s_pathComponents(CPU *c)
{
    const char *p = TXT(SELF);
    u32 n = TLEN(SELF), i = 0;
    id a = ns_array_new(NULL, 0);
    if (n && p[0] == '/')
        ns_array_add(a, ns_string("/"));
    while (i < n) {
        while (i < n && p[i] == '/')
            i++;
        u32 s = i;
        while (i < n && p[i] != '/')
            i++;
        if (i > s)
            ns_array_add(a, objc_autorelease(str_make(p + s, i - s, 0)));
    }
    if (n > 1 && p[n - 1] == '/')
        ns_array_add(a, ns_string("/"));
    ret_i(c, objc_autorelease(a));
}
static void s_pathWithComponents(CPU *c)
{
    id arr = ARG(0);
    Buf b = {0};
    for (u32 i = 0, k = ns_array_count(arr); i < k; i++) {
        const char *s = ns_utf8(ns_array_at(arr, i));
        if (b.n && b.p[b.n - 1] != '/')
            buf_put(&b, "/", 1);
        buf_puts(&b, s);
    }
    ret_i(c, objc_autorelease(str_make(b.p ? b.p : "", b.n, 0)));
    buf_free(&b);
}
static void s_isAbsolutePath(CPU *c) { ret_i(c, TXT(SELF)[0] == '/' || TXT(SELF)[0] == '~'); }
static void s_standardizingPath(CPU *c)
{
    const char *p = TXT(SELF);
    Buf in = {0};
    if (p[0] == '~') {
        buf_puts(&in, rt_guest_home);
        p++;
    }
    buf_puts(&in, p);
    char *parts[256];
    int np = 0, abs = in.p && in.p[0] == '/';
    for (char *t = strtok(in.p ? in.p : (char *)"", "/"); t && np < 256; t = strtok(NULL, "/")) {
        if (!strcmp(t, "."))
            continue;
        if (!strcmp(t, "..") && np > 0 && strcmp(parts[np - 1], "..")) {
            np--;
            continue;
        }
        parts[np++] = t;
    }
    Buf out = {0};
    if (abs)
        buf_put(&out, "/", 1);
    for (int i = 0; i < np; i++) {
        if (i)
            buf_put(&out, "/", 1);
        buf_puts(&out, parts[i]);
    }
    ret_i(c, objc_autorelease(str_make(out.p ? out.p : "", out.n, 0)));
    buf_free(&in);
    buf_free(&out);
}
static void s_fileSystemRepresentation(CPU *c) { ret_i(c, GA(TXT(SELF))); }

static void s_addingPercentEscapes(CPU *c)
{
    const char *p = TXT(SELF);
    u32 n = TLEN(SELF);
    Buf b = {0};
    for (u32 i = 0; i < n; i++) {
        u8 ch = (u8)p[i];
        if (ch < 0x21 || ch >= 0x7F || strchr("\"%<>[\\]^`{|}", ch))
            buf_printf(&b, "%%%02X", ch);
        else
            buf_put(&b, &p[i], 1);
    }
    ret_i(c, objc_autorelease(str_make(b.p ? b.p : "", b.n, 0)));
    buf_free(&b);
}
static int hexv(int ch) { return isdigit(ch) ? ch - '0' : isxdigit(ch) ? (tolower(ch) - 'a' + 10) : -1; }
static void s_replacingPercentEscapes(CPU *c)
{
    const char *p = TXT(SELF);
    u32 n = TLEN(SELF);
    Buf b = {0};
    for (u32 i = 0; i < n; i++) {
        if (p[i] == '%' && i + 2 < n + 0 && hexv((u8)p[i + 1]) >= 0 && hexv((u8)p[i + 2]) >= 0) {
            char ch = (char)(hexv((u8)p[i + 1]) * 16 + hexv((u8)p[i + 2]));
            buf_put(&b, &ch, 1);
            i += 2;
        } else {
            buf_put(&b, &p[i], 1);
        }
    }
    ret_i(c, objc_autorelease(str_make(b.p ? b.p : "", b.n, 0)));
    buf_free(&b);
}

static void need_host(id s, const char *what)
{
    if (!fillable(s))
        rt_fatal("-[%s %s] on a string the host did not make", objc_class_name(rd32(s)), what);
}
static void m_appendString(CPU *c)
{
    need_host(SELF, "appendString:");
    id o = ARG(0);
    ns_string_append(SELF, TXT(o), TLEN(o));
}
static void m_appendFormat(CPU *c)
{
    need_host(SELF, "appendFormat:");
    u32 w[VA_WORDS];
    Buf b = {0};
    ns_format(&b, TXT(ARG(0)), va_words(c, 3, w));
    ns_string_append(SELF, b.p ? b.p : "", b.n);
    buf_free(&b);
}
static void m_setString(CPU *c)
{
    need_host(SELF, "setString:");
    char *t = strdup(TXT(ARG(0)));
    str_set(SELF, t, (u32)strlen(t));
    free(t);
}
static void m_replaceRange(CPU *c)
{
    need_host(SELF, "replaceCharactersInRange:");
    SEL sel = c->r[1];
    u32 loc, len;
    id with;
    if (sel == sel_get("insertString:atIndex:")) {
        with = ARG(0);
        loc = ARG(1);
        len = 0;
    } else {
        loc = ARG(0);
        len = ARG(1);
        with = sel == sel_get("deleteCharactersInRange:") ? 0 : ARG(2);
    }
    Str *t = STR(SELF);
    u32 a = off16(t->p, t->n, loc), e = off16(t->p, t->n, loc + len);
    Buf b = {0};
    buf_put(&b, t->p, a);
    if (with)
        buf_put(&b, TXT(with), TLEN(with));
    buf_put(&b, t->p + e, t->n - e);
    str_set(SELF, b.p ? b.p : "", b.n);
    buf_free(&b);
}
static void m_replaceOccurrences(CPU *c)
{
    need_host(SELF, "replaceOccurrencesOfString:");
    u32 k = 0;
    id t = replace_all(SELF, ARG(0), ARG(1), ARG(2), &k);
    str_set(SELF, STR(t)->p, STR(t)->n);
    objc_release(t);
    ret_i(c, k);
}

static void o_description(CPU *c) { ret_i(c, ns_stringf("<%s: 0x%08x>", objc_class_name(rd32(SELF)), SELF)); }
static void o_class_description(CPU *c) { ret_i(c, ns_string(objc_class_name(SELF))); }

u32 h_CFStringGetCString(u32 s, u32 buf, u32 size, u32 enc)
{
    Buf b = {0};
    encode_str(&b, TXT(s), TLEN(s), enc_from_cf(enc));
    int ok = b.n + 1 <= size;
    if (ok) {
        memcpy(GP(buf), b.p ? b.p : "", b.n);
        ((char *)GP(buf))[b.n] = 0;
    }
    buf_free(&b);
    return (u32)ok;
}

void ns_init_strings(void)
{
    cls_str = ns_class("NSString");
    cls_mstr = ns_class("NSMutableString");
    cls_cf = ns_class("__NSCFString");
    cls_const = ns_class("__NSCFConstantString");
    cls_cset = ns_class("NSCharacterSet");
    ns_class("NSMutableCharacterSet");

    static const NsMethod obj[] = {
        {"description", o_description, 0}, {"debugDescription", o_description, 0},
        {"description", o_class_description, 1}, {NULL, NULL, 0}};
    ns_methods("NSObject", obj);

    static const NsMethod str[] = {
        {"alloc", s_alloc, 1}, {"allocWithZone:", s_alloc, 1},
        {"string", s_string, 1}, {"stringWithString:", s_withString, 1},
        {"stringWithUTF8String:", s_withUTF8, 1}, {"stringWithCString:", s_withUTF8, 1},
        {"stringWithCString:encoding:", s_withCStringEnc, 1}, {"stringWithFormat:", s_withFormat, 1},
        {"localizedStringWithFormat:", s_withFormat, 1}, {"stringWithCharacters:length:", s_withCharacters, 1},
        {"stringWithContentsOfFile:encoding:error:", s_withContentsOfFile, 1},
        {"stringWithContentsOfFile:usedEncoding:error:", s_withContentsOfFileUsed, 1},
        {"stringWithContentsOfURL:encoding:error:", s_withContentsOfURL, 1},
        {"stringWithCapacity:", s_withCapacity, 1}, {"pathWithComponents:", s_pathWithComponents, 1},
        {"defaultCStringEncoding", s_defaultCStringEncoding, 1},
        {"init", s_init, 0}, {"initWithString:", s_initWithString, 0}, {"initWithUTF8String:", s_initWithUTF8, 0},
        {"initWithCString:", s_initWithCStringEnc, 0}, {"initWithCString:encoding:", s_initWithCStringEnc, 0},
        {"initWithBytes:length:encoding:", s_initWithBytes, 0}, {"initWithData:encoding:", s_initWithData, 0},
        {"initWithCharacters:length:", s_initWithCharacters, 0}, {"initWithFormat:", s_initWithFormat, 0},
        {"initWithFormat:arguments:", s_initWithFormatArgs, 0},
        {"initWithContentsOfFile:encoding:error:", s_initWithContentsOfFile, 0},
        {"initWithCapacity:", s_initWithCapacity, 0},
        {"length", s_length, 0}, {"characterAtIndex:", s_characterAtIndex, 0}, {"UTF8String", s_UTF8String, 0},
        {"cString", s_cStringUsingEncoding, 0}, {"lossyCString", s_cStringUsingEncoding, 0},
        {"cStringUsingEncoding:", s_cStringUsingEncoding, 0},
        {"getCString:maxLength:encoding:", s_getCString, 0}, {"getCString:", s_getCString, 0},
        {"getCharacters:", s_getCharacters, 0}, {"getCharacters:range:", s_getCharacters, 0},
        {"lengthOfBytesUsingEncoding:", s_lengthOfBytes, 0},
        {"maximumLengthOfBytesUsingEncoding:", s_maxLengthOfBytes, 0},
        {"getBytes:maxLength:usedLength:encoding:options:range:remainingRange:", s_getBytesFull, 0},
        {"description", s_description, 0}, {"copy", s_copy, 0}, {"copyWithZone:", s_copy, 0},
        {"mutableCopy", s_mutableCopy, 0}, {"mutableCopyWithZone:", s_mutableCopy, 0},
        {"hash", s_hash, 0}, {"isEqual:", s_isEqual, 0}, {"isEqualToString:", s_isEqualToString, 0},
        {"compare:", s_compare, 0}, {"compare:options:", s_compare, 0}, {"compare:options:range:", s_compare, 0},
        {"caseInsensitiveCompare:", s_caseInsensitiveCompare, 0}, {"localizedCompare:", s_compare, 0},
        {"localizedCaseInsensitiveCompare:", s_caseInsensitiveCompare, 0},
        {"hasPrefix:", s_hasPrefix, 0}, {"hasSuffix:", s_hasSuffix, 0},
        {"rangeOfString:", s_rangeOfString, 0}, {"rangeOfString:options:", s_rangeOfString, 0},
        {"rangeOfString:options:range:", s_rangeOfString, 0},
        {"rangeOfCharacterFromSet:", s_rangeOfCharacterFromSet, 0},
        {"rangeOfCharacterFromSet:options:", s_rangeOfCharacterFromSet, 0},
        {"substringFromIndex:", s_substringFromIndex, 0}, {"substringToIndex:", s_substringToIndex, 0},
        {"substringWithRange:", s_substringWithRange, 0},
        {"stringByAppendingString:", s_byAppendingString, 0}, {"stringByAppendingFormat:", s_byAppendingFormat, 0},
        {"stringByReplacingOccurrencesOfString:withString:", s_byReplacingOccurrences, 0},
        {"stringByReplacingOccurrencesOfString:withString:options:range:", s_byReplacingOccurrences, 0},
        {"stringByReplacingCharactersInRange:withString:", s_byReplacingRange, 0},
        {"stringByTrimmingCharactersInSet:", s_byTrimming, 0},
        {"stringByPaddingToLength:withString:startingAtIndex:", s_byPadding, 0},
        {"componentsSeparatedByString:", s_components, 0},
        {"componentsSeparatedByCharactersInSet:", s_componentsBySet, 0},
        {"lowercaseString", s_lower, 0}, {"uppercaseString", s_upper, 0}, {"capitalizedString", s_capitalized, 0},
        {"intValue", s_intValue, 0}, {"integerValue", s_intValue, 0}, {"longLongValue", s_longLongValue, 0},
        {"floatValue", s_floatValue, 0}, {"doubleValue", s_doubleValue, 0}, {"boolValue", s_boolValue, 0},
        {"dataUsingEncoding:", s_dataUsingEncoding, 0}, {"dataUsingEncoding:allowLossyConversion:", s_dataUsingEncoding, 0},
        {"writeToFile:atomically:", s_writeToFile, 0}, {"writeToFile:atomically:encoding:error:", s_writeToFile, 0},
        {"lastPathComponent", s_lastPathComponent, 0},
        {"stringByDeletingLastPathComponent", s_deletingLastPathComponent, 0},
        {"pathExtension", s_pathExtension, 0}, {"stringByDeletingPathExtension", s_deletingPathExtension, 0},
        {"stringByAppendingPathComponent:", s_appendingPathComponent, 0},
        {"stringByAppendingPathExtension:", s_appendingPathExtension, 0},
        {"pathComponents", s_pathComponents, 0}, {"isAbsolutePath", s_isAbsolutePath, 0},
        {"stringByStandardizingPath", s_standardizingPath, 0}, {"stringByExpandingTildeInPath", s_standardizingPath, 0},
        {"stringByResolvingSymlinksInPath", s_standardizingPath, 0},
        {"fileSystemRepresentation", s_fileSystemRepresentation, 0},
        {"stringByAddingPercentEscapesUsingEncoding:", s_addingPercentEscapes, 0},
        {"stringByReplacingPercentEscapesUsingEncoding:", s_replacingPercentEscapes, 0},
        {NULL, NULL, 0}};
    ns_methods("NSString", str);

    static const NsMethod mstr[] = {
        {"appendString:", m_appendString, 0}, {"appendFormat:", m_appendFormat, 0}, {"setString:", m_setString, 0},
        {"replaceCharactersInRange:withString:", m_replaceRange, 0}, {"insertString:atIndex:", m_replaceRange, 0},
        {"deleteCharactersInRange:", m_replaceRange, 0},
        {"replaceOccurrencesOfString:withString:options:range:", m_replaceOccurrences, 0}, {NULL, NULL, 0}};
    ns_methods("NSMutableString", mstr);

    static const NsMethod cf[] = {{"dealloc", s_dealloc, 0}, {NULL, NULL, 0}};
    ns_methods("__NSCFString", cf);
    static const NsMethod cst[] = {
        {"retain", s_const_retain, 0}, {"release", s_const_retain, 0}, {"autorelease", s_const_retain, 0},
        {"dealloc", s_const_retain, 0}, {"retainCount", s_const_rc, 0}, {NULL, NULL, 0}};
    ns_methods("__NSCFConstantString", cst);

    static const NsMethod cs[] = {
        {"alloc", cs_alloc, 1}, {"allocWithZone:", cs_alloc, 1},
        {"whitespaceCharacterSet", cs_whitespace, 1}, {"whitespaceAndNewlineCharacterSet", cs_whitespace_nl, 1},
        {"newlineCharacterSet", cs_newline, 1}, {"decimalDigitCharacterSet", cs_digits, 1},
        {"letterCharacterSet", cs_letters, 1}, {"alphanumericCharacterSet", cs_alnum, 1},
        {"uppercaseLetterCharacterSet", cs_upper, 1}, {"lowercaseLetterCharacterSet", cs_lower, 1},
        {"punctuationCharacterSet", cs_punct, 1}, {"characterSetWithCharactersInString:", cs_with_string, 1},
        {"characterSetWithRange:", cs_with_range, 1}, {"characterIsMember:", cs_member, 0},
        {"addCharactersInString:", cs_add_string, 0}, {"addCharactersInRange:", cs_add_range, 0},
        {"removeCharactersInString:", cs_remove_string, 0}, {"invertedSet", cs_inverted, 0},
        {"formUnionWithCharacterSet:", cs_union, 0}, {"copyWithZone:", cs_copy, 0},
        {"mutableCopyWithZone:", cs_copy, 0}, {"dealloc", cs_dealloc, 0}, {NULL, NULL, 0}};
    ns_methods("NSCharacterSet", cs);
}
