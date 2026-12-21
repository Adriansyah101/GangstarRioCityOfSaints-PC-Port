#include <ctype.h>
#ifdef _WIN32
#include <direct.h>
#endif
#include <errno.h>
#include <fcntl.h>
#ifdef _WIN32
#include <io.h>
#endif
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include "compat.h"

#include "bridge.h"
#include "rt.h"
#include "ns.h"

#define S(a) ((const char *)GP(a))
#define W(a) ((char *)GP(a))

static u32 darwin_errno(int e)
{
    switch (e) {
    case EAGAIN: return 35;
    case EDEADLK: return 11;
    case ENAMETOOLONG: return 63;
    case ENOTEMPTY: return 66;
    case ENOSYS: return 78;
    case ETIMEDOUT: return 60;
    case ENETDOWN: return 50;
    default: return e <= 34 ? (u32)e : 22;
    }
}

static void rt_set_errno(int host_errno) { rt_thread()->errno_cell = darwin_errno(host_errno); }
u32 h_error(CPU *c) { return GA(&((RtThread *)c->rt)->errno_cell); }

#define EXIT_WRITE_WAIT_MS 2000

void h_exit(CPU *c, u32 code)
{
    (void)c;
    rt_log("[exit] the game exits with code %u\n", code);
    rt_writes_finish(EXIT_WRITE_WAIT_MS);
    ExitProcess(code);
}

void h_abort(CPU *c) { rt_fatal("the game called abort() (return address 0x%08x)", c->r[14]); }

void h_assert_rtn(u32 func, u32 file, u32 line, u32 expr)
{
    rt_fatal("assertion failed: %s, function %s, file %s, line %u", expr ? S(expr) : "?",
             func ? S(func) : "?", file ? S(file) : "?", line);
}

u32 h_getenv(u32 name)
{
    (void)name;
    return 0;
}

u32 h_system(u32 cmd) { (void)cmd; return (u32)-1; }
u32 h_sleep(u32 s) { Sleep(s * 1000); return 0; }
u32 h_usleep(u32 us)
{
    if (us)
        ns_wait(us / 1e6);
    else
        Sleep(0);
    return 0;
}
u32 h_alarm(u32 s) { (void)s; return 0; }
u32 h_zero1(u32 a) { (void)a; return 0; }
u32 h_getpid(void) { return GetCurrentProcessId(); }
u32 h_getuid(void) { return 501; }
u32 h_getpwuid(u32 uid) { (void)uid; return 0; }
u32 h_gethostname(u32 buf, u32 n)
{
    if (n)
        snprintf(W(buf), n, "iPad");
    return 0;
}
u32 h_signal(u32 sig, u32 fn) { (void)sig; (void)fn; return 0; }
u32 h_sigaction(u32 sig, u32 act, u32 old)
{
    (void)sig; (void)act;
    if (old)
        memset(GP(old), 0, 12);
    return 0;
}

u32 h_memcpy_chk(u32 d, u32 s, u32 n, u32 cap) { (void)cap; return GA(memcpy(GP(d), GP(s), n)); }
u32 h_memmove_chk(u32 d, u32 s, u32 n, u32 cap) { (void)cap; return GA(memmove(GP(d), GP(s), n)); }
u32 h_memset_chk(u32 d, u32 v, u32 n, u32 cap) { (void)cap; return GA(memset(GP(d), (int)v, n)); }
void h_bzero(u32 d, u32 n) { memset(GP(d), 0, n); }
void h_memset_pattern16(u32 d, u32 pat, u32 n)
{
    u8 *p = GP(d);
    const u8 *q = GP(pat);
    for (u32 i = 0; i < n; i++)
        p[i] = q[i & 15];
}

u32 h_strcpy_chk(u32 d, u32 s, u32 cap) { (void)cap; return GA(strcpy(W(d), S(s))); }
u32 h_strcat_chk(u32 d, u32 s, u32 cap) { (void)cap; return GA(strcat(W(d), S(s))); }
u32 h_strlcpy(u32 d, u32 s, u32 n)
{
    size_t len = strlen(S(s));
    if (n) {
        size_t k = len < n - 1 ? len : n - 1;
        memcpy(W(d), S(s), k);
        W(d)[k] = 0;
    }
    return (u32)len;
}
u32 h_strlcat(u32 d, u32 s, u32 n)
{
    size_t dl = strnlen(S(d), n), sl = strlen(S(s));
    if (dl == n)
        return (u32)(n + sl);
    size_t k = sl < n - dl - 1 ? sl : n - dl - 1;
    memcpy(W(d) + dl, S(s), k);
    W(d)[dl + k] = 0;
    return (u32)(dl + sl);
}
u32 h_strcasecmp(u32 a, u32 b) { return (u32)_stricmp(S(a), S(b)); }
u32 h_strncasecmp(u32 a, u32 b, u32 n) { return (u32)_strnicmp(S(a), S(b), n); }
u32 h_strdup(u32 s) { return GA(_strdup(S(s))); }
u32 h_strtok_r(u32 s, u32 delim, u32 save)
{
    char *ctx = s ? NULL : (char *)GP(rd32(save));
    char *r = strtok_s(s ? W(s) : NULL, S(delim), &ctx);
    wr32(save, GA(ctx));
    return GA(r);
}
u32 h_strerror(u32 e)
{
    static char buf[64];
    snprintf(buf, sizeof buf, "error %u", e);
    return GA(buf);
}
u32 h_strerror_r(u32 e, u32 buf, u32 n)
{
    if (n)
        snprintf(W(buf), n, "error %u", e);
    return 0;
}
u32 h_basename(u32 p)
{
    static char buf[MAX_PATH];
    const char *s = S(p), *a = strrchr(s, '/'), *b = strrchr(s, '\\');
    if (b > a)
        a = b;
    snprintf(buf, sizeof buf, "%s", a ? a + 1 : s);
    return GA(buf);
}

