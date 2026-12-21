#include <ctype.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "compat.h"

#include <bcrypt.h>
#include <winhttp.h>

#include "game_hooks.h"
#include "rt.h"
#include "ui.h"
#include "update.h"

#define API_HOST L"api.github.com"
#define API_PATH L"/repos/Adriansyah101/GangstarRioCityOfSaints-PC-Port/releases/latest"
#define AGENT L"GangstarRioCityOfSaints-PC-Port-updater"
#define API_ACCEPT L"Accept: application/vnd.github+json"
#define ANY_ACCEPT L"Accept: application/octet-stream"
#define CHECK_MS 6000
#define DOWNLOAD_MS 20000
#define JSON_CAP (1u << 20)
#define BODY_CAP (64u << 10)
#define SUMS_CAP 16384
#define CHUNK 65536
#define ASSET_PREFIX "GangstarRioCityOfSaints-PC-Port-"
#define ASSET_SUFFIX "-Windows-x86.zip"
#define SUMS_NAME "SHA256SUMS.txt"
#define PATH_ROOM 64
#define HTTP_NO_ANSWER (-1)
#define HTTP_CANCELLED (-2)
#define SIM_BYTES 14890000L
#define SIM_DL_MS 4000
#define SIM_STEP_MS 1500
#define SIM_TICK_MS 50

static const char *const keep[] = {RT_EXE_NAME, "SDL3.dll", "README.md"};
#define NKEEP (sizeof keep / sizeof *keep)
#define NREQUIRED 2

static Release rel;
static int phase, logged = -1, preview;
static volatile long got_bytes, total_bytes;
static volatile LONG cancel;
static char err[160], note[96], dir[MAX_PATH], exe_dir[MAX_PATH];
static const char *preview_path;
static DWORD(WINAPI *job)(void *);

static void set_phase(int p) { __atomic_store_n(&phase, p, __ATOMIC_RELEASE); }
static int phase_now(void) { return __atomic_load_n(&phase, __ATOMIC_ACQUIRE); }

__attribute__((format(printf, 1, 2))) static void fail(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(err, sizeof err, fmt, ap);
    va_end(ap);
    set_phase(UP_FAILED);
}

static int join(char *out, size_t n, const char *a, const char *b)
{
    int r = snprintf(out, n, "%s\\%s", a, b);
    return r >= 0 && (size_t)r < n;
}

static int in_dir(char *out, size_t n, const char *sub, const char *name)
{
    char d[MAX_PATH];
    return join(d, sizeof d, dir, sub) && join(out, n, d, name);
}

static int version_parts(const char *s, long v[3])
{
    if (*s == 'v' || *s == 'V')
        s++;
    for (int k = 0; k < 3; k++) {
        char *end;
        if (!isdigit((unsigned char)*s))
            return 0;
        v[k] = strtol(s, &end, 10);
        s = end;
        if (k < 2 && *s++ != '.')
            return 0;
    }
    return 1;
}

static int newer(const char *tag, const char *than)
{
    long a[3], b[3];
    if (!version_parts(tag, a) || !version_parts(than, b))
        return 0;
    for (int k = 0; k < 3; k++)
        if (a[k] != b[k])
            return a[k] > b[k];
    return 0;
}

static int http_get(const wchar_t *host, const wchar_t *path, const wchar_t *accept, const char *file, DWORD ms,
                    volatile long *progress)
{
    int status = HTTP_NO_ANSWER;
    HINTERNET s = NULL, c = NULL, r = NULL;
    FILE *f = NULL;
    char *buf = malloc(CHUNK);
    s = buf ? WinHttpOpen(AGENT, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)
            : NULL;
    if (!s || !WinHttpSetTimeouts(s, (int)ms, (int)ms, (int)ms, (int)ms))
        goto cleanup;
    c = WinHttpConnect(s, host, INTERNET_DEFAULT_HTTPS_PORT, 0);
    r = c ? WinHttpOpenRequest(c, L"GET", path, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                               WINHTTP_FLAG_SECURE)
          : NULL;
    if (!r || !WinHttpSendRequest(r, accept, (DWORD)-1L, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(r, NULL))
        goto cleanup;
    DWORD code = 0, len = sizeof code;
    if (!WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                             &code, &len, WINHTTP_NO_HEADER_INDEX))
        goto cleanup;
    if (code != 200) {
        status = (int)code;
        goto cleanup;
    }
    if (!(f = fopen(file, "wb")))
        goto cleanup;
    for (;;) {
        DWORD n = 0;
        if (cancel) {
            status = HTTP_CANCELLED;
            goto cleanup;
        }
        if (!WinHttpReadData(r, buf, CHUNK, &n))
            goto cleanup;
        if (!n)
            break;
        if (fwrite(buf, 1, n, f) != n)
            goto cleanup;
        if (progress)
            *progress += (long)n;
    }
    status = fclose(f) ? HTTP_NO_ANSWER : 0;
    f = NULL;
cleanup:
    if (f)
        fclose(f);
    if (status && file)
        DeleteFileA(file);
    if (r)
        WinHttpCloseHandle(r);
    if (c)
        WinHttpCloseHandle(c);
    if (s)
        WinHttpCloseHandle(s);
    free(buf);
    return status;
}

