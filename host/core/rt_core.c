#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "compat.h"

#include "crash.h"
#include "rt.h"
#include "scrub.h"

static FILE *logf;
static CRITICAL_SECTION log_lock;
static int log_ready;
int rt_trace, rt_log_off;

void rt_log_open(const char *path, int keep)
{
    if (!log_ready) {
        InitializeCriticalSection(&log_lock);
        log_ready = 1;
    }
    if (!path)
        return;
    logf = fopen(path, keep ? "a" : "w");
    if (logf && !keep)
        logf = freopen(path, "a", logf);
    if (!logf)
        rt_log("[log] cannot write the log file: %s\n", strerror(errno));
}

int rt_vlog(const char *fmt, va_list ap)
{
    if (!log_ready)
        rt_log_open(NULL, 0);
    if (rt_log_off)
        return -1;
    char buf[2048], *p = buf;
    size_t cap = sizeof buf;
    va_list aq;
    va_copy(aq, ap);
    int n = vsnprintf(buf, sizeof buf, fmt, ap);
    if (n < 0) {
        va_end(aq);
        return n;
    }
    size_t len = (size_t)n;
    if (len + SCRUB_ROOM > cap && (p = malloc(len + SCRUB_ROOM))) {
        cap = len + SCRUB_ROOM;
        vsnprintf(p, cap, fmt, aq);
    } else if (!p) {
        p = buf;
        len = len < cap ? len : cap - 1;
    }
    va_end(aq);
    len = rt_scrub(p, len, cap);
    EnterCriticalSection(&log_lock);
    fwrite(p, 1, len, stderr);
    fflush(stderr);
    if (logf) {
        fwrite(p, 1, len, logf);
        fflush(logf);
    }
    LeaveCriticalSection(&log_lock);
    if (p != buf)
        free(p);
    return n;
}

void rt_log(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    rt_vlog(fmt, ap);
    va_end(ap);
}

void rt_fatal(const char *fmt, ...)
{
    static char why[1024];
    va_list ap;
    rt_crash_begin(RT_EXIT_FATAL);
    va_start(ap, fmt);
    vsnprintf(why, sizeof why, fmt, ap);
    va_end(ap);
    rt_log("\n[fatal] %s\n", why);
    rt_unimpl_report();
    rt_crash_end(why, NULL);
}

void *rt_grow(void *p, size_t count, size_t size, const char *what)
{
    void *q = size && count <= SIZE_MAX / size ? realloc(p, count * size) : NULL;
    if (!q)
        rt_fatal("out of memory (%s)", what);
    return q;
}

static __thread RtThread *cur;
static volatile LONG next_id;

#define STACK_SLACK 0x10000u
#define STACK_HEADROOM 0x400u
#define FAULT_STACK 0x8000u

RtThread *rt_thread_new(u32 stack_size)
{
    RtThread *t = calloc(1, sizeof *t);
    if (!t)
        rt_fatal("out of memory (thread)");
    stack_size = (stack_size + 0xFFFFu) & ~0xFFFFu;
    u8 *st = VirtualAlloc(NULL, stack_size + STACK_SLACK, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!st)
        rt_fatal("no memory for a %u-byte guest stack", stack_size);
    DWORD old;
    VirtualProtect(st, STACK_SLACK, PAGE_NOACCESS, &old);
    t->stack_lo = GA(st) + STACK_SLACK;
    t->stack_hi = GA(st) + STACK_SLACK + stack_size;
    t->cpu.r[13] = t->stack_hi - STACK_HEADROOM;
    t->cpu.rt = t;
    t->id = (int)InterlockedIncrement(&next_id);
    cur = t;
    ULONG guarantee = FAULT_STACK;
    if (!SetThreadStackGuarantee(&guarantee))
        rt_log("[crash] thread %d: no stack kept for a stack overflow report (error %lu)\n", t->id, GetLastError());
    return t;
}

RtThread *rt_thread_if(void) { return cur; }

RtThread *rt_thread(void)
{
    if (!cur)
        rt_thread_new(512 * 1024);
    return cur;
}

