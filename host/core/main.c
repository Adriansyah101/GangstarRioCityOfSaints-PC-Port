#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "compat.h"

#include "crash.h"
#include "game_hooks.h"
#include "loader.h"
#include "ns.h"
#include "objc.h"
#include "rt.h"
#include "scrub.h"
#include "ui.h"
#include "window.h"

DWORD NvOptimusEnablement = 0x00000001;
int AmdPowerXpressRequestHighPerformance = 1;

static char app_dir[MAX_PATH], exe_dir[MAX_PATH];
double rt_exit_after;
static unsigned quit_at, crash_at;

void rt_objc_init(void);
void rt_objc_image(void);
void rt_objc_load(void);
void rt_protect_image(void);
extern char rt_reserve_start[];
extern IMAGE_DOS_HEADER __ImageBase;

typedef struct { u32 addr; void (*fn)(CPU *); } DispatchEntry;
extern const DispatchEntry rt_dispatch[];
extern const unsigned rt_dispatch_count;

static int is_dir(const char *p)
{
    DWORD a = GetFileAttributesA(p);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

static int has_game(const char *dir)
{
    char p[MAX_PATH * 2];
    if (snprintf(p, sizeof p, "%s" RT_SEP RT_GAME_NAME, dir) >= (int)sizeof p)
        return 0;
    DWORD a = GetFileAttributesA(p);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

static int find_app(int argc, char **argv)
{
    for (int i = 1; i + 1 < argc; i++)
        if (!strcmp(argv[i], "--app"))
            return GetFullPathNameA(argv[i + 1], sizeof app_dir, app_dir, NULL) && has_game(app_dir);
    static const char *const rel[] = {"", RT_SEP "..", RT_SEP ".." RT_SEP ".."};
    for (size_t i = 0; i < sizeof rel / sizeof *rel; i++) {
        char tmp[MAX_PATH * 2];
        snprintf(tmp, sizeof tmp, "%s%s" RT_SEP RT_GAME_NAME ".app", exe_dir, rel[i]);
        if (GetFullPathNameA(tmp, sizeof app_dir, app_dir, NULL) && is_dir(app_dir) && has_game(app_dir))
            return 1;
    }
    return 0;
}

static u32 guest_fn_at(u32 eip)
{
    u32 best = 0, best_host = 0;
    for (unsigned i = 0; i < rt_dispatch_count; i++) {
        u32 h = GA(rt_dispatch[i].fn);
        if (h <= eip && h > best_host) {
            best_host = h;
            best = rt_dispatch[i].addr & ~1u;
        }
    }
    return best;
}

static LONG report_fault(EXCEPTION_POINTERS *e)
{
    static char why[128];
    DWORD code = e->ExceptionRecord->ExceptionCode;
    rt_crash_begin(RT_EXIT_CRASH);
    u32 eip = (u32)(uintptr_t)e->ExceptionRecord->ExceptionAddress;
    if (code == EXCEPTION_ACCESS_VIOLATION) {
        u32 addr = (u32)e->ExceptionRecord->ExceptionInformation[1];
        ULONG_PTR kind = e->ExceptionRecord->ExceptionInformation[0];
        const char *what = kind == 8 ? "execute" : kind ? "write" : "read";
        const char *g = rt_guard_name(addr), *imp = rt_addr_name(addr);
        rt_log("\n[fault] %s of 0x%08x at host 0x%08x%s%s%s%s\n", what, addr, eip,
               g ? " (missing data import " : "", g ? g : "", imp ? " (import address of " : "", imp ? imp : "");
        if (addr < RT_PAGEZERO_END)
            rt_log("[fault] NULL-pointer field access (offset 0x%x); the device faults here as well\n", addr);
        snprintf(why, sizeof why, "The game crashed: a bad memory %s at 0x%08x (host 0x%08x).", what, addr, eip);
    } else {
        rt_log("\n[fault] exception 0x%08lx at host 0x%08x\n", code, eip);
        snprintf(why, sizeof why, "The game crashed: %s 0x%08lx (host 0x%08x).",
                 code == EXCEPTION_STACK_OVERFLOW ? "stack overflow" : "exception", code, eip);
    }
    u32 fn = guest_fn_at(eip);
    if (fn)
        rt_log("[fault] host code of F_%x (file 0x%x)\n", fn, fn - RT_SLIDE);
    RtThread *t = rt_thread_if();
    if (t) {
        CPU *c = &t->cpu;
        rt_log("guest thread %d r0-r3 %08x %08x %08x %08x  r4-r7 %08x %08x %08x %08x\n"
               "      r8-r12 %08x %08x %08x %08x %08x  sp %08x lr %08x\n", t->id, c->r[0], c->r[1], c->r[2],
               c->r[3], c->r[4], c->r[5], c->r[6], c->r[7], c->r[8], c->r[9], c->r[10], c->r[11], c->r[12],
               c->r[13], c->r[14]);
    }
    rt_unimpl_report();
    rt_crash_end(why, e);
}

static LONG CALLBACK on_fault(EXCEPTION_POINTERS *e)
{
    DWORD code = e->ExceptionRecord->ExceptionCode;
    if (code != EXCEPTION_ACCESS_VIOLATION && code != EXCEPTION_ILLEGAL_INSTRUCTION &&
        code != EXCEPTION_INT_DIVIDE_BY_ZERO && code != EXCEPTION_STACK_OVERFLOW &&
        code != EXCEPTION_DATATYPE_MISALIGNMENT)
        return EXCEPTION_CONTINUE_SEARCH;
    u32 eip = (u32)(uintptr_t)e->ExceptionRecord->ExceptionAddress, base = (u32)(uintptr_t)&__ImageBase;
    const IMAGE_NT_HEADERS *nt = (const IMAGE_NT_HEADERS *)((const u8 *)&__ImageBase + __ImageBase.e_lfanew);
    if (eip - base >= nt->OptionalHeader.SizeOfImage)
        return EXCEPTION_CONTINUE_SEARCH;
    return report_fault(e);
}

static LONG WINAPI on_unhandled(EXCEPTION_POINTERS *e) { return report_fault(e); }

static DWORD WINAPI exit_watch(void *p)
{
    (void)p;
    Sleep((DWORD)(rt_exit_after * 1000.0));
    rt_log("[main] --exit-after %.1f s reached\n", rt_exit_after);
    rt_unimpl_report();
    ExitProcess(0);
}

static unsigned env_frame(const char *name)
{
    const char *v = getenv(name);
    return v ? (unsigned)strtoul(v, NULL, 10) : 0;
}

int rt_test_run(void) { return quit_at || rt_exit_after > 0; }

void rt_test_frame(unsigned frame)
{
    if (crash_at && frame >= crash_at) {
        rt_log("[crash] GR_CRASH_TEST: a write to 0xfffffff0 on frame %u\n", frame);
        *(volatile u32 *)GP(0xfffffff0u) = 1;
    }
    if (quit_at && frame >= quit_at)
        ui_terminate("GR_QUIT_AT reached");
}

int main(int argc, char **argv)
{
    char path[MAX_PATH * 2], err[512] = "";
    GetModuleFileNameA(NULL, exe_dir, sizeof exe_dir);
    char *s = strrchr(exe_dir, RT_SEPC);
    if (s)
        *s = 0;
    quit_at = env_frame("GR_QUIT_AT");
    crash_at = env_frame("GR_CRASH_TEST");
    rt_scrub_init();
    rt_scrub_path(exe_dir, "%EXE%");
    const char *log_env = getenv("RT_LOG"), *log_on = getenv("GR_LOG");
    if (log_env && *log_env)
        snprintf(path, sizeof path, "%s", log_env);
    else
        snprintf(path, sizeof path, "%s" RT_SEP RT_LOG_NAME, exe_dir);
    rt_log_off = log_on && !strcmp(log_on, "0");
    rt_log_open(rt_log_off ? NULL : path, getenv(RT_UPDATED_ENV) != NULL);
    _putenv(RT_UPDATED_ENV "=");
    rt_crash_arm(path);
    if (!AddVectoredExceptionHandler(1, on_fault))
        rt_log("[crash] no fault handler (error %lu)\n", GetLastError());
    SetUnhandledExceptionFilter(on_unhandled);
    snprintf(path, sizeof path, "%s" RT_SEP RT_GAME_NAME ".ini", exe_dir);
    rt_config_load(path, game_settings_template());
    game_settings_apply();
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--trace"))
            rt_trace = 1;
        else if (!strcmp(argv[i], "--exit-after") && i + 1 < argc)
            rt_exit_after = atof(argv[++i]);
        else if (!strcmp(argv[i], "--taps") && i + 1 < argc)
            game_input_script(argv[++i]);
        else if (!strcmp(argv[i], "--keys") && i + 1 < argc)
            game_input_keys(argv[++i]);
        else if (!strcmp(argv[i], "--update-preview") && i + 1 < argc)
            game_update_preview(argv[++i]);
        else if (!strcmp(argv[i], "--shots") && i + 2 < argc) {
            win_shots(argv[i + 1], atof(argv[i + 2]));
            i += 2;
        }
    }

    if (rt_exit_after > 0) {
        HANDLE w = CreateThread(NULL, 0, exit_watch, NULL, 0, NULL);
        if (w)
            CloseHandle(w);
    }
    if ((u32)(uintptr_t)rt_reserve_start != RT_RESERVE_START)
        rt_fatal("the exe's reserved range starts at %p, not 0x%x (link with gangstar.ld)", rt_reserve_start,
                 RT_RESERVE_START);
    if (!find_app(argc, argv))
        rt_fatal("no " RT_GAME_NAME ".app with the game executable next to " RT_EXE_NAME " (or give --app <folder>)");
    rt_scrub_path(app_dir, "%APP%");
    snprintf(path, sizeof path, "%s" RT_SEP RT_GAME_NAME, app_dir);

    RtThread *t = rt_thread_new(8u << 20);
    CPU *c = &t->cpu;
    rt_paths_init(app_dir, exe_dir);
    rt_objc_init();
    ns_init();
    ui_init();
    if (rt_load(path, err, sizeof err))
        rt_fatal("loading the game: %s", err);
    ns_fix_cfstrings();
    rt_objc_image();
    rt_protect_image();
    rt_objc_load();

    static char exe_path[MAX_PATH * 2];
    snprintf(exe_path, sizeof exe_path, "%s/%s", rt_guest_bundle, RT_GAME_NAME);
    static u32 gargv[2], genvp[1], gapple[2];
    gargv[0] = GA(exe_path);
    gapple[0] = GA(exe_path);
    for (u32 i = 0; i < rt_ninit; i++) {
        u32 fn = rd32(rt_init_funcs + 4 * i);
        if (rt_trace)
            rt_log("[init] %u/%u 0x%08x\n", i + 1, rt_ninit, fn);
        u32 args[4] = {1, GA(gargv), GA(genvp), GA(gapple)};
        rt_guest_call(c, fn, 4, args);
    }
    rt_log("[main] %u initializers done; entering start at 0x%x\n", rt_ninit, rt_entry);

    u32 sp = (c->r[13] - 64) & ~7u;
    u32 w[] = {1, GA(exe_path), 0, 0, GA(exe_path), 0};
    for (unsigned i = 0; i < sizeof w / sizeof *w; i++)
        wr32(sp + 4 * i, w[i]);
    c->r[13] = sp;
    c->r[14] = 0x0FFF0000u;
    recomp_dispatch_indirect(c, rt_entry);
    rt_log("[main] start returned\n");
    rt_unimpl_report();
    return 0;
}
