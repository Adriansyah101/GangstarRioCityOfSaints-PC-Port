#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "compat.h"

#include "rt.h"

typedef struct { u32 addr; void (*fn)(CPU *); } DispatchEntry;
extern const DispatchEntry rt_dispatch[];
extern const unsigned rt_dispatch_count;

#define LK_SHIFT 6
static u32 *lk_first, lk_base, lk_buckets;

static void lk_build(void)
{
    lk_base = (rt_dispatch[0].addr & ~1u) & ~((1u << LK_SHIFT) - 1);
    lk_buckets = (((rt_dispatch[rt_dispatch_count - 1].addr & ~1u) - lk_base) >> LK_SHIFT) + 1;
    u32 *t = malloc(lk_buckets * sizeof *t);
    if (!t)
        rt_fatal("out of memory (dispatch index)");
    unsigned i = 0;
    for (u32 b = 0; b < lk_buckets; b++) {
        u32 start = lk_base + (b << LK_SHIFT);
        while (i < rt_dispatch_count && (rt_dispatch[i].addr & ~1u) < start)
            i++;
        t[b] = i;
    }
    lk_first = t;
}

void (*rt_lookup(u32 addr))(CPU *)
{
    if (!lk_first)
        lk_build();
    u32 a = addr & ~1u, b = (a - lk_base) >> LK_SHIFT;
    if (b >= lk_buckets)
        return NULL;
    for (unsigned i = lk_first[b]; i < rt_dispatch_count && (rt_dispatch[i].addr & ~1u) <= a; i++)
        if ((rt_dispatch[i].addr & ~1u) == a)
            return rt_dispatch[i].fn;
    return NULL;
}

static RtBridge hostfn[RT_HOSTFN_SIZE / 4];
static const char *hostfn_name[RT_HOSTFN_SIZE / 4];
static unsigned nhostfn;
static CRITICAL_SECTION hostfn_lock;
static INIT_ONCE hostfn_once = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK lock_init(INIT_ONCE *o, void *cs, void **ctx)
{
    (void)o, (void)ctx;
    InitializeCriticalSection(cs);
    return TRUE;
}

u32 rt_host_addr(RtBridge fn, const char *what)
{
    InitOnceExecuteOnce(&hostfn_once, lock_init, &hostfn_lock, NULL);
    EnterCriticalSection(&hostfn_lock);
    for (unsigned i = 0; i < nhostfn; i++)
        if (hostfn[i] == fn) {
            LeaveCriticalSection(&hostfn_lock);
            return RT_HOSTFN_BASE + 4 * i;
        }
    if (nhostfn == RT_HOSTFN_SIZE / 4)
        rt_fatal("too many host function addresses");
    hostfn[nhostfn] = fn;
    hostfn_name[nhostfn] = what;
    u32 a = RT_HOSTFN_BASE + 4 * nhostfn++;
    LeaveCriticalSection(&hostfn_lock);
    return a;
}

RtBridge rt_import_fn[RT_IMPORT_SIZE / 4];
const char *rt_import_name[RT_IMPORT_SIZE / 4];
unsigned rt_import_count;