u32 rt_runetype(int ch);
u32 h_maskrune(u32 ch, u32 mask) { return rt_runetype((int)ch) & mask; }
u32 h_tolower(u32 ch) { return ch < 128 ? (u32)tolower((int)ch) : ch; }
u32 h_toupper(u32 ch) { return ch < 128 ? (u32)toupper((int)ch) : ch; }

static u32 rand_next = 1;
static u32 do_rand(u32 *ctx)
{
    s32 hi, lo, x = (s32)(*ctx % 0x7ffffffe) + 1;
    hi = x / 127773;
    lo = x % 127773;
    x = 16807 * lo - 2836 * hi;
    if (x < 0)
        x += 0x7fffffff;
    *ctx = (u32)x - 1;
    return (u32)x - 1;
}
u32 h_rand(void) { return do_rand(&rand_next); }
void h_srand(u32 s) { rand_next = s; }

static __thread u32 qsort_cmp;
static int qsort_cb(const void *a, const void *b) { return (int)rt_call2(qsort_cmp, GA(a), GA(b)); }
void h_qsort(CPU *c, u32 base, u32 n, u32 size, u32 cmp)
{
    (void)c;
    u32 save = qsort_cmp;
    qsort_cmp = cmp;
    qsort(GP(base), n, size, qsort_cb);
    qsort_cmp = save;
}

#define VA(p) ((va_list)(void *)(p))

#define STREAMS 4096
#define CLOSING_PARK_MS 3000
static struct { FILE *f; u32 writes; s64 pos; } streams[STREAMS];
static CRITICAL_SECTION stream_lock;
static u32 stream_next;

static void __attribute__((constructor)) stream_init(void) { InitializeCriticalSection(&stream_lock); }

static volatile LONG writes_open;
static volatile DWORD write_closer;

void rt_write_end(void) { InterlockedDecrement(&writes_open); }

void rt_write_begin(void)
{
    InterlockedIncrement(&writes_open);
    if (!write_closer || write_closer == GetCurrentThreadId())
        return;
    rt_write_end();
    Sleep(CLOSING_PARK_MS);
    InterlockedIncrement(&writes_open);
}

int rt_writes_finish(u32 ms)
{
    write_closer = GetCurrentThreadId();
    MemoryBarrier();
    ULONGLONG t0 = GetTickCount64();
    while (writes_open > 0 && GetTickCount64() - t0 < ms)
        Sleep(2);
    fflush(NULL);
    return (int)writes_open;
}

#define POOL 32
static char *stream_path[STREAMS];
static struct { FILE *f; char *path; } pool[POOL];
static u32 pool_next;

static FILE *pool_take(const char *p)
{
    FILE *f = NULL;
    EnterCriticalSection(&stream_lock);
    for (u32 i = 0; i < POOL && !f; i++)
        if (pool[i].f && !strcmp(pool[i].path, p)) {
            f = pool[i].f;
            free(pool[i].path);
            pool[i].f = NULL;
            pool[i].path = NULL;
        }
    LeaveCriticalSection(&stream_lock);
    if (f)
        rewind(f);
    return f;
}

static void pool_put(FILE *f, char *path)
{
    EnterCriticalSection(&stream_lock);
    u32 i = pool_next;
    pool_next = (pool_next + 1) % POOL;
    FILE *old = pool[i].f;
    char *old_path = pool[i].path;
    pool[i].f = f;
    pool[i].path = path;
    LeaveCriticalSection(&stream_lock);
    if (old)
        fclose(old);
    free(old_path);
}

static u32 stream_add(FILE *f, int writes, s64 pos, const char *pool_path)
{
    u32 r = 0;
    char *dup = pool_path ? _strdup(pool_path) : NULL;
    EnterCriticalSection(&stream_lock);
    for (u32 n = 0; n < STREAMS && !r; n++) {
        u32 i = stream_next;
        stream_next = (stream_next + 1) % STREAMS;
        if (!streams[i].f) {
            streams[i].f = f;
            streams[i].writes = (u32)writes;
            streams[i].pos = pos;
            stream_path[i] = dup;
            r = GA(&streams[i]);
        }
    }
    LeaveCriticalSection(&stream_lock);
    if (!r)
        free(dup);
    return r;
}

static int stream_index(u32 f)
{
    u32 off = f - GA(streams);
    return off < sizeof streams && off % sizeof streams[0] == 0 ? (int)(off / sizeof streams[0]) : -1;
}

static void stream_unpool(u32 f)
{
    int i = stream_index(f);
    if (i < 0)
        return;
    EnterCriticalSection(&stream_lock);
    char *path = stream_path[i];
    stream_path[i] = NULL;
    LeaveCriticalSection(&stream_lock);
    free(path);
}

static FILE *stream(u32 f)
{
    int i = stream_index(f);
    if (i >= 0) return streams[i].f;
    return GP(f) == stdout || GP(f) == stderr ? GP(f) : NULL;
}

static FILE *stream_take(u32 f, int *writes, char **pool_path)
{
    int i = stream_index(f);
    if (i < 0) return NULL;
    EnterCriticalSection(&stream_lock);
    FILE *h = streams[i].f;
    *writes = (int)streams[i].writes;
    *pool_path = stream_path[i];
    stream_path[i] = NULL;
    streams[i].f = NULL;
    LeaveCriticalSection(&stream_lock);
    return h;
}

