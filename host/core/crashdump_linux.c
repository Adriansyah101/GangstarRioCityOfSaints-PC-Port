#define _GNU_SOURCE
#include <errno.h>
#include <execinfo.h>
#include <fcntl.h>
#include <pthread.h>
#include <semaphore.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <ucontext.h>
#include <unistd.h>

#include <SDL3/SDL.h>

#include "crash.h"
#include "ns.h"
#include "rt.h"
#include "scrub.h"

enum { ALT_STACK = 65536, MAPS_BYTES = 65536, TEXT_BYTES = 4096, MAX_FRAMES = 64 };

typedef struct { char s[TEXT_BYTES]; size_t n; } Text;

static const int signals[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT};
static char dump_path[4096], log_name[256];
static const char *dump_name;
static int log_fd = -1, box_ready, dumped, exit_code;
static pid_t owner;
static sem_t box_wanted;
static const char *box_why;
static char alt_stack[ALT_STACK];

static const char *file_name(const char *path)
{
    const char *s = strrchr(path, '/');
    return s ? s + 1 : path;
}

static void add(Text *t, const char *s)
{
    while (*s && t->n < sizeof t->s - SCRUB_ROOM)
        t->s[t->n++] = *s++;
}

static void add_hex(Text *t, const char *label, u32 v)
{
    char s[9] = "";
    for (int i = 7; i >= 0; i--, v >>= 4)
        s[i] = "0123456789abcdef"[v & 15];
    add(t, label);
    add(t, s);
}

static void add_int(Text *t, const char *label, int v)
{
    char s[12] = "";
    int i = sizeof s - 1;
    unsigned u = v < 0 ? 0u - (unsigned)v : (unsigned)v;
    do
        s[--i] = (char)('0' + u % 10);
    while (u /= 10);
    if (v < 0)
        s[--i] = '-';
    add(t, label);
    add(t, s + i);
}

static int write_all(int fd, const char *p, size_t n)
{
    while (n) {
        ssize_t w = write(fd, p, n);
        if (w < 0 && errno == EINTR)
            continue;
        if (w <= 0)
            return 0;
        p += w;
        n -= (size_t)w;
    }
    return 1;
}

static int flush_to(int fd, Text *t)
{
    t->n = rt_scrub(t->s, t->n, sizeof t->s);
    int ok = write_all(fd, t->s, t->n);
    t->n = 0;
    return ok;
}

static void log_text(Text *t)
{
    t->n = rt_scrub(t->s, t->n, sizeof t->s);
    if (!rt_log_off) {
        write_all(STDERR_FILENO, t->s, t->n);
        if (log_fd >= 0)
            write_all(log_fd, t->s, t->n);
    }
    t->n = 0;
}

static void add_guest(Text *t)
{
    const RtThread *th = rt_thread_if();
    if (!th)
        return;
    add_int(t, "guest thread ", th->id);
    for (int i = 0; i < 15; i++) {
        add_int(t, i == 13 ? "  sp(r" : i == 14 ? "  lr(r" : i % 5 ? "  r" : "\n  r", i);
        add_hex(t, i >= 13 ? ") " : " ", th->cpu.r[i]);
    }
    add(t, "\n");
}

static void add_host(Text *t, const ucontext_t *uc)
{
    static const struct { const char *name; int reg; } regs[] = {
        {"eip ", REG_EIP}, {"  efl ", REG_EFL}, {"  err ", REG_ERR}, {"\neax ", REG_EAX}, {"  ebx ", REG_EBX},
        {"  ecx ", REG_ECX}, {"  edx ", REG_EDX}, {"\nesi ", REG_ESI}, {"  edi ", REG_EDI}, {"  ebp ", REG_EBP},
        {"  esp ", REG_ESP}};
    for (size_t i = 0; i < sizeof regs / sizeof *regs; i++)
        add_hex(t, regs[i].name, (u32)uc->uc_mcontext.gregs[regs[i].reg]);
    add(t, "\n");
}

static int write_modules(int fd, Text *t)
{
    static char maps[MAPS_BYTES];
    size_t n = 0;
    ssize_t r;
    int in = open("/proc/self/maps", O_RDONLY | O_CLOEXEC);
    if (in < 0)
        return 0;
    while (n < sizeof maps - 1 && (r = read(in, maps + n, sizeof maps - 1 - n)) > 0)
        n += (size_t)r;
    close(in);
    add(t, "modules:\n");
    for (char *line = maps, *end; (end = strchr(line, '\n')); line = end + 1) {
        *end = 0;
        const char *perm = strchr(line, ' ');
        if (!perm || perm[3] != 'x')
            continue;
        add(t, line);
        add(t, "\n");
        if (!flush_to(fd, t))
            return 0;
    }
    return 1;
}