static int http_url(const char *url, const wchar_t *accept, const char *file, DWORD ms, volatile long *progress)
{
    wchar_t w[1024], host[256], path[1024];
    URL_COMPONENTS u = {0};
    u.dwStructSize = sizeof u;
    u.lpszHostName = host, u.dwHostNameLength = sizeof host / sizeof *host;
    u.lpszUrlPath = path, u.dwUrlPathLength = sizeof path / sizeof *path;
    if (!MultiByteToWideChar(CP_UTF8, 0, url, -1, w, sizeof w / sizeof *w) || !WinHttpCrackUrl(w, 0, 0, &u) ||
        u.nScheme != INTERNET_SCHEME_HTTPS)
        return HTTP_NO_ANSWER;
    return http_get(host, path, accept, file, ms, progress);
}

typedef struct {
    const char *p, *end;
} Js;

static void ws(Js *j)
{
    while (j->p < j->end && (*j->p == ' ' || *j->p == '\t' || *j->p == '\n' || *j->p == '\r'))
        j->p++;
}

static int hexval(const char *p)
{
    int v = 0;
    for (int k = 0; k < 4; k++) {
        int c = tolower((unsigned char)p[k]);
        if (!isxdigit(c))
            return -1;
        v = v << 4 | (isdigit(c) ? c - '0' : c - 'a' + 10);
    }
    return v;
}

static size_t put_utf8(char *o, uint32_t c)
{
    if (c < 0x80)
        return o[0] = (char)c, 1;
    if (c < 0x800)
        return o[0] = (char)(0xc0 | c >> 6), o[1] = (char)(0x80 | (c & 0x3f)), 2;
    if (c < 0x10000)
        return o[0] = (char)(0xe0 | c >> 12), o[1] = (char)(0x80 | (c >> 6 & 0x3f)), o[2] = (char)(0x80 | (c & 0x3f)), 3;
    return o[0] = (char)(0xf0 | c >> 18), o[1] = (char)(0x80 | (c >> 12 & 0x3f)), o[2] = (char)(0x80 | (c >> 6 & 0x3f)),
           o[3] = (char)(0x80 | (c & 0x3f)), 4;
}

static int jstr(Js *j, char *out, size_t cap)
{
    size_t n = 0;
    ws(j);
    if (j->p >= j->end || *j->p != '"')
        return 0;
    j->p++;
    while (j->p < j->end && *j->p != '"') {
        char tmp[4];
        size_t tl = 1;
        uint32_t c = (unsigned char)*j->p++;
        tmp[0] = (char)c;
        if (c == '\\') {
            if (j->p >= j->end)
                return 0;
            char e = *j->p++;
            if (e == 'u') {
                int v = j->end - j->p >= 4 ? hexval(j->p) : -1;
                if (v < 0)
                    return 0;
                j->p += 4;
                c = (uint32_t)v;
                if (c >= 0xd800 && c < 0xdc00 && j->end - j->p >= 6 && j->p[0] == '\\' && j->p[1] == 'u') {
                    int lo = hexval(j->p + 2);
                    if (lo >= 0xdc00 && lo < 0xe000) {
                        c = 0x10000 + ((c - 0xd800) << 10) + (uint32_t)(lo - 0xdc00);
                        j->p += 6;
                    }
                }
                tl = put_utf8(tmp, c);
            } else
                tmp[0] = e == 'n' ? '\n' : e == 't' ? '\t' : e == 'r' ? '\r' : e == 'b' ? '\b' : e == 'f' ? '\f' : e;
        }
        if (out && n + tl < cap) {
            memcpy(out + n, tmp, tl);
            n += tl;
        }
    }
    if (j->p >= j->end)
        return 0;
    j->p++;
    if (out && cap)
        out[n] = 0;
    return 1;
}