#define STREAM_OR(h, f, none) FILE *h = stream(f); if (!h) return (none)

static void pos_set(u32 f, s64 v)
{
    int i = stream_index(f);
    if (i >= 0 && streams[i].pos != -2)
        streams[i].pos = v;
}
static void pos_add(u32 f, s64 by)
{
    int i = stream_index(f);
    if (i >= 0 && streams[i].pos >= 0)
        streams[i].pos += by;
}

static int console(u32 f) { return GP(f) == stdout || GP(f) == stderr; }
static u32 console_vf(const char *fmt, va_list ap)
{
    int n = rt_vlog(fmt, ap);
    return (u32)(n >= 0 ? n : vsnprintf(NULL, 0, fmt, ap));
}
static u32 console_n(const void *p, size_t n)
{
    if (n)
        rt_log("%.*s", (int)(n > 0x7fffffff ? 0x7fffffff : n), (const char *)p);
    return (u32)n;
}

u32 h_printf(u32 fmt, const u32 *va) { return console_vf(S(fmt), VA(va)); }
u32 h_vprintf(u32 fmt, u32 va) { return console_vf(S(fmt), VA(GP(va))); }
u32 h_fprintf(u32 f, u32 fmt, const u32 *va)
{
    STREAM_OR(h, f, (u32)EOF);
    if (console(f))
        return console_vf(S(fmt), VA(va));
    pos_set(f, -1);
    return (u32)vfprintf(h, S(fmt), VA(va));
}
u32 h_vfprintf(u32 f, u32 fmt, u32 va)
{
    STREAM_OR(h, f, (u32)EOF);
    if (console(f))
        return console_vf(S(fmt), VA(GP(va)));
    pos_set(f, -1);
    return (u32)vfprintf(h, S(fmt), VA(GP(va)));
}
u32 h_puts(u32 s)
{
    rt_log("%s\n", S(s));
    return 1;
}
u32 h_putchar(u32 ch)
{
    char b = (char)ch;
    console_n(&b, 1);
    return ch & 0xff;
}
u32 h_fwrite(u32 p, u32 size, u32 n, u32 f)
{
    STREAM_OR(h, f, 0);
    if (!console(f)) {
        size_t r = fwrite(GP(p), size, n, h);
        if (r == n)
            pos_add(f, (s64)size * n);
        else
            pos_set(f, -1);
        return (u32)r;
    }
    console_n(GP(p), (size_t)size * n);
    return n;
}
u32 h_fputc(u32 ch, u32 f)
{
    STREAM_OR(h, f, (u32)EOF);
    if (!console(f)) {
        int r = fputc((int)ch, h);
        if (r != EOF)
            pos_add(f, 1);
        else
            pos_set(f, -1);
        return (u32)r;
    }
    char b = (char)ch;
    console_n(&b, 1);
    return ch & 0xff;
}
u32 h_fputs(u32 s, u32 f)
{
    STREAM_OR(h, f, (u32)EOF);
    if (!console(f)) {
        pos_set(f, -1);
        return (u32)fputs(S(s), h);
    }
    rt_log("%s", S(s));
    return 1;
}
u32 h_sprintf(u32 buf, u32 fmt, const u32 *va) { return (u32)vsprintf(W(buf), S(fmt), VA(va)); }
u32 h_snprintf(u32 buf, u32 n, u32 fmt, const u32 *va) { return (u32)vsnprintf(W(buf), n, S(fmt), VA(va)); }
u32 h_vsnprintf(u32 buf, u32 n, u32 fmt, u32 va) { return (u32)vsnprintf(W(buf), n, S(fmt), VA(GP(va))); }
u32 h_sprintf_chk(u32 buf, u32 flag, u32 cap, u32 fmt, const u32 *va)
{
    (void)flag;
    return (u32)vsnprintf(W(buf), cap, S(fmt), VA(va));
}
u32 h_sscanf(u32 s, u32 fmt, const u32 *va) { return (u32)vsscanf(S(s), S(fmt), VA(va)); }

#define UNLINKED 8
static char unlinked[UNLINKED][MAX_PATH * 2];
static int nunlinked;

static int unlinked_find(const char *p)
{
    for (int i = 0; i < nunlinked; i++)
        if (!_stricmp(unlinked[i], p))
            return i;
    return -1;
}

static int unlinked_has(const char *p)
{
    EnterCriticalSection(&stream_lock);
    int r = nunlinked && unlinked_find(p) >= 0;
    LeaveCriticalSection(&stream_lock);
    return r;
}

static void unlinked_drop(int i)
{
    memmove(unlinked[i], unlinked[i + 1], sizeof unlinked[0] * (size_t)(--nunlinked - i));
}

static void unlinked_forget(const char *p)
{
    EnterCriticalSection(&stream_lock);
    int i = nunlinked ? unlinked_find(p) : -1;
    if (i >= 0)
        unlinked_drop(i);
    LeaveCriticalSection(&stream_lock);
}

static void unlinked_retry(void)
{
    EnterCriticalSection(&stream_lock);
    for (int i = nunlinked - 1; i >= 0; i--)
        if (!remove(unlinked[i]) || errno == ENOENT)
            unlinked_drop(i);
    LeaveCriticalSection(&stream_lock);
}

const char *rt_host_path(const char *p, char *buf, size_t n);