static void dump(const char *why, const ucontext_t *uc)
{
    static Text t;
    void *frames[MAX_FRAMES];
    if (!dump_name || (!uc && !rt_entry))
        return;
    int fd = open(dump_path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644), ok = fd >= 0;
    if (ok) {
        add(&t, RT_GAME_TITLE " crash report\n");
        add(&t, why);
        add(&t, "\n");
        if (uc)
            add_host(&t, uc);
        add_guest(&t);
        ok = flush_to(fd, &t);
        int n = backtrace(frames, MAX_FRAMES);
        add(&t, "host stack:\n");
        for (int i = 0; i < n; i++) {
            add_hex(&t, "  ", (u32)(uintptr_t)frames[i]);
            add(&t, "\n");
        }
        ok = ok && flush_to(fd, &t) && write_modules(fd, &t);
    }
    int e = errno;
    if (fd >= 0 && close(fd) && ok) {
        e = errno;
        ok = 0;
    }
    t.n = 0;
    if (ok) {
        add(&t, "[crash] wrote ");
        add(&t, dump_name);
    } else {
        unlink(dump_path);
        add_int(&t, "[crash] no crash report: errno ", e);
    }
    add(&t, "\n");
    log_text(&t);
    dumped = ok;
}

void rt_crash_begin(int code)
{
    pid_t me = (pid_t)syscall(SYS_gettid), was = __sync_val_compare_and_swap(&owner, 0, me);
    if (was == me)
        _exit(exit_code);
    while (was)
        pause();
    exit_code = code;
}

_Noreturn void rt_crash_end(const char *why, void *fault)
{
    dump(why, fault);
    if (rt_test_run() || !box_ready)
        _exit(exit_code);
    box_why = why;
    sem_post(&box_wanted);
    for (;;)
        pause();
}

static void on_signal(int sig, siginfo_t *si, void *ctx)
{
    static Text t, why;
    const ucontext_t *uc = ctx;
    rt_crash_begin(RT_EXIT_CRASH);
    add_int(&why, "The game crashed: signal ", sig);
    add_hex(&why, ", address 0x", (u32)(uintptr_t)si->si_addr);
    add_hex(&why, " (host 0x", (u32)uc->uc_mcontext.gregs[REG_EIP]);
    add(&why, ").");
    add(&t, "\n[fault] ");
    add(&t, why.s);
    add(&t, "\n");
    add_guest(&t);
    log_text(&t);
    rt_crash_end(why.s, ctx);
}

static void *box_thread(void *unused)
{
    char text[TEXT_BYTES];
    (void)unused;
    while (sem_wait(&box_wanted))
        ;
    audio_silence();
    int logged = !rt_log_off;
    int n = snprintf(text, sizeof text - SCRUB_ROOM, RT_GAME_TITLE " has to stop.\n\n%s\n\n%s%s%s%s%s", box_why,
                     logged || dumped ? "Please send " : "", logged ? log_name : "", logged && dumped ? " and " : "",
                     dumped ? dump_name : "", logged || dumped ? " (next to the game) with your bug report." : "");
    text[rt_scrub(text, (size_t)n, sizeof text - 1)] = 0;
    if (!SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, RT_GAME_TITLE, text, NULL))
        rt_log("[crash] no message box: %s\n", SDL_GetError());
    _exit(exit_code);
}

void rt_crash_arm(const char *log_path)
{
    const char *on = getenv("GR_CRASH_DUMP");
    pthread_t box;
    void *frame;
    snprintf(log_name, sizeof log_name, "%s", file_name(log_path));
    const char *dot = strrchr(file_name(log_path), '.');
    int stem = (int)((dot ? dot : log_path + strlen(log_path)) - log_path);
    if (on && !strcmp(on, "0"))
        rt_log("[crash] GR_CRASH_DUMP=0: a crash leaves no report\n");
    else if (snprintf(dump_path, sizeof dump_path, "%.*s.crash", stem, log_path) >= (int)sizeof dump_path)
        rt_log("[crash] a crash leaves no report: the folder path is too long\n");
    else
        dump_name = file_name(dump_path);
    if (!rt_log_off && (log_fd = open(log_path, O_WRONLY | O_APPEND | O_CLOEXEC)) < 0)
        rt_log("[crash] a crash is not logged: %s\n", strerror(errno));
    backtrace(&frame, 1);
    sem_init(&box_wanted, 0, 0);
    int bad = pthread_create(&box, NULL, box_thread, NULL);
    if (bad)
        rt_log("[crash] a crash shows no message box: %s\n", strerror(bad));
    else
        pthread_detach(box);
    box_ready = !bad;
    stack_t ss = {.ss_sp = alt_stack, .ss_size = sizeof alt_stack};
    if (sigaltstack(&ss, NULL))
        rt_log("[crash] no signal stack: %s\n", strerror(errno));
    struct sigaction sa = {.sa_sigaction = on_signal, .sa_flags = SA_SIGINFO | SA_ONSTACK | SA_NODEFER};
    sigemptyset(&sa.sa_mask);
    for (size_t i = 0; i < sizeof signals / sizeof *signals; i++)
        if (sigaction(signals[i], &sa, NULL))
            rt_log("[crash] no handler for signal %d: %s\n", signals[i], strerror(errno));
}
