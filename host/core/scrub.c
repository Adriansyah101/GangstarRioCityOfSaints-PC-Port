#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <wchar.h>
#include "compat.h"
#else
#include <pwd.h>
#include <unistd.h>
#endif

#include "scrub.h"

enum { MAX_HIDE = 16, HIDE_BYTES = 1024, MIN_NAME = 3 };

typedef struct { char s[HIDE_BYTES]; size_t n; const char *tag; int name; } Hide;
static Hide hide[MAX_HIDE];
static int nhide;

static int is_digit(unsigned c) { return c >= '0' && c <= '9'; }
static int is_alpha(unsigned c) { return (c | 0x20) >= 'a' && (c | 0x20) <= 'z'; }
static int is_word(unsigned char c) { return is_digit(c) || is_alpha(c) || c == '_' || c >= 0x80; }

static int same(unsigned a, unsigned b)
{
    return a == b || (is_alpha(a) && is_alpha(b) && (a | 0x20) == (b | 0x20)) ||
           ((a == '/' || a == '\\') && (b == '/' || b == '\\'));
}

static void hide_add(const char *s, const char *tag, int name)
{
    size_t n = strlen(s);
    while (!name && n && (s[n - 1] == '\\' || s[n - 1] == '/'))
        n--;
    if (n < MIN_NAME || n >= HIDE_BYTES || nhide == MAX_HIDE)
        return;
    int at = nhide;
    for (int i = 0; i < nhide; i++) {
        if (hide[i].n == n && !memcmp(hide[i].s, s, n))
            return;
        if (at == nhide && hide[i].n < n)
            at = i;
    }
    memmove(hide + at + 1, hide + at, (size_t)(nhide - at) * sizeof *hide);
    memcpy(hide[at].s, s, n);
    hide[at].s[n] = 0;
    hide[at].n = n;
    hide[at].tag = tag;
    hide[at].name = name;
    nhide++;
}

#ifdef _WIN32
static void hide_wide(const wchar_t *w, const char *tag, int name)
{
    char s[HIDE_BYTES];
    if (WideCharToMultiByte(CP_ACP, 0, w, -1, s, sizeof s, NULL, NULL))
        hide_add(s, tag, name);
    if (WideCharToMultiByte(CP_UTF8, 0, w, -1, s, sizeof s, NULL, NULL))
        hide_add(s, tag, name);
}

static void hide_env(const wchar_t *var, const char *tag, int name)
{
    wchar_t w[HIDE_BYTES];
    DWORD n = GetEnvironmentVariableW(var, w, HIDE_BYTES);
    if (n && n < HIDE_BYTES)
        hide_wide(w, tag, name);
}

void rt_scrub_init(void)
{
    hide_env(L"USERPROFILE", "%USERPROFILE%", 0);
    hide_env(L"HOME", "%HOME%", 0);
    hide_env(L"USERNAME", "%USER%", 1);
    hide_env(L"COMPUTERNAME", "%PC%", 1);
}

void rt_scrub_path(const char *path, const char *tag)
{
    wchar_t w[HIDE_BYTES];
    if (MultiByteToWideChar(CP_ACP, 0, path, -1, w, HIDE_BYTES))
        hide_wide(w, tag, 0);
}
#else
void rt_scrub_init(void)
{
    const char *home = getenv("HOME"), *user = getenv("USER");
    const struct passwd *pw = getpwuid(getuid());
    char host[HIDE_BYTES];
    if (home)
        hide_add(home, "%HOME%", 0);
    if (user)
        hide_add(user, "%USER%", 1);
    if (pw) {
        hide_add(pw->pw_dir, "%HOME%", 0);
        hide_add(pw->pw_name, "%USER%", 1);
    }
    if (!gethostname(host, sizeof host)) {
        host[sizeof host - 1] = 0;
        hide_add(host, "%PC%", 1);
        host[strcspn(host, ".")] = 0;
        hide_add(host, "%PC%", 1);
    }
}

void rt_scrub_path(const char *path, const char *tag) { hide_add(path, tag, 0); }
#endif

static int ip_local(unsigned a, unsigned b)
{
    return a == 0 || a == 10 || a == 127 || a >= 224 || (a == 172 && b >= 16 && b < 32) || (a == 192 && b == 168) ||
           (a == 169 && b == 254) || (a == 100 && b >= 64 && b < 128);
}

static size_t ip_at(const unsigned char *s, size_t n, size_t i)
{
    unsigned part[4];
    size_t k = i;
    if (!is_digit(s[i]) || (i && (is_digit(s[i - 1]) || s[i - 1] == '.')))
        return 0;
    for (int p = 0; p < 4; p++) {
        if (p && (k >= n || s[k++] != '.'))
            return 0;
        size_t first = k;
        part[p] = 0;
        while (k < n && is_digit(s[k]) && k - first < 4)
            part[p] = part[p] * 10 + (s[k++] - '0');
        if (k == first || k - first > 3 || part[p] > 255)
            return 0;
    }
    if (k + 1 < n && s[k] == '.' && is_digit(s[k + 1]))
        return 0;
    return ip_local(part[0], part[1]) ? 0 : k - i;
}