u32 h_fopen(u32 path, u32 mode)
{
    char p[MAX_PATH * 2], m[16];
    snprintf(m, sizeof m - 1, "%s", S(mode));
    if (!strchr(m, 'b'))
        strcat(m, "b");
    int writes = strpbrk(m, "wa+") != NULL;
    rt_host_path(S(path), p, sizeof p);
    if (!writes && (rt_bundle_absent(p) || (nunlinked && unlinked_has(p)))) {
        rt_set_errno(ENOENT);
        return 0;
    }
    if (writes && nunlinked)
        unlinked_forget(p);
    if (writes) {
        rt_bundle_write(p);
        rt_write_begin();
    }
    int pooled = !writes && rt_bundle_readonly(p);
    FILE *f = pooled ? pool_take(p) : NULL;
    if (!f)
        f = fopen(p, m);
    if (!f)
        rt_set_errno(errno);
    if (rt_trace)
        rt_log("[file] fopen %s %s -> %p\n", p, m, (void *)f);
    u32 r = f ? stream_add(f, writes, strchr(m, 'a') ? -2 : 0, pooled ? p : NULL) : 0;
    if (f && !r) {
        fclose(f);
        rt_set_errno(EMFILE);
    }
    if (writes && !r)
        rt_write_end();
    return r;
}
static void stale(const char *what)
{
    rt_log("[file] %s of a file that is closed already: ignored (thread %u)\n", what, (unsigned)GetCurrentThreadId());
}
u32 h_fclose(u32 f)
{
    int writes = 0;
    char *pool_path = NULL;
    FILE *h = stream_take(f, &writes, &pool_path);
    if (!h) {
        stale("fclose");
        rt_set_errno(EBADF);
        return (u32)EOF;
    }
    if (pool_path) {
        pool_put(h, pool_path);
        return 0;
    }
    u32 r = (u32)fclose(h);
    if (writes)
        rt_write_end();
    if (nunlinked)
        unlinked_retry();
    return r;
}
u32 h_fread(u32 p, u32 size, u32 n, u32 f)
{
    STREAM_OR(h, f, 0);
    size_t r = fread(GP(p), size, n, h);
    if (r == n)
        pos_add(f, (s64)size * n);
    else
        pos_set(f, -1);
    return (u32)r;
}
u32 h_fgets(u32 p, u32 n, u32 f)
{
    STREAM_OR(h, f, 0);
    pos_set(f, -1);
    return fgets(GP(p), (int)n, h) ? p : 0;
}
u32 h_fseek(u32 f, u32 off, u32 whence)
{
    STREAM_OR(h, f, (u32)-1);
    int r = fseek(h, (long)(s32)off, (int)whence);
    if (r)
        pos_set(f, -1);
    else if (whence == SEEK_SET)
        pos_set(f, (s32)off);
    else if (whence == SEEK_CUR)
        pos_add(f, (s32)off);
    else
        pos_set(f, -1);
    return (u32)r;
}
u32 h_ftell(u32 f)
{
    STREAM_OR(h, f, (u32)-1);
    int i = stream_index(f);
    if (i >= 0 && streams[i].pos >= 0)
        return (u32)streams[i].pos;
    long r = ftell(h);
    if (i >= 0 && streams[i].pos == -1 && r >= 0)
        streams[i].pos = r;
    return (u32)r;
}
void h_rewind(u32 f)
{
    FILE *h = stream(f);
    if (h) {
        rewind(h);
        pos_set(f, 0);
    }
}
u32 h_feof(u32 f)
{
    STREAM_OR(h, f, 1);
    return (u32)feof(h);
}
u32 h_ferror(u32 f)
{
    STREAM_OR(h, f, 1);
    return (u32)ferror(h);
}
u32 h_fflush(u32 f)
{
    if (!f)
        return (u32)fflush(NULL);
    STREAM_OR(h, f, (u32)EOF);
    return (u32)fflush(h);
}
u32 h_fileno(u32 f)
{
    STREAM_OR(h, f, (u32)-1);
    int i = stream_index(f);
    if (i >= 0)
        streams[i].pos = -2;
    stream_unpool(f);
    return (u32)_fileno(h);
}
u32 h_setvbuf(u32 f, u32 buf, u32 mode, u32 size)
{
    int m = mode == 0 ? _IOFBF : mode == 1 ? _IOLBF : _IONBF;
    STREAM_OR(h, f, (u32)-1);
    stream_unpool(f);
    return (u32)setvbuf(h, buf ? W(buf) : NULL, m, size ? size : 512);
}
u32 h_remove(u32 path)
{
    char p[MAX_PATH * 2];
    rt_bundle_write(rt_host_path(S(path), p, sizeof p));
    if (unlinked_has(p)) {
        rt_set_errno(ENOENT);
        return (u32)-1;
    }
    if (!remove(p))
        return 0;
    int e = errno;
    DWORD a = GetFileAttributesA(p);
    if (e == EACCES && a != INVALID_FILE_ATTRIBUTES && !(a & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_READONLY))) {
        EnterCriticalSection(&stream_lock);
        int queued = nunlinked < UNLINKED;
        if (queued)
            snprintf(unlinked[nunlinked++], sizeof unlinked[0], "%s", p);
        LeaveCriticalSection(&stream_lock);
        if (queued) {
            rt_log("[file] remove of an open file: %s goes when its last handle closes\n", p);
            return 0;
        }
    }
    rt_set_errno(e);
    return (u32)-1;
}

#define FDS 4096
static volatile LONG fd_open[FDS];
static void stream_mapped(int fd)
{
    EnterCriticalSection(&stream_lock);
    for (u32 i = 0; i < STREAMS; i++)
        if (streams[i].f && streams[i].writes && _fileno(streams[i].f) == fd) {
            streams[i].writes = 0;
            rt_write_end();
            break;
        }
    LeaveCriticalSection(&stream_lock);
}

