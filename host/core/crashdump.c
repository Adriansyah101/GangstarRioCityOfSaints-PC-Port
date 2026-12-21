#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "compat.h"
#include <dbghelp.h>

#include "crash.h"
#include "ns.h"
#include "rt.h"
#include "scrub.h"

typedef BOOL(WINAPI *DumpFn)(HANDLE, DWORD, HANDLE, MINIDUMP_TYPE, PMINIDUMP_EXCEPTION_INFORMATION,
                             PMINIDUMP_USER_STREAM_INFORMATION, PMINIDUMP_CALLBACK_INFORMATION);

enum { DUMP_WAIT_MS = 20000 };

static char dump_path[MAX_PATH * 2], log_name[MAX_PATH];
static const char *dump_name;
static DumpFn write_dump;
static volatile LONG owner;
static int exit_code;
static MINIDUMP_EXCEPTION_INFORMATION fault_info;
static const char *dump_err;
static DWORD dump_code;
static wchar_t box_text[2048];

static const char *file_name(const char *path)
{
    const char *s = strrchr(path, RT_SEPC);
    return s ? s + 1 : path;
}

void rt_crash_arm(const char *log_path)
{
    const char *on = getenv("GR_CRASH_DUMP");
    snprintf(log_name, sizeof log_name, "%s", file_name(log_path));
    if (on && !strcmp(on, "0")) {
        rt_log("[crash] GR_CRASH_DUMP=0: a crash leaves no dump\n");
        return;
    }
    const char *dot = strrchr(file_name(log_path), '.');
    int stem = (int)((dot ? dot : log_path + strlen(log_path)) - log_path);
    if (snprintf(dump_path, sizeof dump_path, "%.*s.dmp", stem, log_path) >= (int)sizeof dump_path) {
        rt_log("[crash] a crash leaves no dump: the folder path is too long\n");
        return;
    }
    dump_name = file_name(dump_path);
    HMODULE lib = LoadLibraryExW(L"dbghelp.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    write_dump = lib ? (DumpFn)(void *)GetProcAddress(lib, "MiniDumpWriteDump") : NULL;
    if (!write_dump)
        rt_log("[crash] a crash leaves no dump: no MiniDumpWriteDump (error %lu)\n", GetLastError());
}

static _Noreturn void end(void)
{
    TerminateProcess(GetCurrentProcess(), (UINT)exit_code);
    ExitProcess((UINT)exit_code);
}

void rt_crash_begin(int code)
{
    LONG me = (LONG)GetCurrentThreadId(), was = InterlockedCompareExchange(&owner, me, 0);
    if (was == me)
        end();
    if (was)
        Sleep(INFINITE);
    exit_code = code;
}

static void scrub_streams(unsigned char *d, size_t n)
{
    const MINIDUMP_HEADER *h = (const MINIDUMP_HEADER *)d;
    const MINIDUMP_DIRECTORY *dir = (const MINIDUMP_DIRECTORY *)(d + h->StreamDirectoryRva);
    for (ULONG i = 0; i < h->NumberOfStreams; i++) {
        if (dir[i].StreamType != MemoryListStream)
            continue;
        const MINIDUMP_MEMORY_LIST *list = (const MINIDUMP_MEMORY_LIST *)(d + dir[i].Location.Rva);
        for (ULONG k = 0; k < list->NumberOfMemoryRanges; k++) {
            MINIDUMP_LOCATION_DESCRIPTOR m = list->MemoryRanges[k].Memory;
            if (m.Rva <= n && m.DataSize <= n - m.Rva)
                rt_scrub_memory(d + m.Rva, m.DataSize);
        }
    }
}

static int scrub_file(HANDLE f)
{
    DWORD n = GetFileSize(f, NULL);
    HANDLE map = CreateFileMappingW(f, NULL, PAGE_READWRITE, 0, 0, NULL);
    unsigned char *d = map ? MapViewOfFile(map, FILE_MAP_WRITE, 0, 0, 0) : NULL;
    int ok = 0;
    if (d) {
        scrub_streams(d, n);
        rt_scrub_dump(d, n);
        ok = UnmapViewOfFile(d);
    }
    if (map)
        CloseHandle(map);
    return ok;
}

static DWORD WINAPI dump_thread(void *unused)
{
    (void)unused;
    HANDLE f = CreateFileA(dump_path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_DELETE, NULL, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) {
        dump_err = "cannot create the file";
        dump_code = GetLastError();
        return 0;
    }
    const char *bad = NULL;
    if (!write_dump(GetCurrentProcess(), GetCurrentProcessId(), f, MiniDumpNormal | MiniDumpFilterModulePaths,
                    fault_info.ExceptionPointers ? &fault_info : NULL, NULL, NULL))
        bad = "MiniDumpWriteDump failed";
    else if (!scrub_file(f))
        bad = "cannot remove the private data";
    if (bad)
        dump_code = GetLastError();
    CloseHandle(f);
    if (bad)
        DeleteFileA(dump_path);
    dump_err = bad;
    return 0;
}

static int on_thread(DWORD(WINAPI *fn)(void *), DWORD ms)
{
    HANDLE t = CreateThread(NULL, 0, fn, NULL, 0, NULL);
    if (!t)
        return 0;
    int done = WaitForSingleObject(t, ms) == WAIT_OBJECT_0;
    CloseHandle(t);
    return done;
}

static int dump(void)
{
    if (!write_dump || (!fault_info.ExceptionPointers && !rt_entry))
        return 0;
    dump_err = "the writer did not finish";
    if (!on_thread(dump_thread, DUMP_WAIT_MS))
        DeleteFileA(dump_path);
    if (dump_err)
        rt_log("[crash] no dump: %s (error %lu)\n", dump_err, dump_code);
    else
        rt_log("[crash] wrote %s\n", dump_name);
    return !dump_err;
}

static DWORD WINAPI box_thread(void *unused)
{
    (void)unused;
    audio_silence();
    ClipCursor(NULL);
    MessageBoxW(NULL, box_text, L"" RT_GAME_TITLE, MB_OK | MB_ICONERROR | MB_TOPMOST | MB_SETFOREGROUND);
    return 0;
}

_Noreturn void rt_crash_end(const char *why, void *fault)
{
    static char text[2048];
    fault_info = (MINIDUMP_EXCEPTION_INFORMATION){GetCurrentThreadId(), fault, FALSE};
    int dumped = dump();
    if (rt_test_run())
        end();
    int n = snprintf(text, sizeof text - SCRUB_ROOM, RT_GAME_TITLE " has to stop.\n\n%s\n\n", why);
    if (dumped && !rt_log_off)
        n += snprintf(text + n, sizeof text - n, "Please send %s and %s (next to " RT_EXE_NAME
                      ") with your bug report.", log_name, dump_name);
    else if (dumped || !rt_log_off)
        n += snprintf(text + n, sizeof text - n, "Please send %s (next to " RT_EXE_NAME ") with your bug report.",
                      dumped ? dump_name : log_name);
    text[rt_scrub(text, (size_t)n, sizeof text - 1)] = 0;
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, box_text, 2048))
        MultiByteToWideChar(CP_ACP, 0, text, -1, box_text, 2048);
    if (!on_thread(box_thread, INFINITE))
        rt_log("[crash] no message box (error %lu)\n", GetLastError());
    end();
}
