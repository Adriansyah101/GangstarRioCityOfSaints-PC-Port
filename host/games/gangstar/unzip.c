#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "compat.h"

#include "update.h"

#define ENTRY_CAP (64u << 20)
#define ARCHIVE_CAP (128u << 20)

typedef struct {
    const uint8_t *in;
    size_t inlen, inpos;
    uint32_t bitbuf;
    int bitcnt;
    uint8_t *out;
    size_t outlen, outpos;
} inf;

typedef struct {
    short count[16], symbol[288];
} huff;

static int getbits(inf *s, int need)
{
    uint32_t v = s->bitbuf;
    while (s->bitcnt < need) {
        if (s->inpos >= s->inlen)
            return -1;
        v |= (uint32_t)s->in[s->inpos++] << s->bitcnt;
        s->bitcnt += 8;
    }
    s->bitbuf = v >> need;
    s->bitcnt -= need;
    return (int)(v & ((1u << need) - 1));
}

static int build(huff *h, const uint8_t *length, int n)
{
    short offs[16];
    memset(h->count, 0, sizeof h->count);
    for (int s = 0; s < n; s++)
        h->count[length[s]]++;
    if (h->count[0] == n)
        return 0;
    int left = 1;
    for (int len = 1; len < 16; len++) {
        left = (left << 1) - h->count[len];
        if (left < 0)
            return left;
    }
    offs[1] = 0;
    for (int len = 1; len < 15; len++)
        offs[len + 1] = (short)(offs[len] + h->count[len]);
    for (int s = 0; s < n; s++)
        if (length[s])
            h->symbol[offs[length[s]]++] = (short)s;
    return left;
}

static int decode(inf *s, const huff *h)
{
    int code = 0, first = 0, index = 0;
    for (int len = 1; len < 16; len++) {
        int b = getbits(s, 1);
        if (b < 0)
            return -1;
        code |= b;
        int count = h->count[len];
        if (code - count < first)
            return h->symbol[index + (code - first)];
        index += count;
        first = (first + count) << 1;
        code <<= 1;
    }
    return -1;
}