enum { FD_READS = 1, FD_WRITES, FD_MAPPED };

u32 h_open(u32 path, u32 flags, const u32 *va)
{
    int f = _O_BINARY;
    switch (flags & 3) {
    case 0: f |= _O_RDONLY; break;
    case 1: f |= _O_WRONLY; break;
    default: f |= _O_RDWR; break;
    }
    if (flags & 0x8) f |= _O_APPEND;
    if (flags & 0x200) f |= _O_CREAT;
    if (flags & 0x400) f |= _O_TRUNC;
    if (flags & 0x800) f |= _O_EXCL;
    char p[MAX_PATH * 2];
    int writes = (flags & 3) != 0;
    rt_host_path(S(path), p, sizeof p);
    if (!writes && !(flags & 0x200) && (rt_bundle_absent(p) || (nunlinked && unlinked_has(p)))) {
        rt_set_errno(ENOENT);
        return (u32)-1;
    }
    if ((writes || (flags & 0x200)) && nunlinked)
        unlinked_forget(p);
    if (writes || (flags & 0x200))
        rt_bundle_write(p);
    if (writes)
        rt_write_begin();
    int fd = _open(p, f, _S_IREAD | _S_IWRITE);
    if (writes && (fd < 0 || fd >= FDS))
        rt_write_end();
    (void)va;
    if (fd < 0)
        rt_set_errno(errno);
    else if (fd < FDS)
        InterlockedExchange(&fd_open[fd], writes ? FD_WRITES : FD_READS);
    return (u32)fd;
}
u64 h_lseek(u32 fd, u64 off, u32 whence) { return (u64)_lseeki64((int)fd, (s64)off, (int)whence); }
u32 h_read(u32 fd, u32 buf, u32 n) { return (u32)_read((int)fd, GP(buf), n); }
u32 h_write(u32 fd, u32 buf, u32 n)
{
    if (fd == 1 || fd == 2)
        return console_n(GP(buf), n);
    return (u32)_write((int)fd, GP(buf), n);
}
u32 h_close(u32 fd)
{
    LONG was = fd < FDS ? InterlockedExchange(&fd_open[fd], 0) : 0;
    if (!was) {
        stale("close");
        rt_set_errno(EBADF);
        return (u32)-1;
    }
    u32 r = (u32)_close((int)fd);
    if (was == FD_WRITES)
        rt_write_end();
    if (nunlinked)
        unlinked_retry();
    return r;
}
u32 h_fcntl(u32 fd, u32 cmd, const u32 *va)
{
    (void)va;
    char what[64];
    snprintf(what, sizeof what, "fcntl(fd %u, cmd %u)", fd, cmd);
    rt_unimpl(what, rt_cpu()->r[14]);
    return 0;
}
u32 h_ioctl(u32 fd, u32 req, const u32 *va)
{
    (void)va;
    char what[64];
    snprintf(what, sizeof what, "ioctl(fd %u, 0x%x)", fd, req);
    rt_unimpl(what, rt_cpu()->r[14]);
    rt_set_errno(ENOTTY);
    return (u32)-1;
}

static void put_stat(u32 buf, const struct _stati64 *st)
{
    u8 *b = GP(buf);
    memset(b, 0, 96);
    u32 mode = (st->st_mode & _S_IFDIR ? 0040000 : 0100000) | (st->st_mode & _S_IWRITE ? 0644 : 0444);
    if (st->st_mode & _S_IFDIR)
        mode |= 0111;
    *(u32 *)(b + 0) = st->st_dev;
    *(u32 *)(b + 4) = 1;
    *(u16 *)(b + 8) = (u16)mode;
    *(u16 *)(b + 10) = 1;
    *(u32 *)(b + 12) = 501;
    *(u32 *)(b + 16) = 501;
    *(u32 *)(b + 24) = (u32)st->st_atime;
    *(u32 *)(b + 32) = (u32)st->st_mtime;
    *(u32 *)(b + 40) = (u32)st->st_ctime;
    *(u64 *)(b + 48) = (u64)st->st_size;
    *(u64 *)(b + 56) = ((u64)st->st_size + 511) / 512;
    *(u32 *)(b + 64) = 4096;
}
u32 h_stat(u32 path, u32 buf)
{
    char p[MAX_PATH * 2];
    struct _stati64 st;
    rt_host_path(S(path), p, sizeof p);
    size_t n = strlen(p);
    while (n > 3 && (p[n - 1] == '/' || p[n - 1] == '\\'))
        p[--n] = 0;
    if (rt_bundle_absent(p) || (nunlinked && unlinked_has(p))) {
        rt_set_errno(ENOENT);
        return (u32)-1;
    }
    if (_stati64(p, &st)) {
        rt_set_errno(errno);
        return (u32)-1;
    }
    put_stat(buf, &st);
    return 0;
}
u32 h_fstat(u32 fd, u32 buf)
{
    struct _stati64 st;
    if (_fstati64((int)fd, &st)) {
        rt_set_errno(errno);
        return (u32)-1;
    }
    put_stat(buf, &st);
    return 0;
}
u32 h_statfs(u32 path, u32 buf)
{
    (void)path;
    u8 *b = GP(buf);
    memset(b, 0, 348);
    *(u32 *)(b + 0) = 4096;
    *(u32 *)(b + 4) = 4096;
    *(u64 *)(b + 8) = 1u << 22;
    *(u64 *)(b + 16) = 1u << 21;
    *(u64 *)(b + 24) = 1u << 21;
    return 0;
}

u32 h_time(u32 t)
{
    u32 now = (u32)time(NULL);
    if (t)
        wr32(t, now);
    return now;
}