typedef int (*ItemFn)(Js *j, void *ctx);
typedef int (*MemberFn)(Js *j, const char *key, void *ctx);

static int jlist(Js *j, char open, ItemFn fn, void *ctx)
{
    char close = open == '{' ? '}' : ']';
    ws(j);
    if (j->p >= j->end || *j->p++ != open)
        return 0;
    ws(j);
    if (j->p < j->end && *j->p == close)
        return j->p++, 1;
    for (;;) {
        if (!fn(j, ctx))
            return 0;
        ws(j);
        if (j->p >= j->end)
            return 0;
        if (*j->p != ',')
            return *j->p++ == close;
        j->p++;
    }
}

typedef struct {
    MemberFn fn;
    void *ctx;
} Members;

static int member(Js *j, void *ctx)
{
    const Members *m = ctx;
    char key[48];
    if (!jstr(j, key, sizeof key))
        return 0;
    ws(j);
    return j->p < j->end && *j->p++ == ':' && m->fn(j, key, m->ctx);
}

static int jobject(Js *j, MemberFn fn, void *ctx)
{
    Members m = {fn, ctx};
    return jlist(j, '{', member, &m);
}

static int jskip(Js *j, int depth);

static int skip_item(Js *j, void *ctx) { return jskip(j, *(const int *)ctx); }

static int skip_member(Js *j, const char *key, void *ctx)
{
    (void)key;
    return skip_item(j, ctx);
}

static int jskip(Js *j, int depth)
{
    ws(j);
    if (j->p >= j->end || depth > 32)
        return 0;
    int inner = depth + 1;
    if (*j->p == '"')
        return jstr(j, NULL, 0);
    if (*j->p == '{')
        return jobject(j, skip_member, &inner);
    if (*j->p == '[')
        return jlist(j, '[', skip_item, &inner);
    while (j->p < j->end && !strchr(",}] \t\r\n", *j->p))
        j->p++;
    return 1;
}

typedef struct {
    char name[128], url[512];
    long size;
} Asset;

static int asset_member(Js *j, const char *key, void *ctx)
{
    Asset *a = ctx;
    if (!strcmp(key, "name"))
        return jstr(j, a->name, sizeof a->name);
    if (!strcmp(key, "browser_download_url"))
        return jstr(j, a->url, sizeof a->url);
    if (!strcmp(key, "size")) {
        ws(j);
        a->size = strtol(j->p, NULL, 10);
    }
    return jskip(j, 1);
}

static int has_suffix(const char *s, const char *suf)
{
    size_t a = strlen(s), b = strlen(suf);
    return a >= b && !strcmp(s + a - b, suf);
}

static int asset_item(Js *j, void *ctx)
{
    Release *r = ctx;
    Asset a = {"", "", 0};
    if (!jobject(j, asset_member, &a))
        return 0;
    if (!strncmp(a.name, ASSET_PREFIX, strlen(ASSET_PREFIX)) && has_suffix(a.name, ASSET_SUFFIX) &&
        !strncmp(a.url, "https://", 8) && !strpbrk(a.name, "\\/:")) {
        snprintf(r->name, sizeof r->name, "%s", a.name);
        snprintf(r->url, sizeof r->url, "%s", a.url);
        r->size = a.size;
    } else if (!strcmp(a.name, SUMS_NAME) && !strncmp(a.url, "https://", 8))
        snprintf(r->sums_url, sizeof r->sums_url, "%s", a.url);
    return 1;
}

static int release_member(Js *j, const char *key, void *ctx)
{
    Release *r = ctx;
    if (!strcmp(key, "tag_name"))
        return jstr(j, r->tag, sizeof r->tag);
    if (!strcmp(key, "published_at")) {
        char d[40];
        if (!jstr(j, d, sizeof d))
            return 0;
        snprintf(r->date, sizeof r->date, "%.10s", d);
        return 1;
    }
    if (!strcmp(key, "body")) {
        free(r->body);
        r->body = malloc(BODY_CAP);
        return r->body && jstr(j, r->body, BODY_CAP);
    }
    if (!strcmp(key, "assets"))
        return jlist(j, '[', asset_item, r);
    return jskip(j, 1);
}

static char *read_text(const char *path, size_t cap)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    char *t = malloc(cap + 1);
    size_t n = t ? fread(t, 1, cap, f) : 0;
    fclose(f);
    if (t)
        t[n] = 0;
    return t;
}