void rt_thread_end(void)
{
    RtThread *t = cur;
    if (!t)
        return;
    cur = NULL;
    VirtualFree(GP(t->stack_lo - STACK_SLACK), 0, MEM_RELEASE);
    for (RtJmp *j = t->jmps, *n; j; j = n) {
        n = j->next;
        free(j);
    }
    free(t->msg_cache);
    free(t);
}

static const char *trap_name(int k)
{
    switch (k) {
    case TRAP_UDF: return "undefined instruction / trap";
    case TRAP_FALLOFF: return "ran off the end of the code";
    case TRAP_NORETURN: return "a no-return call returned";
    case TRAP_RESUME: return "SjLj resume at an unknown label";
    case TRAP_IJUMP: return "unresolved indirect jump";
    case TRAP_ALIGN: return "unaligned exclusive access";
    }
    return "?";
}

void rt_trap(CPU *c, u32 site, int kind)
{
    rt_fatal("guest trap at 0x%08x (file 0x%08x): %s (lr 0x%08x, r0 0x%08x)", site, site - RT_SLIDE,
             trap_name(kind), c->r[14], c->r[0]);
}

void rt_svc(CPU *c, u32 site, u32 imm)
{
    rt_fatal("guest svc #%u at 0x%08x (r12 %u)", imm, site, c->r[12]);
}

void rt_frame_push(CPU *c, RtFrame *f)
{
    RtThread *t = c->rt;
    f->prev = t->top;
    f->guest_sp = c->r[13];
    f->fc = 0;
    t->top = f;
}

void rt_frame_pop(CPU *c, RtFrame *f)
{
    (void)f;
    RtThread *t = c->rt;
    t->top = f->prev;
}

__attribute__((noreturn, noinline)) void rt_longjmp_host(void **jb)
{
    __builtin_longjmp(jb, 1);
}

__attribute__((noreturn)) void rt_resume_context(CPU *c, u32 fc)
{
    RtThread *t = c->rt;
    RtFrame *f = t->top;
    while (f && f->fc != fc)
        f = f->prev;
    if (!f)
        rt_fatal("SjLj resume: no host frame registered function context 0x%08x", fc);
    t->top = f;
    c->r[7] = rd32(fc + 0x20);
    c->resume_pc = rd32(fc + 0x24);
    c->r[13] = rd32(fc + 0x28);
    rt_longjmp_host(f->jb);
}

void **rt_setjmp_prepare(CPU *c, u32 guest_buf, int sig)
{
    (void)sig;
    RtThread *t = c->rt;
    RtJmp *j = t->jmps;
    while (j && j->guest_buf != guest_buf)
        j = j->next;
    if (!j) {
        j = calloc(1, sizeof *j);
        if (!j)
            rt_fatal("out of memory (setjmp)");
        j->guest_buf = guest_buf;
        j->next = t->jmps;
        t->jmps = j;
    }
    memcpy(j->r, c->r, sizeof j->r);
    memcpy(j->d, &c->V.d[8], sizeof j->d);
    j->top = t->top;
    return j->jb;
}

static __attribute__((noreturn)) void rt_guest_longjmp(CPU *c, u32 guest_buf, u32 val)
{
    RtThread *t = c->rt;
    RtJmp *j = t->jmps;
    while (j && j->guest_buf != guest_buf)
        j = j->next;
    if (!j)
        rt_fatal("longjmp to 0x%08x: no setjmp was made there on this thread", guest_buf);
    for (int i = 4; i <= 14; i++)
        c->r[i] = j->r[i];
    memcpy(&c->V.d[8], j->d, sizeof j->d);
    c->r[0] = val ? val : 1;
    t->top = j->top;
    rt_longjmp_host(j->jb);
}

void I_longjmp(CPU *c) { rt_guest_longjmp(c, c->r[0], c->r[1]); }
void I_siglongjmp(CPU *c) { rt_guest_longjmp(c, c->r[0], c->r[1]); }