static void filetime_now(u64 *us)
{
    FILETIME ft;
    GetSystemTimePreciseAsFileTime(&ft);
    u64 v = ((u64)ft.dwHighDateTime << 32 | ft.dwLowDateTime) / 10;
    *us = v - 11644473600000000ull;
}

u32 h_gettimeofday(u32 tv, u32 tz)
{
    u64 us;
    filetime_now(&us);
    if (tv) {
        wr32(tv, (u32)(us / 1000000));
        wr32(tv + 4, (u32)(us % 1000000));
    }
    if (tz) {
        wr32(tz, 0);
        wr32(tz + 4, 0);
    }
    return 0;
}

u64 h_mach_absolute_time(void)
{
    LARGE_INTEGER q, f;
    QueryPerformanceCounter(&q);
    QueryPerformanceFrequency(&f);
    return (u64)((double)q.QuadPart * 1e9 / (double)f.QuadPart);
}
u32 h_mach_timebase_info(u32 info)
{
    wr32(info, 1);
    wr32(info + 4, 1);
    return 0;
}

static void put_tm(u32 out, const struct tm *t, long gmtoff, const char *zone)
{
    u32 *o = GP(out);
    o[0] = (u32)t->tm_sec; o[1] = (u32)t->tm_min; o[2] = (u32)t->tm_hour; o[3] = (u32)t->tm_mday;
    o[4] = (u32)t->tm_mon; o[5] = (u32)t->tm_year; o[6] = (u32)t->tm_wday; o[7] = (u32)t->tm_yday;
    o[8] = (u32)t->tm_isdst; o[9] = (u32)gmtoff; o[10] = GA(zone);
}
u32 h_localtime_r(u32 tp, u32 out)
{
    time_t t = (time_t)(s32)rd32(tp);
    struct tm tm, g;
    localtime_s(&tm, &t);
    gmtime_s(&g, &t);
    long off = (long)(mktime(&tm) - mktime(&g));
    put_tm(out, &tm, off, "LOC");
    return out;
}
u32 h_localtime(u32 tp)
{
    static u32 buf[11];
    return h_localtime_r(tp, GA(buf));
}
u32 h_gmtime_r(u32 tp, u32 out)
{
    time_t t = (time_t)(s32)rd32(tp);
    struct tm tm;
    gmtime_s(&tm, &t);
    put_tm(out, &tm, 0, "UTC");
    return out;
}

u32 h_divsi3(u32 a, u32 b) { return b ? (u32)((s32)a == INT32_MIN && (s32)b == -1 ? a : (u32)((s32)a / (s32)b)) : 0; }
u32 h_modsi3(u32 a, u32 b) { return b && !((s32)a == INT32_MIN && (s32)b == -1) ? (u32)((s32)a % (s32)b) : 0; }
u32 h_udivsi3(u32 a, u32 b) { return b ? a / b : 0; }
u32 h_umodsi3(u32 a, u32 b) { return b ? a % b : 0; }
u64 h_divdi3(u64 a, u64 b) { return b ? (u64)((s64)a / (s64)b) : 0; }
u64 h_udivdi3(u64 a, u64 b) { return b ? a / b : 0; }
u64 h_umoddi3(u64 a, u64 b) { return b ? a % b : 0; }
u64 h_fixdfdi(double x)
{
    if (x != x) return 0;
    if (x >= 9223372036854775808.0) return 0x7fffffffffffffffull;
    if (x <= -9223372036854775808.0) return 0x8000000000000000ull;
    return (u64)(s64)x;
}
u64 h_fixunsdfdi(double x)
{
    if (!(x > 0)) return 0;
    if (x >= 18446744073709551616.0) return ~0ull;
    return (u64)x;
}
double h_floatdidf(u64 x) { return (double)(s64)x; }
double h_floatundidf(u64 x) { return (double)x; }

u32 h_getifaddrs(u32 out)
{
    u8 *b = calloc(1, 28 + 4 + 20);
    if (!b) {
        rt_set_errno(ENOMEM);
        return (u32)-1;
    }
    u8 *name = b + 28, *dl = b + 32;
    memcpy(name, "en0", 4);
    dl[0] = 20;
    dl[1] = 18;
    dl[2] = 1;
    dl[4] = 6;
    dl[5] = 3;
    dl[6] = 6;
    memcpy(dl + 8, "en0", 3);
    dl[11] = 0x02;
    wr32(GA(b) + 4, GA(name));
    wr32(GA(b) + 8, 0x8843);
    wr32(GA(b) + 12, GA(dl));
    wr32(out, GA(b));
    return 0;
}
void h_freeifaddrs(u32 p) { free(GP(p)); }

u32 h_socket(u32 domain, u32 type, u32 proto)
{
    char what[64];
    snprintf(what, sizeof what, "socket(%u, %u, %u)", domain, type, proto);
    rt_unimpl(what, rt_cpu()->r[14]);
    rt_set_errno(ENETDOWN);
    return (u32)-1;
}

