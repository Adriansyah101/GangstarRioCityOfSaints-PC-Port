#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "notes.h"

typedef struct {
    const char *s;
    int font;
    uint32_t col;
} Seg;

typedef struct {
    Canvas *c;
    float s;
    int y, w;
} Lay;

static void clean(const char *s, size_t n, char *o, size_t cap)
{
    static const struct {
        const char *from, *to;
    } sub[] = {
        {"\xe2\x86\x92", "->"}, {"\xe2\x80\x94", "-"}, {"\xe2\x80\x93", "-"}, {"\xe2\x80\xa2", "-"},
        {"\xe2\x80\xa6", "..."}, {"\xe2\x80\x98", "'"}, {"\xe2\x80\x99", "'"}, {"\xe2\x80\x9c", "\""},
        {"\xe2\x80\x9d", "\""},
    };
    size_t k = 0;
    const char *e = s + n;
    while (s < e && k + 4 < cap) {
        if (*s == '*' || *s == '`') {
            s++;
            continue;
        }
        if (*s == '[') {
            const char *close = memchr(s, ']', (size_t)(e - s));
            const char *paren = close && close + 1 < e && close[1] == '(' ? memchr(close, ')', (size_t)(e - close)) : NULL;
            if (paren) {
                clean(s + 1, (size_t)(close - s - 1), o + k, cap - k);
                k += strlen(o + k);
                s = paren + 1;
                continue;
            }
        }
        size_t i = 0;
        for (; i < sizeof sub / sizeof *sub; i++) {
            size_t fl = strlen(sub[i].from);
            if ((size_t)(e - s) >= fl && !memcmp(s, sub[i].from, fl)) {
                size_t tl = strlen(sub[i].to);
                if (k + tl + 1 >= cap)
                    goto done;
                memcpy(o + k, sub[i].to, tl);
                k += tl;
                s += fl;
                break;
            }
        }
        if (i == sizeof sub / sizeof *sub)
            o[k++] = *s++;
    }
done:
    o[k] = 0;
}

static void flow(Lay *L, int x0, const Seg *sg, int nseg, float em, float lh)
{
    int x = x0;
    for (int k = 0; k < nseg; k++) {
        const char *p = sg[k].s, *run = NULL, *run_end = NULL;
        int run_x = 0, sp = cv_text_w(" ", 1, em, sg[k].font);
        while (*p) {
            while (*p == ' ')
                p++;
            if (!*p)
                break;
            const char *e = p + strcspn(p, " ");
            int ww = cv_text_w(p, (int)(e - p), em, sg[k].font), nx = x > x0 ? x + sp : x;
            if (x > x0 && nx + ww > L->w) {
                if (run)
                    cv_text(L->c, run_x, L->y, run, (int)(run_end - run), em, sg[k].font, sg[k].col, 1.0f);
                run = NULL;
                L->y += (int)lrintf(lh);
                nx = x0;
            }
            if (!run) {
                run = p;
                run_x = nx;
            }
            run_end = e;
            x = nx + ww;
            p = e;
        }
        if (run)
            cv_text(L->c, run_x, L->y, run, (int)(run_end - run), em, sg[k].font, sg[k].col, 1.0f);
    }
    L->y += (int)lrintf(lh);
}

static void badge(Lay *L, const char *label)
{
    char up[96];
    size_t n = 0;
    for (; label[n] && n + 1 < sizeof up; n++)
        up[n] = (char)(label[n] >= 'a' && label[n] <= 'z' ? label[n] - 32 : label[n]);
    up[n] = 0;
    uint32_t bg = OLIVE, fg = BONE;
    if (strstr(up, "FIX")) {
        bg = LIME;
        fg = CHAR_DEEP;
    } else if (strstr(up, "NEW") || strstr(up, "FEATURE") || strstr(up, "ADD")) {
        bg = GOLD;
        fg = CHAR_DEEP;
    }
    float s = L->s, em = 12 * s;
    int h = (int)lrintf(24 * s), padx = (int)lrintf(11 * s), w = cv_text_w(up, (int)n, em, FONT_BOLD) + 2 * padx;
    if (L->y > 0)
        L->y += (int)lrintf(10 * s);
    cv_fill(L->c, 0, L->y, w, L->y + h, bg, 1.0f);
    cv_fill(L->c, 0, L->y, (int)lrintf(3 * s), L->y + h, 0, 0.25f);
    cv_text_mid(L->c, padx, L->y + h / 2, up, em, FONT_BOLD, fg, 1.0f);
    L->y += h + (int)lrintf(12 * s);
}