static const Hide *hide_at(const char *s, size_t n, size_t i)
{
    for (const Hide *h = hide; h < hide + nhide; h++) {
        size_t k = 0;
        if (h->n > n - i || (h->name && i && is_word((unsigned char)s[i - 1])))
            continue;
        while (k < h->n && same((unsigned char)s[i + k], (unsigned char)h->s[k]))
            k++;
        if (k == h->n && !(h->name && i + k < n && is_word((unsigned char)s[i + k])))
            return h;
    }
    return NULL;
}

size_t rt_scrub(char *s, size_t n, size_t cap)
{
    for (size_t i = 0; i < n;) {
        const Hide *h = hide_at(s, n, i);
        size_t len = h ? h->n : ip_at((const unsigned char *)s, n, i);
        const char *tag = h ? h->tag : "%IP%";
        size_t nt = strlen(tag);
        if (!len) {
            i++;
            continue;
        }
        if (nt > cap - i)
            return i;
        size_t tail = n - i - len;
        if (tail > cap - i - nt)
            tail = cap - i - nt;
        memmove(s + i + nt, s + i + len, tail);
        memcpy(s + i, tag, nt);
        i += nt;
        n = i + tail;
    }
    return n;
}

#ifdef _WIN32
enum { WHOLE = 1, TAIL = 2, MAX_RUN = 1024, MAX_VALUE = 8192, MAX_ENV = 1024 };

static unsigned unit(const unsigned char *d, size_t at, size_t w)
{
    return w == 1 ? d[at] : d[at] | (unsigned)d[at + 1] << 8;
}

static void blank(unsigned char *d, size_t n, const wchar_t *s, size_t len, size_t w, int grow)
{
    for (size_t o = 0; o + len * w <= n; o++) {
        size_t k = 0, a = o, b = o + len * w;
        while (k < len && same(unit(d, o + k * w, w), s[k]))
            k++;
        if (k < len)
            continue;
        while (grow & WHOLE && a >= w && o - a < MAX_RUN && unit(d, a - w, w) >= ' ')
            a -= w;
        while (grow && b + w <= n && b - o < MAX_RUN && unit(d, b, w) >= ' ')
            b += w;
        for (size_t i = a; i < b; i++)
            d[i] = (i - a) % w ? 0 : '_';
        o = b - 1;
    }
}

static void blank_all(unsigned char *d, size_t n, const wchar_t *s, size_t len, int grow)
{
    static char bytes[MAX_VALUE];
    static wchar_t wide[MAX_VALUE];
    blank(d, n, s, len, 2, grow);
    for (int cp = 0; cp < 2; cp++) {
        int m = WideCharToMultiByte(cp ? CP_UTF8 : CP_ACP, 0, s, (int)len, bytes, sizeof bytes, NULL, NULL);
        if (!m || (cp && (size_t)m == len))
            continue;
        for (int i = 0; i < m; i++)
            wide[i] = (unsigned char)bytes[i];
        blank(d, n, wide, (size_t)m, 1, grow);
    }
}

static size_t hide_to_wide(const Hide *h, wchar_t *w)
{
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, h->s, (int)h->n, w, HIDE_BYTES);
    return (size_t)(n ? n : MultiByteToWideChar(CP_ACP, 0, h->s, (int)h->n, w, HIDE_BYTES));
}

static int longer(const void *a, const void *b)
{
    size_t x = wcslen(*(const wchar_t *const *)a), y = wcslen(*(const wchar_t *const *)b);
    return (x < y) - (x > y);
}

void rt_scrub_dump(unsigned char *d, size_t n)
{
    static const wchar_t *val[MAX_ENV];
    size_t nval = 0;
    wchar_t w[HIDE_BYTES];
    for (int i = 0; i < nhide; i++)
        blank_all(d, n, w, hide_to_wide(&hide[i], w), hide[i].name ? 0 : TAIL);
    wchar_t *env = GetEnvironmentStringsW();
    for (const wchar_t *e = env; e && *e && nval < MAX_ENV; e += wcslen(e) + 1) {
        const wchar_t *v = wcschr(e + 1, L'=');
        if (v && wcslen(v + 1) >= MIN_NAME && wcslen(v + 1) < MAX_VALUE)
            val[nval++] = v + 1;
    }
    qsort(val, nval, sizeof *val, longer);
    for (size_t i = 0; i < nval; i++)
        blank_all(d, n, val[i], wcslen(val[i]), wcschr(val[i], L'\\') ? TAIL : 0);
    if (env)
        FreeEnvironmentStringsW(env);
    for (size_t i = 0; i < n; i++) {
        size_t len = ip_at(d, n, i);
        memset(d + i, '_', len);
    }
}

void rt_scrub_memory(unsigned char *d, size_t n)
{
    wchar_t w[HIDE_BYTES];
    for (int i = 0; i < nhide; i++) {
        size_t len = hide_to_wide(&hide[i], w);
        for (size_t a = 0, b; a < len; a = b + 1) {
            for (b = a; b < len && w[b] != '\\' && w[b] != '/'; b++)
                ;
            if (b - a >= MIN_NAME && !wmemchr(w + a, L':', b - a))
                blank_all(d, n, w + a, b - a, WHOLE);
        }
    }
}
#endif