u32 h_wcslen(u32 s)
{
    u32 n = 0;
    while (rd32(s + 4 * n))
        n++;
    return n;
}
u32 h_wcscpy(u32 d, u32 s)
{
    u32 i = 0;
    do
        wr32(d + 4 * i, rd32(s + 4 * i));
    while (rd32(s + 4 * i++));
    return d;
}
u32 h_wcscmp(u32 a, u32 b)
{
    for (;; a += 4, b += 4) {
        s32 x = (s32)rd32(a), y = (s32)rd32(b);
        if (x != y)
            return x < y ? (u32)-1 : 1;
        if (!x)
            return 0;
    }
}
u32 h_wmemchr(u32 s, u32 ch, u32 n)
{
    for (u32 i = 0; i < n; i++)
        if (rd32(s + 4 * i) == ch)
            return s + 4 * i;
    return 0;
}
u32 h_wmemcmp(u32 a, u32 b, u32 n)
{
    for (u32 i = 0; i < n; i++) {
        s32 x = (s32)rd32(a + 4 * i), y = (s32)rd32(b + 4 * i);
        if (x != y)
            return x < y ? (u32)-1 : 1;
    }
    return 0;
}
u32 h_wmemcpy(u32 d, u32 s, u32 n) { memcpy(GP(d), GP(s), 4 * (size_t)n); return d; }
u32 h_wmemmove(u32 d, u32 s, u32 n) { memmove(GP(d), GP(s), 4 * (size_t)n); return d; }

u32 h_divmodsi4(u32 a, u32 b, u32 rem)
{
    u32 q = h_divsi3(a, b);
    wr32(rem, a - q * b);
    return q;
}
u64 h_moddi3(u64 a, u64 b) { return b && !((s64)a == INT64_MIN && (s64)b == -1) ? (u64)((s64)a % (s64)b) : 0; }
u64 h_fixsfdi(float x) { return h_fixdfdi(x); }
float h_floatdisf(u64 v) { return (float)(s64)v; }
void h_stack_chk_fail(CPU *c) { rt_fatal("stack smashing detected (return address 0x%08x)", c->r[14]); }
u32 h_getpagesize(void) { return 4096; }

u32 h_gmtime(u32 tp)
{
    static u32 buf[11];
    return h_gmtime_r(tp, GA(buf));
}
u32 h_mktime(u32 tmp)
{
    const u32 *i = GP(tmp);
    struct tm t = {0};
    t.tm_sec = (int)i[0], t.tm_min = (int)i[1], t.tm_hour = (int)i[2], t.tm_mday = (int)i[3];
    t.tm_mon = (int)i[4], t.tm_year = (int)i[5], t.tm_isdst = (int)i[8];
    time_t r = mktime(&t);
    if (r != (time_t)-1)
        put_tm(tmp, &t, (long)i[9], (const char *)GP(i[10]));
    return (u32)r;
}

u32 h_mkdir(u32 path, u32 mode)
{
    (void)mode;
    char p[MAX_PATH * 2];
    if (CreateDirectoryA(rt_host_path(S(path), p, sizeof p), NULL))
        return 0;
    rt_set_errno(GetLastError() == ERROR_ALREADY_EXISTS ? EEXIST : ENOENT);
    return (u32)-1;
}

typedef struct { HANDLE h; WIN32_FIND_DATAA d; int first; u8 ent[21 + 1024]; } Dir;
u32 h_opendir(u32 path)
{
    char p[MAX_PATH * 2], pat[MAX_PATH * 2 + 4];
    rt_host_path(S(path), p, sizeof p);
    snprintf(pat, sizeof pat, "%s" RT_SEP "*", p);
    Dir *d = calloc(1, sizeof *d);
    if (!d) {
        rt_set_errno(ENOMEM);
        return 0;
    }
    d->h = FindFirstFileA(pat, &d->d);
    if (d->h == INVALID_HANDLE_VALUE) {
        free(d);
        rt_set_errno(ENOENT);
        return 0;
    }
    d->first = 1;
    return GA(d);
}
u32 h_readdir(u32 dp)
{
    Dir *d = GP(dp);
    if (!d->first && !FindNextFileA(d->h, &d->d))
        return 0;
    d->first = 0;
    size_t n = strlen(d->d.cFileName);
    memset(d->ent, 0, 21);
    d->ent[16] = 21 + 1024 & 0xff;
    d->ent[17] = (21 + 1024) >> 8;
    d->ent[18] = (u8)n;
    d->ent[19] = (u8)(n >> 8);
    d->ent[20] = d->d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ? 4 : 8;
    memcpy(d->ent + 21, d->d.cFileName, n + 1);
    return GA(d->ent);
}
u32 h_closedir(u32 dp)
{
    Dir *d = GP(dp);
    FindClose(d->h);
    free(d);
    return 0;
}

u32 h_ftruncate(u32 fd, u64 len)
{
    if (_chsize_s((int)fd, (s64)len)) {
        rt_set_errno(errno);
        return (u32)-1;
    }
    return 0;
}
u32 h_pread(u32 fd, u32 buf, u32 n, u64 off)
{
    OVERLAPPED o = {0};
    o.Offset = (DWORD)off;
    o.OffsetHigh = (DWORD)(off >> 32);
    DWORD got = 0;
    HANDLE h = (HANDLE)_get_osfhandle((int)fd);
    if (h == INVALID_HANDLE_VALUE || (!ReadFile(h, GP(buf), n, &got, &o) && GetLastError() != ERROR_HANDLE_EOF)) {
        rt_set_errno(EIO);
        return (u32)-1;
    }
    return got;
}