const RtBridgeEntry *rt_bridge_by_name(const char *name)
{
    unsigned lo = 0, hi = rt_bridge_count;
    while (lo < hi) {
        unsigned mid = (lo + hi) / 2;
        int d = strcmp(rt_bridges[mid].name, name);
        if (!d)
            return &rt_bridges[mid];
        if (d < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    return NULL;
}

u32 rt_import_addr(const char *name)
{
    for (unsigned i = 0; i < rt_import_count; i++)
        if (!strcmp(rt_import_name[i], name))
            return RT_IMPORT_BASE + 4 * i;
    const RtBridgeEntry *e = rt_bridge_by_name(name);
    if (!e)
        return 0;
    if (rt_import_count == RT_IMPORT_SIZE / 4)
        rt_fatal("too many function imports");
    rt_import_fn[rt_import_count] = e->fn;
    rt_import_name[rt_import_count] = e->name;
    return RT_IMPORT_BASE + 4 * rt_import_count++;
}

const char *rt_addr_name(u32 a)
{
    if (a - RT_IMPORT_BASE < RT_IMPORT_SIZE && (a - RT_IMPORT_BASE) / 4 < rt_import_count)
        return rt_import_name[(a - RT_IMPORT_BASE) / 4];
    if (a - RT_HOSTFN_BASE < RT_HOSTFN_SIZE && (a - RT_HOSTFN_BASE) / 4 < nhostfn)
        return hostfn_name[(a - RT_HOSTFN_BASE) / 4];
    return NULL;
}

void (*rt_call_target(u32 a))(CPU *)
{
    if (a - RT_IMPORT_BASE < RT_IMPORT_SIZE) {
        unsigned i = (a - RT_IMPORT_BASE) / 4;
        if (i < rt_import_count && !(a & 3)) {
            if (rt_trace)
                rt_log("[call] %s (via pointer)\n", rt_import_name[i]);
            return rt_import_fn[i];
        }
    } else if (a - RT_HOSTFN_BASE < RT_HOSTFN_SIZE) {
        unsigned i = (a - RT_HOSTFN_BASE) / 4;
        if (i < nhostfn && !(a & 3))
            return hostfn[i];
    }
    return rt_lookup(a);
}

static void (*indirect_target(CPU *c, u32 target))(CPU *)
{
    void (*fn)(CPU *) = rt_call_target(target);
    if (!fn)
        rt_fatal("[UNIMPL] indirect call to 0x%08x (file 0x%08x): not a function start, lr 0x%08x", target,
                 target - RT_SLIDE, c->r[14]);
    return fn;
}

void recomp_dispatch_indirect(CPU *c, u32 target) { indirect_target(c, target)(c); }

void recomp_dispatch_ic(CPU *c, u32 target, u64 *ic)
{
    void (*fn)(CPU *) = indirect_target(c, target);
    if (!rt_trace)
        __atomic_store_n(ic, (u64)(u32)(uintptr_t)fn << 32 | target, __ATOMIC_RELAXED);
    fn(c);
}

#define MAGIC_RET 0x0FFF0000u

u64 rt_guest_call64(CPU *c, u32 fn, int n, const u32 *args)
{
    u32 save[4] = {c->r[0], c->r[1], c->r[2], c->r[3]};
    u32 sp = c->r[13], lr = c->r[14];
    u32 nsp = sp;
    if (n > 4) {
        nsp = (sp - 4u * (u32)(n - 4)) & ~7u;
        for (int i = 4; i < n; i++)
            wr32(nsp + 4u * (u32)(i - 4), args[i]);
    } else {
        nsp &= ~7u;
    }
    for (int i = 0; i < 4; i++)
        c->r[i] = i < n ? args[i] : 0;
    c->r[13] = nsp;
    c->r[14] = MAGIC_RET;
    recomp_dispatch_indirect(c, fn);
    u32 r0 = c->r[0], r1 = c->r[1];
    for (int i = 0; i < 4; i++)
        c->r[i] = save[i];
    c->r[13] = sp;
    c->r[14] = lr;
    return (u64)r1 << 32 | r0;
}

u32 rt_guest_call(CPU *c, u32 fn, int n, const u32 *args) { return (u32)rt_guest_call64(c, fn, n, args); }
u32 rt_call1(u32 fn, u32 a) { u32 v[] = {a}; return rt_guest_call(rt_cpu(), fn, 1, v); }
u32 rt_call2(u32 fn, u32 a, u32 b) { u32 v[] = {a, b}; return rt_guest_call(rt_cpu(), fn, 2, v); }
u32 rt_call3(u32 fn, u32 a, u32 b, u32 c3) { u32 v[] = {a, b, c3}; return rt_guest_call(rt_cpu(), fn, 3, v); }
u32 rt_call4(u32 fn, u32 a, u32 b, u32 c3, u32 d)
{
    u32 v[] = {a, b, c3, d};
    return rt_guest_call(rt_cpu(), fn, 4, v);
}

typedef struct { char *what; u32 lr; u32 hits; } Unimpl;
static Unimpl *unimpl;
static unsigned nunimpl, capunimpl;
static CRITICAL_SECTION unimpl_lock;
static INIT_ONCE unimpl_once = INIT_ONCE_STATIC_INIT;

void rt_unimpl(const char *what, u32 lr)
{
    InitOnceExecuteOnce(&unimpl_once, lock_init, &unimpl_lock, NULL);
    EnterCriticalSection(&unimpl_lock);
    for (unsigned i = 0; i < nunimpl; i++)
        if (!strcmp(unimpl[i].what, what)) {
            unimpl[i].hits++;
            LeaveCriticalSection(&unimpl_lock);
            return;
        }
    if (nunimpl == capunimpl) {
        capunimpl = capunimpl ? capunimpl * 2 : 256;
        unimpl = rt_grow(unimpl, capunimpl, sizeof *unimpl, "unimpl list");
    }
    unimpl[nunimpl].what = strdup(what);
    unimpl[nunimpl].lr = lr;
    unimpl[nunimpl++].hits = 1;
    LeaveCriticalSection(&unimpl_lock);
    rt_log("[UNIMPL] %s (lr 0x%08x, file 0x%08x)\n", what, lr, lr - RT_SLIDE);
}

void rt_missing_import(CPU *c, const char *name)
{
    rt_unimpl(name, c->r[14]);
    c->r[0] = 0;
    c->r[1] = 0;
}

static int by_hits(const void *a, const void *b)
{
    const Unimpl *x = a, *y = b;
    if (x->hits != y->hits)
        return x->hits < y->hits ? 1 : -1;
    return strcmp(x->what, y->what);
}

void rt_unimpl_report(void)
{
    if (!nunimpl)
        return;
    InitOnceExecuteOnce(&unimpl_once, lock_init, &unimpl_lock, NULL);
    EnterCriticalSection(&unimpl_lock);
    qsort(unimpl, nunimpl, sizeof *unimpl, by_hits);
    rt_log("[UNIMPL] %u distinct, by calls:\n", nunimpl);
    for (unsigned i = 0; i < nunimpl; i++)
        rt_log("  %8u  %s  (first lr 0x%08x)\n", unimpl[i].hits, unimpl[i].what, unimpl[i].lr);
    LeaveCriticalSection(&unimpl_lock);
}