static DWORD WINAPI check_job(void *unused)
{
    (void)unused;
    char path[MAX_PATH];
    int r = join(path, sizeof path, dir, "release.json") ? http_get(API_HOST, API_PATH, API_ACCEPT, path, CHECK_MS, NULL)
                                                         : HTTP_NO_ANSWER;
    if (r) {
        if (r > 0)
            snprintf(note, sizeof note, "GitHub answered %d", r);
        else
            snprintf(note, sizeof note, "no answer from GitHub");
        set_phase(UP_NONE);
        return 0;
    }
    char *t = read_text(path, JSON_CAP);
    DeleteFileA(path);
    Js j = {t, t ? t + strlen(t) : NULL};
    int ok = t && jobject(&j, release_member, &rel);
    free(t);
    if (!ok || !rel.tag[0]) {
        snprintf(note, sizeof note, "unreadable answer from GitHub");
        set_phase(UP_NONE);
    } else if (!newer(rel.tag, PORT_VERSION)) {
        snprintf(note, sizeof note, "the latest release is %s", rel.tag);
        set_phase(UP_NONE);
    } else if (!rel.url[0] || !rel.sums_url[0]) {
        snprintf(note, sizeof note, "%s has no Windows archive or " SUMS_NAME, rel.tag);
        set_phase(UP_NONE);
    } else {
        snprintf(rel.info, sizeof rel.info, "RELEASED %s   |   %.1f MB", rel.date, rel.size / 1048576.0);
        set_phase(UP_READY);
    }
    return 0;
}

static int sums_digest(const char *sums, const char *name, char hex[65])
{
    for (const char *l = sums; l && *l; l = strchr(l, '\n') ? strchr(l, '\n') + 1 : NULL) {
        const char *e = l + strcspn(l, "\r\n"), *sp = l;
        while (sp < e && isxdigit((unsigned char)*sp))
            sp++;
        if (sp - l != 64 || sp >= e)
            continue;
        const char *nm = sp;
        while (nm < e && (*nm == ' ' || *nm == '*' || *nm == '\t'))
            nm++;
        if ((size_t)(e - nm) == strlen(name) && !memcmp(nm, name, (size_t)(e - nm))) {
            for (int i = 0; i < 64; i++)
                hex[i] = (char)tolower((unsigned char)l[i]);
            hex[64] = 0;
            return 1;
        }
    }
    return 0;
}

static int sha256_file(const char *path, char hex[65])
{
    BCRYPT_ALG_HANDLE alg = NULL;
    BCRYPT_HASH_HANDLE h = NULL;
    UCHAR digest[32];
    int ok = 0;
    FILE *f = fopen(path, "rb");
    UCHAR *buf = f ? malloc(CHUNK) : NULL;
    if (!buf || BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, NULL, 0) ||
        BCryptCreateHash(alg, &h, NULL, 0, NULL, 0, 0))
        goto cleanup;
    size_t n;
    while ((n = fread(buf, 1, CHUNK, f)) > 0)
        if (BCryptHashData(h, buf, (ULONG)n, 0))
            goto cleanup;
    if (ferror(f) || BCryptFinishHash(h, digest, sizeof digest, 0))
        goto cleanup;
    for (int i = 0; i < 32; i++)
        snprintf(hex + i * 2, 3, "%02x", digest[i]);
    ok = 1;
cleanup:
    if (h)
        BCryptDestroyHash(h);
    if (alg)
        BCryptCloseAlgorithmProvider(alg, 0);
    free(buf);
    if (f)
        fclose(f);
    return ok;
}