typedef struct Map { u32 addr, len; int anon; struct Map *next; } Map;
static Map *maps;
static SRWLOCK map_lock = SRWLOCK_INIT;
u32 h_mmap(u32 addr, u32 len, u32 prot, u32 flags, u32 fd, u64 off)
{
    (void)addr;
    void *p = NULL;
    int anon = (flags & 0x1000) != 0;
    if (anon) {
        p = VirtualAlloc(NULL, len, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    } else {
        HANDLE f = (HANDLE)_get_osfhandle((int)fd);
        int wr = (prot & 2) != 0, priv = (flags & 2) != 0;
        HANDLE m = f == INVALID_HANDLE_VALUE ? NULL :
                   CreateFileMappingA(f, NULL, wr && !priv ? PAGE_READWRITE : wr ? PAGE_WRITECOPY : PAGE_READONLY,
                                      0, 0, NULL);
        if (m) {
            p = MapViewOfFile(m, wr ? (priv ? FILE_MAP_COPY : FILE_MAP_WRITE) : FILE_MAP_READ, (DWORD)(off >> 32),
                              (DWORD)off, len);
            CloseHandle(m);
        }
    }
    if (!p) {
        rt_log("[mmap] %u bytes (fd %d, prot %u, flags 0x%x): error %lu\n", len, (int)fd, prot, flags,
               GetLastError());
        rt_set_errno(ENOMEM);
        return (u32)-1;
    }
    if (!anon && fd < FDS && InterlockedCompareExchange(&fd_open[fd], FD_MAPPED, FD_WRITES) == FD_WRITES)
        rt_write_end();
    else if (!anon)
        stream_mapped((int)fd);
    Map *e = malloc(sizeof *e);
    if (!e)
        rt_fatal("out of memory (mmap)");
    *e = (Map){GA(p), len, anon, NULL};
    AcquireSRWLockExclusive(&map_lock);
    e->next = maps;
    maps = e;
    ReleaseSRWLockExclusive(&map_lock);
    return GA(p);
}
u32 h_munmap(u32 addr, u32 len)
{
    (void)len;
    AcquireSRWLockExclusive(&map_lock);
    Map **pp = &maps, *e;
    while ((e = *pp) && e->addr != addr)
        pp = &e->next;
    if (e)
        *pp = e->next;
    ReleaseSRWLockExclusive(&map_lock);
    if (!e) {
        rt_set_errno(EINVAL);
        return (u32)-1;
    }
    if (e->anon)
        VirtualFree(GP(addr), 0, MEM_RELEASE);
    else
        UnmapViewOfFile(GP(addr));
    free(e);
    return 0;
}
u32 h_msync(u32 addr, u32 len, u32 flags)
{
    (void)flags;
    return FlushViewOfFile(GP(addr), len) ? 0 : (u32)-1;
}

u32 h_if_nametoindex(u32 name) { return !strcmp(S(name), "en0"); }

u32 h_ZnamRKSt9nothrow_t(u32 n, u32 nt)
{
    (void)nt;
    return GA(malloc(n ? n : 1));
}

void h_dyld_register_func_for_add_image(u32 fn) { rt_call2(fn, rt_mh_header, RT_SLIDE); }

static u32 net_down(CPU *c, const char *what)
{
    rt_unimpl(what, c->r[14]);
    rt_set_errno(ENETDOWN);
    return (u32)-1;
}
u32 h_send(CPU *c) { return net_down(c, "send (no network)"); }
u32 h_recv(CPU *c) { return net_down(c, "recv (no network)"); }
u32 h_sendto(CPU *c) { return net_down(c, "sendto (no network)"); }
u32 h_recvfrom(CPU *c) { return net_down(c, "recvfrom (no network)"); }
u32 h_accept(CPU *c) { return net_down(c, "accept (no network)"); }
u32 h_bind(CPU *c) { return net_down(c, "bind (no network)"); }
u32 h_listen(CPU *c) { return net_down(c, "listen (no network)"); }
u32 h_connect(CPU *c) { return net_down(c, "connect (no network)"); }
u32 h_shutdown(CPU *c) { return net_down(c, "shutdown (no network)"); }
u32 h_setsockopt(CPU *c) { return net_down(c, "setsockopt (no network)"); }
u32 h_getsockopt(CPU *c) { return net_down(c, "getsockopt (no network)"); }
u32 h_getsockname(CPU *c) { return net_down(c, "getsockname (no network)"); }
u32 h_getpeername(CPU *c) { return net_down(c, "getpeername (no network)"); }
u32 h_select(CPU *c) { return net_down(c, "select (no network)"); }
u32 h_getaddrinfo(CPU *c)
{
    rt_unimpl("getaddrinfo (no network)", c->r[14]);
    return 4;
}
u32 h_gethostbyname(CPU *c)
{
    rt_unimpl("gethostbyname (no network)", c->r[14]);
    return 0;
}

u32 h_inet_addr(u32 s)
{
    unsigned a, b, c4, d;
    char tail;
    if (sscanf(S(s), "%u.%u.%u.%u%c", &a, &b, &c4, &d, &tail) != 4 || a > 255 || b > 255 || c4 > 255 || d > 255)
        return 0xFFFFFFFFu;
    return a | b << 8 | c4 << 16 | d << 24;
}
u32 h_inet_ntoa(u32 in)
{
    static __thread char buf[16];
    snprintf(buf, sizeof buf, "%u.%u.%u.%u", in & 255, in >> 8 & 255, in >> 16 & 255, in >> 24);
    return GA(buf);
}
u32 h_inet_pton(u32 af, u32 src, u32 dst)
{
    if (af != 2)
        return (u32)-1;
    u32 v = h_inet_addr(src);
    if (v == 0xFFFFFFFFu && strcmp(S(src), "255.255.255.255"))
        return 0;
    wr32(dst, v);
    return 1;
}
u32 h_inet_ntop(u32 af, u32 src, u32 dst, u32 n)
{
    if (af != 2 || n < 16)
        return 0;
    u32 in = rd32(src);
    snprintf(W(dst), n, "%u.%u.%u.%u", in & 255, in >> 8 & 255, in >> 16 & 255, in >> 24);
    return dst;
}
