#ifndef RT_RT_H
#define RT_RT_H

#include <stdarg.h>
#include <stddef.h>
#include <stdlib.h>

#include "arm_rt.h"
#include "layout.h"

#define RT_SEP "\\"
#define RT_SEPC '\\'
#define RT_EXE_NAME "gangstar3.exe"
#define RT_LOG_NAME "gangstarrio.log"
#define RT_UPDATED_ENV "GR_UPDATED"

typedef struct RtJmp {
    u32 guest_buf;
    void *jb[5];
    u32 r[16];
    u64 d[8];
    RtFrame *top;
    struct RtJmp *next;
} RtJmp;

typedef struct RtThread {
    CPU cpu;
    RtFrame *top;
    u32 stack_lo, stack_hi;
    RtJmp *jmps;
    int id;
    u32 sjlj_head;
    u32 eh_caught;
    u32 eh_uncaught;
    void *host;
    void *objc_pool;
    void *msg_cache;
    u32 errno_cell;
} RtThread;

RtThread *rt_thread(void);
RtThread *rt_thread_if(void);
static inline CPU *rt_cpu(void) { return &rt_thread()->cpu; }
RtThread *rt_thread_new(u32 stack_size);
void rt_thread_end(void);

u32 rt_guest_call(CPU *c, u32 fn, int n, const u32 *args);
u64 rt_guest_call64(CPU *c, u32 fn, int n, const u32 *args);
u32 rt_call1(u32 fn, u32 a);
u32 rt_call2(u32 fn, u32 a, u32 b);
u32 rt_call3(u32 fn, u32 a, u32 b, u32 c3);
u32 rt_call4(u32 fn, u32 a, u32 b, u32 c3, u32 d);

void (*rt_lookup(u32 addr))(CPU *);
void (*rt_call_target(u32 addr))(CPU *);

typedef void (*RtBridge)(CPU *);
typedef struct { const char *name; RtBridge fn; int impl; } RtBridgeEntry;
extern const RtBridgeEntry rt_bridges[];
extern const unsigned rt_bridge_count;
const RtBridgeEntry *rt_bridge_by_name(const char *name);
u32 rt_host_addr(RtBridge fn, const char *what);
u32 rt_import_addr(const char *name);
const char *rt_addr_name(u32 addr);
void rt_missing_import(CPU *c, const char *name);
void rt_unimpl(const char *what, u32 lr);
void rt_unimpl_report(void);

void rt_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
int rt_vlog(const char *fmt, va_list ap);
__attribute__((noreturn)) void rt_fatal(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void *rt_grow(void *p, size_t count, size_t size, const char *what);
void rt_log_open(const char *path, int keep);

extern int rt_trace, rt_log_off;

void rt_config_load(const char *path, const char *template_text);
int rt_config_int(const char *key);
int rt_config_default(const char *key);
void rt_config_set_int(const char *key, int v);

int rt_load(const char *exe_path, char *err, size_t errsz);
extern u32 rt_entry, rt_mh_header;

#define GP(a) ((void *)(uintptr_t)(u32)(a))
#define GA(p) ((u32)(uintptr_t)(p))
static inline u32 rd32(u32 a) { return *(ua32 *)GP(a); }
static inline void wr32(u32 a, u32 v) { *(ua32 *)GP(a) = v; }

#endif