static int codes(inf *s, const huff *lc, const huff *dc)
{
    static const short lbase[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
                                    35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
    static const short lext[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    static const short dbase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385,
                                    513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    static const short dext[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
    for (;;) {
        int sym = decode(s, lc);
        if (sym < 0)
            return -1;
        if (sym < 256) {
            if (s->outpos >= s->outlen)
                return -1;
            s->out[s->outpos++] = (uint8_t)sym;
            continue;
        }
        if (sym == 256)
            return 0;
        sym -= 257;
        if (sym >= 29)
            return -1;
        int e = getbits(s, lext[sym]);
        if (e < 0)
            return -1;
        size_t len = (size_t)(lbase[sym] + e);
        int d = decode(s, dc);
        if (d < 0 || d >= 30 || (e = getbits(s, dext[d])) < 0)
            return -1;
        size_t dist = (size_t)(dbase[d] + e);
        if (dist > s->outpos || len > s->outlen - s->outpos)
            return -1;
        uint8_t *o = s->out + s->outpos;
        for (size_t k = 0; k < len; k++)
            o[k] = o[(ptrdiff_t)k - (ptrdiff_t)dist];
        s->outpos += len;
    }
}

static int stored(inf *s)
{
    s->bitbuf = 0;
    s->bitcnt = 0;
    if (s->inlen - s->inpos < 4)
        return -1;
    const uint8_t *p = s->in + s->inpos;
    unsigned len = p[0] | p[1] << 8, nlen = p[2] | p[3] << 8;
    s->inpos += 4;
    if (len != (~nlen & 0xffffu) || len > s->inlen - s->inpos || len > s->outlen - s->outpos)
        return -1;
    memcpy(s->out + s->outpos, s->in + s->inpos, len);
    s->inpos += len;
    s->outpos += len;
    return 0;
}

static int fixed(inf *s)
{
    uint8_t l[288];
    huff lc, dc;
    for (int i = 0; i < 288; i++)
        l[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
    build(&lc, l, 288);
    memset(l, 5, 30);
    build(&dc, l, 30);
    return codes(s, &lc, &dc);
}

static int dynamic(inf *s)
{
    static const uint8_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    uint8_t len[320] = {0};
    huff lc, dc;
    int nlen = getbits(s, 5), ndist = getbits(s, 5), ncode = getbits(s, 4);
    if (nlen < 0 || ndist < 0 || ncode < 0)
        return -1;
    nlen += 257, ndist += 1, ncode += 4;
    if (nlen > 286 || ndist > 30)
        return -1;
    for (int i = 0; i < ncode; i++) {
        int v = getbits(s, 3);
        if (v < 0)
            return -1;
        len[order[i]] = (uint8_t)v;
    }
    if (build(&lc, len, 19))
        return -1;
    memset(len, 0, 19);
    for (int idx = 0; idx < nlen + ndist;) {
        int sym = decode(s, &lc);
        if (sym < 0)
            return -1;
        if (sym < 16) {
            len[idx++] = (uint8_t)sym;
            continue;
        }
        int fill = 0, rep;
        if (sym == 16) {
            if (!idx)
                return -1;
            fill = len[idx - 1];
            rep = 3 + getbits(s, 2);
        } else
            rep = sym == 17 ? 3 + getbits(s, 3) : 11 + getbits(s, 7);
        if (rep < 3 || idx + rep > nlen + ndist)
            return -1;
        while (rep--)
            len[idx++] = (uint8_t)fill;
    }
    if (!len[256])
        return -1;
    int e = build(&lc, len, nlen);
    if (e < 0 || (e > 0 && nlen - lc.count[0] != 1))
        return -1;
    e = build(&dc, len + nlen, ndist);
    if (e < 0 || (e > 0 && ndist - dc.count[0] != 1))
        return -1;
    return codes(s, &lc, &dc);
}

static long inflate(const uint8_t *in, size_t n, uint8_t *out, size_t cap)
{
    inf s = {in, n, 0, 0, 0, out, cap, 0};
    int last;
    do {
        last = getbits(&s, 1);
        int type = getbits(&s, 2);
        if (last < 0 || type < 0)
            return -1;
        int err = type == 0 ? stored(&s) : type == 1 ? fixed(&s) : type == 2 ? dynamic(&s) : -1;
        if (err)
            return -1;
    } while (!last);
    return (long)s.outpos;
}

static uint32_t crc32_of(const uint8_t *p, size_t n)
{
    uint32_t c = 0xffffffffu;
    while (n--) {
        c ^= *p++;
        for (int k = 0; k < 8; k++)
            c = c >> 1 ^ (0xedb88320u & (0u - (c & 1)));
    }
    return ~c;
}

static uint8_t *read_all(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb");
    uint8_t *d = NULL;
    long len = -1;
    if (f && !fseek(f, 0, SEEK_END))
        len = ftell(f);
    if (len > 0 && (unsigned long)len <= ARCHIVE_CAP && !fseek(f, 0, SEEK_SET) && (d = malloc((size_t)len)) &&
        fread(d, 1, (size_t)len, f) != (size_t)len) {
        free(d);
        d = NULL;
    }
    if (f)
        fclose(f);
    *n = d ? (size_t)len : 0;
    return d;
}

static uint32_t le16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }
static uint32_t le32(const uint8_t *p) { return le16(p) | le16(p + 2) << 16; }

typedef struct {
    const char *dir;
    const char *const *keep;
    size_t nkeep;
    char top[128];
    unsigned found;
    char *err;
    size_t errn;
} sink;

static int kept_index(sink *k, const char *name, size_t n)
{
    size_t tl = strlen(k->top);
    if (!tl) {
        const char *slash = memchr(name, '/', n);
        if (!slash || (size_t)(slash - name) >= sizeof k->top)
            return -1;
        tl = (size_t)(slash - name);
        memcpy(k->top, name, tl);
        k->top[tl] = 0;
    }
    if (n <= tl + 1 || memcmp(name, k->top, tl) || name[tl] != '/')
        return -1;
    for (size_t i = 0; i < k->nkeep; i++)
        if (strlen(k->keep[i]) == n - tl - 1 && !memcmp(name + tl + 1, k->keep[i], n - tl - 1))
            return (int)i;
    return -1;
}

static int put_file(sink *k, int idx, const uint8_t *d, size_t n)
{
    char path[MAX_PATH];
    int r = snprintf(path, sizeof path, "%s\\%s", k->dir, k->keep[idx]);
    FILE *f = r > 0 && (size_t)r < sizeof path ? fopen(path, "wb") : NULL;
    int ok = f && fwrite(d, 1, n, f) == n;
    if (f)
        ok = !fclose(f) && ok;
    if (!ok)
        snprintf(k->err, k->errn, "could not write %s", k->keep[idx]);
    else
        k->found |= 1u << idx;
    return ok;
}

static int unzip(sink *k, const uint8_t *z, size_t n)
{
    size_t e = n >= 22 ? n - 22 : 0, stop = n > 65557 ? n - 65557 : 0;
    while (e > stop && le32(z + e) != 0x06054b50u)
        e--;
    if (n < 22 || le32(z + e) != 0x06054b50u) {
        snprintf(k->err, k->errn, "not a zip archive");
        return 0;
    }
    uint32_t count = le16(z + e + 10), size = le32(z + e + 12), off = le32(z + e + 16);
    if (off > e || size > e - off) {
        snprintf(k->err, k->errn, "damaged zip directory");
        return 0;
    }
    for (uint32_t i = 0, p = off; i < count; i++) {
        if (e < 46 || p > e - 46 || le32(z + p) != 0x02014b50u) {
            snprintf(k->err, k->errn, "damaged zip directory");
            return 0;
        }
        uint32_t flags = le16(z + p + 8), method = le16(z + p + 10), crc = le32(z + p + 16);
        uint32_t csize = le32(z + p + 20), usize = le32(z + p + 24), nl = le16(z + p + 28);
        uint32_t extra = le16(z + p + 30), cl = le16(z + p + 32), loc = le32(z + p + 42);
        if (nl > e - p - 46) {
            snprintf(k->err, k->errn, "damaged zip directory");
            return 0;
        }
        const char *name = (const char *)z + p + 46;
        p += 46 + nl + extra + cl;
        int idx = kept_index(k, name, nl);
        if (idx < 0)
            continue;
        if ((flags & 1) || (method != 0 && method != 8) || usize > ENTRY_CAP || n < 30 || loc > n - 30 ||
            le32(z + loc) != 0x04034b50u) {
            snprintf(k->err, k->errn, "unsupported zip entry %s", k->keep[idx]);
            return 0;
        }
        size_t data = (size_t)loc + 30 + le16(z + loc + 26) + le16(z + loc + 28);
        if (data > n || csize > n - data) {
            snprintf(k->err, k->errn, "damaged zip entry %s", k->keep[idx]);
            return 0;
        }
        uint8_t *out = malloc(usize ? usize : 1);
        long got = !out ? -1 : method == 0 ? (csize == usize ? (memcpy(out, z + data, usize), (long)usize) : -1)
                                           : inflate(z + data, csize, out, usize);
        int ok = got == (long)usize && crc32_of(out, usize) == crc;
        if (!ok)
            snprintf(k->err, k->errn, "bad data in %s", k->keep[idx]);
        ok = ok && put_file(k, idx, out, usize);
        free(out);
        if (!ok)
            return 0;
    }
    return 1;
}

int upd_extract(const char *archive, const char *dir, const char *const *keep, size_t nkeep, size_t nrequired,
                char *err, size_t n)
{
    sink k = {dir, keep, nkeep, "", 0, err, n};
    size_t len;
    uint8_t *d = read_all(archive, &len);
    if (!d) {
        snprintf(err, n, "could not read the archive");
        return 0;
    }
    int ok = unzip(&k, d, len);
    free(d);
    for (size_t i = 0; ok && i < nrequired; i++)
        if (!(k.found & 1u << i)) {
            snprintf(err, n, "the archive lacks %s", keep[i]);
            ok = 0;
        }
    return ok;
}