static DWORD WINAPI download_job(void *unused)
{
    (void)unused;
    char sums_path[MAX_PATH], part[MAX_PATH], arch[MAX_PATH], stage[MAX_PATH], want[65], got[65];
    char part_name[sizeof rel.name + 8];
    snprintf(part_name, sizeof part_name, "%s.part", rel.name);
    if (!join(sums_path, sizeof sums_path, dir, SUMS_NAME) || !join(arch, sizeof arch, dir, rel.name) ||
        !join(part, sizeof part, dir, part_name) || !join(stage, sizeof stage, dir, "staging")) {
        fail("the game's folder path is too long");
        return 0;
    }
    total_bytes = rel.size;
    int r = http_url(rel.sums_url, ANY_ACCEPT, sums_path, DOWNLOAD_MS, NULL);
    char *sums = r ? NULL : read_text(sums_path, SUMS_CAP);
    DeleteFileA(sums_path);
    int listed = sums && sums_digest(sums, rel.name, want);
    free(sums);
    if (r == HTTP_CANCELLED) {
        set_phase(UP_CANCELLED);
        return 0;
    }
    if (!listed) {
        fail("could not get %s", SUMS_NAME);
        return 0;
    }
    r = http_url(rel.url, ANY_ACCEPT, part, DOWNLOAD_MS, &got_bytes);
    if (r || !MoveFileExA(part, arch, MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileA(part);
        if (r == HTTP_CANCELLED)
            set_phase(UP_CANCELLED);
        else
            fail("the download stopped");
        return 0;
    }
    set_phase(UP_VERIFYING);
    if (!sha256_file(arch, got) || strcmp(got, want)) {
        DeleteFileA(arch);
        fail("its SHA-256 does not match %s", SUMS_NAME);
        return 0;
    }
    set_phase(UP_EXTRACTING);
    CreateDirectoryA(stage, NULL);
    char why[120];
    int ok = upd_extract(arch, stage, keep, NKEEP, NREQUIRED, why, sizeof why);
    DeleteFileA(arch);
    if (!ok) {
        fail("%s", why);
        return 0;
    }
    set_phase(UP_STAGED);
    return 0;
}

static DWORD WINAPI preview_job(void *unused)
{
    (void)unused;
    total_bytes = SIM_BYTES;
    for (int t = 0; t < SIM_DL_MS; t += SIM_TICK_MS) {
        if (cancel) {
            set_phase(UP_CANCELLED);
            return 0;
        }
        got_bytes = (long)(SIM_BYTES / (double)SIM_DL_MS * t);
        Sleep(SIM_TICK_MS);
    }
    got_bytes = SIM_BYTES;
    set_phase(UP_VERIFYING);
    Sleep(SIM_STEP_MS);
    set_phase(UP_EXTRACTING);
    Sleep(SIM_STEP_MS);
    set_phase(UP_STAGED);
    Sleep(SIM_STEP_MS);
    snprintf(note, sizeof note, "Preview: nothing was downloaded or installed");
    set_phase(UP_READY);
    return 0;
}

static void clear_dirs(void)
{
    char p[MAX_PATH];
    for (size_t i = 0; i < NKEEP; i++) {
        if (in_dir(p, sizeof p, "old", keep[i]))
            DeleteFileA(p);
        if (in_dir(p, sizeof p, "staging", keep[i]))
            DeleteFileA(p);
    }
}

static int run(DWORD(WINAPI *fn)(void *))
{
    HANDLE t = CreateThread(NULL, 0, fn, NULL, 0, NULL);
    if (t)
        CloseHandle(t);
    return t != NULL;
}

static int preview_start(void)
{
    char *t = read_text(preview_path, BODY_CAP - 1);
    if (!t) {
        rt_log("[update] --update-preview: the notes file cannot be read\n");
        return 0;
    }
    long v[3] = {1, 0, 0};
    version_parts(PORT_VERSION, v);
    time_t now = time(NULL);
    snprintf(rel.tag, sizeof rel.tag, "V%ld.%ld.%ld", v[0], v[1], v[2] + 1);
    strftime(rel.date, sizeof rel.date, "%Y-%m-%d", localtime(&now));
    snprintf(rel.info, sizeof rel.info, "PREVIEW   |   %s", rel.date);
    snprintf(rel.name, sizeof rel.name, "preview");
    rel.size = SIM_BYTES;
    rel.body = t;
    preview = 1;
    job = preview_job;
    rt_log("[update] preview of %s from the --update-preview notes, no release check\n", rel.tag);
    set_phase(UP_READY);
    return 1;
}

void game_update_preview(const char *notes) { preview_path = notes; }

void update_start(void)
{
    char cache[MAX_PATH];
    DWORD n = GetModuleFileNameA(NULL, exe_dir, sizeof exe_dir);
    char *cut = n && n < sizeof exe_dir ? strrchr(exe_dir, '\\') : NULL;
    if (!cut || (size_t)(cut - exe_dir) + PATH_ROOM >= sizeof dir) {
        rt_log("[update] no release check: the game's folder path is too long\n");
        return;
    }
    *cut = 0;
    if (!join(cache, sizeof cache, exe_dir, "cache") || !join(dir, sizeof dir, cache, "update"))
        return;
    CreateDirectoryA(cache, NULL);
    CreateDirectoryA(dir, NULL);
    clear_dirs();
    if (preview_path) {
        preview_start();
        return;
    }
    job = download_job;
    set_phase(UP_CHECKING);
    if (!run(check_job)) {
        snprintf(note, sizeof note, "no thread for the check");
        set_phase(UP_NONE);
    }
}

int update_poll(void)
{
    int p = phase_now();
    if (p == logged)
        return p;
    logged = p;
    if (p == UP_CHECKING)
        rt_log("[update] asking GitHub for the latest release (in the background)\n");
    else if (p == UP_NONE)
        rt_log("[update] nothing to offer: %s\n", note);
    else if (p == UP_READY && !note[0])
        rt_log("[update] %s is out (%s, %ld bytes); it is offered on the main menu\n", rel.tag, rel.name, rel.size);
    else if (p == UP_DOWNLOADING)
        rt_log("[update] downloading %s\n", rel.name);
    else if (p == UP_STAGED)
        rt_log("[update] SHA-256 matches %s; the files are ready\n", SUMS_NAME);
    else if (p == UP_FAILED)
        rt_log("[update] update failed: %s\n", err);
    else if (p == UP_CANCELLED)
        rt_log("[update] download cancelled\n");
    return p;
}

const Release *update_release(void) { return &rel; }

void update_progress(long *got, long *total)
{
    *got = got_bytes;
    *total = total_bytes;
}

const char *update_error(void) { return err; }

const char *update_note(void) { return note; }

void update_begin(void)
{
    int p = phase_now();
    if (p != UP_READY && p != UP_FAILED && p != UP_CANCELLED)
        return;
    cancel = 0;
    got_bytes = 0;
    err[0] = 0;
    note[0] = 0;
    set_phase(UP_DOWNLOADING);
    if (!run(job))
        fail("no thread for the download");
}

void update_cancel(void) { cancel = 1; }

static int restart(void)
{
    char exe[MAX_PATH];
    STARTUPINFOA si = {0};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi;
    if (!join(exe, sizeof exe, exe_dir, RT_EXE_NAME))
        return 0;
    _putenv(RT_UPDATED_ENV "=1");
    if (!CreateProcessA(exe, GetCommandLineA(), NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi))
        return 0;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 1;
}

void update_install(void)
{
    char from[MAX_PATH], to[MAX_PATH], kept[MAX_PATH], old[MAX_PATH];
    unsigned moved = 0, placed = 0;
    size_t i;
    if (preview)
        return;
    if (!join(old, sizeof old, dir, "old")) {
        fail("the game's folder path is too long");
        update_poll();
        return;
    }
    CreateDirectoryA(old, NULL);
    for (i = 0; i < NKEEP; i++) {
        if (!in_dir(from, sizeof from, "staging", keep[i]) || !join(to, sizeof to, exe_dir, keep[i]) ||
            !join(kept, sizeof kept, old, keep[i]))
            break;
        if (GetFileAttributesA(from) == INVALID_FILE_ATTRIBUTES)
            continue;
        if (GetFileAttributesA(to) != INVALID_FILE_ATTRIBUTES) {
            if (!MoveFileExA(to, kept, MOVEFILE_REPLACE_EXISTING))
                break;
            moved |= 1u << i;
        }
        if (!MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING))
            break;
        placed |= 1u << i;
    }
    if (i == NKEEP) {
        rt_log("[update] %s installed; starting it\n", rel.tag);
        if (restart())
            ui_terminate("update installed");
        snprintf(err, sizeof err, "installed, but it could not be started: start it again by hand");
        set_phase(UP_FAILED);
        return;
    }
    DWORD why = GetLastError();
    int restored = 1;
    for (size_t k = 0; k <= i && k < NKEEP; k++) {
        if (!join(to, sizeof to, exe_dir, keep[k]) || !join(kept, sizeof kept, old, keep[k])) {
            if (moved & (1u << k))
                restored = 0;
            continue;
        }
        if (placed & (1u << k))
            DeleteFileA(to);
        if ((moved & (1u << k)) && !MoveFileExA(kept, to, MOVEFILE_REPLACE_EXISTING))
            restored = 0;
    }
    snprintf(err, sizeof err, "could not replace %s (error %lu); %s", i < NKEEP ? keep[i] : "the files",
             (unsigned long)why, restored ? "the old files are back" : "copy the old files back from cache\\update\\old");
    set_phase(UP_FAILED);
    update_poll();
}