static void block(Lay *L, int kind, char *acc)
{
    float s = L->s, em = 16 * s;
    size_t cap = strlen(acc) + 16;
    char *a = malloc(cap), *b = malloc(cap);
    if (!a || !b)
        goto done;
    if (kind == 'i') {
        const char *title = "", *rest = acc;
        char *end = !strncmp(acc, "**", 2) ? strstr(acc + 2, "**") : NULL;
        if (end) {
            *end = 0;
            title = acc + 2;
            rest = end + 2;
        }
        clean(title, strlen(title), a, cap);
        for (size_t al = strlen(a); *rest && strchr(":.,;", *rest) && al + 1 < cap; al++) {
            a[al] = *rest++;
            a[al + 1] = 0;
        }
        clean(rest, strlen(rest), b, cap);
        Seg sg[2] = {{a, FONT_BOLD, BONE}, {b, FONT_TEXT, SAGE}};
        int mid = L->y + (int)lrintf(0.62f * em);
        cv_fill(L->c, (int)lrintf(3 * s), mid - (int)lrintf(3 * s), (int)lrintf(9 * s), mid + (int)lrintf(3 * s),
                GOLD, 1.0f);
        flow(L, (int)lrintf(22 * s), sg, 2, em, 23 * s);
        L->y += (int)lrintf(6 * s);
    } else if (kind == 'h') {
        clean(acc, strlen(acc), a, cap);
        Seg sg = {a, FONT_BOLD, BONE};
        L->y += L->y > 0 ? (int)lrintf(8 * s) : 0;
        flow(L, 0, &sg, 1, 20 * s, 28 * s);
        L->y += (int)lrintf(4 * s);
    } else if (kind == 'c') {
        Seg sg = {acc, FONT_TEXT, SAGE};
        flow(L, (int)lrintf(14 * s), &sg, 1, 14 * s, 20 * s);
    } else {
        clean(acc, strlen(acc), a, cap);
        Seg sg = {a, FONT_TEXT, SAGE};
        flow(L, 0, &sg, 1, em, 23 * s);
        L->y += (int)lrintf(10 * s);
    }
done:
    free(a);
    free(b);
}

int notes_layout(const char *md, Canvas *c, float s, int w)
{
    Lay L = {c, s, 0, w};
    size_t cap = strlen(md) + 2;
    char *acc = malloc(cap), *line = malloc(cap);
    int kind = 0, code = 0;
    size_t an = 0;
    if (!acc || !line)
        goto done;
    acc[0] = 0;
    for (const char *p = md; *p;) {
        size_t n = strcspn(p, "\n");
        memcpy(line, p, n);
        line[n] = 0;
        p += n + (p[n] == '\n');
        while (n && (line[n - 1] == '\r' || line[n - 1] == ' ' || line[n - 1] == '\t'))
            line[--n] = 0;
        char *t = line + strspn(line, " \t");
        if (!strncmp(t, "```", 3) || code) {
            if (kind)
                block(&L, kind, acc);
            kind = 0;
            an = 0;
            if (!strncmp(t, "```", 3))
                code = !code;
            else
                block(&L, 'c', line);
            continue;
        }
        int is_item = (t[0] == '-' || t[0] == '*') && t[1] == ' ';
        if (!*t || !strncmp(t, "#", 1) || is_item || *t == '|') {
            if (kind)
                block(&L, kind, acc);
            kind = 0;
            an = 0;
        }
        if (!*t)
            continue;
        if (!strncmp(t, "###", 3))
            badge(&L, t + 3 + strspn(t + 3, " "));
        else if (*t == '#')
            block(&L, 'h', t + strspn(t, "# "));
        else if (*t == '|') {
            if (strspn(t, "|-: ") == strlen(t))
                continue;
            for (char *q = t; *q; q++)
                *q = *q == '|' ? ' ' : *q;
            block(&L, 'p', t);
        } else {
            const char *add = is_item ? t + 2 : t;
            if (!kind)
                kind = is_item ? 'i' : 'p';
            if (an && an + 1 < cap)
                acc[an++] = ' ';
            size_t al = strlen(add);
            if (an + al >= cap)
                al = cap - an - 1;
            memcpy(acc + an, add, al);
            an += al;
            acc[an] = 0;
        }
    }
    if (kind)
        block(&L, kind, acc);
done:
    free(acc);
    free(line);
    return L.y + (int)lrintf(8 * s);
}
