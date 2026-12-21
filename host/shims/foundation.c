#ifdef _WIN32
#include <direct.h>
#include <io.h>
#endif
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include "compat.h"

#include "game_hooks.h"
#include "hmap.h"
#include "ns.h"
#include "ns_internal.h"

const char *rt_guest_home = "/var/mobile/Applications/GANGSTAR";
const char *rt_guest_bundle = "/var/mobile/Applications/GANGSTAR/" RT_GAME_NAME ".app";
static char host_home[MAX_PATH], host_bundle[MAX_PATH], host_save[MAX_PATH], host_cache[MAX_PATH];

static const struct { const char *guest, *host; int cache; } home_map[] = {
    {"/Documents", "", 0}, {"/Library/Preferences", RT_SEP "Preferences", 0}, {"/Library", RT_SEP "Library", 1},
    {"/tmp", "", 1}};

u32 ns_main_thread_id;

static int prefix_of(const char *p, const char *pre)
{
    size_t n = strlen(pre);
    return !strncmp(p, pre, n) && (p[n] == 0 || p[n] == '/');
}

static char guest_cwd[1024] = "/";

static void guest_abs(const char *g, char *out, size_t n)
{
    char tmp[2048];
    if (g[0] == '/')
        snprintf(tmp, sizeof tmp, "%s", g);
    else
        snprintf(tmp, sizeof tmp, "%s/%s", guest_cwd, g);
    size_t o = 0;
    out[0] = 0;
    for (char *s = tmp; *s;) {
        while (*s == '/')
            s++;
        char *e = s;
        while (*e && *e != '/')
            e++;
        size_t len = (size_t)(e - s);
        if (!len)
            break;
        if (len == 1 && s[0] == '.') {
        } else if (len == 2 && s[0] == '.' && s[1] == '.') {
            while (o > 0 && out[o - 1] != '/')
                o--;
            if (o > 0)
                o--;
        } else if (o + len + 2 < n) {
            out[o++] = '/';
            memcpy(out + o, s, len);
            o += len;
        }
        out[o] = 0;
        s = e;
    }
    if (!o)
        snprintf(out, n, "/");
}

u32 h_chdir(u32 p)
{
    char g[1024], host[1024];
    guest_abs(GP(p), g, sizeof g);
    DWORD a = GetFileAttributesA(rt_host_path(g, host, sizeof host));
    if (a == INVALID_FILE_ATTRIBUTES || !(a & FILE_ATTRIBUTE_DIRECTORY)) {
        rt_log("[ns] chdir %s: no such directory\n", g);
        rt_thread()->errno_cell = 2;
        return (u32)-1;
    }
    snprintf(guest_cwd, sizeof guest_cwd, "%s", g);
    return 0;
}

const char *rt_host_path(const char *g0, char *buf, size_t n)
{
    char ga[1024];
    guest_abs(g0, ga, sizeof ga);
    const char *g = ga;
    int bundled = prefix_of(g, rt_guest_bundle);
    if (bundled)
        snprintf(buf, n, "%s%s", host_bundle, g + strlen(rt_guest_bundle));
    else if (prefix_of(g, rt_guest_home)) {
        const char *rest = g + strlen(rt_guest_home);
        size_t i = 0, count = sizeof home_map / sizeof *home_map;
        while (i < count && !prefix_of(rest, home_map[i].guest))
            i++;
        if (i < count)
            snprintf(buf, n, "%s%s%s", home_map[i].cache ? host_cache : host_save, home_map[i].host,
                     rest + strlen(home_map[i].guest));
        else
            snprintf(buf, n, "%s%s", host_home, rest);
    } else
        snprintf(buf, n, "%s", g);
    for (char *s = buf; *s; s++)
        if (*s == '/')
            *s = RT_SEPC;
    if (bundled)
        game_bundle_redirect(buf, n);
    return buf;
}

static char **bundle_names;
static u32 bundle_mask;
static volatile LONG bundle_off;
static INIT_ONCE bundle_once = INIT_ONCE_STATIC_INIT;

static u32 name_hash(const char *s)
{
    u32 h = 2166136261u;
    for (; *s; s++)
        h = (h ^ (u8)*s) * 16777619u;
    return h;
}

static void bundle_insert(char *name)
{
    u32 i = name_hash(name) & bundle_mask;
    while (bundle_names[i])
        i = (i + 1) & bundle_mask;
    bundle_names[i] = name;
}

static int bundle_walk(char *rel, size_t len, char ***list, u32 *n, u32 *cap)
{
    char pat[MAX_PATH * 2];
    if (snprintf(pat, sizeof pat, "%s%s" RT_SEP "*", host_bundle, rel) >= (int)sizeof pat)
        return 0;
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileExA(pat, FindExInfoBasic, &fd, FindExSearchNameMatch, NULL, FIND_FIRST_EX_LARGE_FETCH);
    if (h == INVALID_HANDLE_VALUE)
        return 1;
    int ok = 1;
    do {
        if (!strcmp(fd.cFileName, ".") || !strcmp(fd.cFileName, ".."))
            continue;
        size_t k = strlen(fd.cFileName);
        if (len + 1 + k >= MAX_PATH) {
            ok = 0;
            break;
        }
        rel[len] = RT_SEPC;
        for (size_t i = 0; i <= k; i++)
            rel[len + 1 + i] = (char)tolower((u8)fd.cFileName[i]);
        if (*n == *cap) {
            u32 c2 = *cap ? *cap * 2 : 8192;
            char **l2 = realloc(*list, c2 * sizeof *l2);
            if (!l2) {
                ok = 0;
                break;
            }
            *list = l2, *cap = c2;
        }
        if (!((*list)[(*n)++] = _strdup(rel))) {
            ok = 0;
            break;
        }
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
            ok = bundle_walk(rel, len + 1 + k, list, n, cap);
    } while (ok && FindNextFileA(h, &fd));
    FindClose(h);
    rel[len] = 0;
    return ok;
}

static BOOL CALLBACK bundle_build(INIT_ONCE *o, void *p, void **ctx)
{
    (void)o, (void)p, (void)ctx;
    char rel[MAX_PATH] = "";
    char **list = NULL;
    u32 n = 0, cap = 0;
    if (!bundle_walk(rel, 0, &list, &n, &cap)) {
        rt_log("[ns] bundle listing failed after %u names: every lookup goes to the file system\n", n);
        bundle_off = 1;
        for (u32 i = 0; i < n; i++)
            free(list[i]);
        free(list);
        return TRUE;
    }
    u32 size = 1024;
    while (size < n * 2)
        size *= 2;
    bundle_names = calloc(size, sizeof *bundle_names);
    if (!bundle_names)
        rt_fatal("out of memory (bundle listing)");
    bundle_mask = size - 1;
    for (u32 i = 0; i < n; i++)
        bundle_insert(list[i]);
    free(list);
    return TRUE;
}

int rt_bundle_absent(const char *p)
{
    size_t bl = strlen(host_bundle);
    if (bundle_off || strncmp(p, host_bundle, bl) || (p[bl] != RT_SEPC && p[bl]))
        return 0;
    const char *r = p + bl;
    char low[MAX_PATH];
    size_t k = 0;
    for (; r[k]; k++) {
        u8 ch = (u8)r[k];
        if (k + 1 >= sizeof low || ch >= 0x80 || ch == ':' || ch == '*' || ch == '?' || ch == '/' ||
            ((ch == '.' || ch == ' ') && (r[k + 1] == RT_SEPC || !r[k + 1])))
            return 0;
        low[k] = (char)tolower(ch);
    }
    low[k] = 0;
    if (!k)
        return 0;
    InitOnceExecuteOnce(&bundle_once, bundle_build, NULL, NULL);
    if (bundle_off)
        return 0;
    for (u32 i = name_hash(low) & bundle_mask; bundle_names[i]; i = (i + 1) & bundle_mask)
        if (!strcmp(bundle_names[i], low))
            return 0;
    return 1;
}

int rt_bundle_readonly(const char *p)
{
    size_t bl = strlen(host_bundle);
    return !bundle_off && !strncmp(p, host_bundle, bl) && p[bl] == RT_SEPC;
}

void rt_bundle_write(const char *p)
{
    size_t bl = strlen(host_bundle);
    if (bundle_off || strncmp(p, host_bundle, bl) || (p[bl] != RT_SEPC && p[bl]))
        return;
    bundle_off = 1;
    rt_log("[ns] the game writes into the bundle (%s): file lookups go to the file system from now on\n", p);
}

static void mkdir_host(const char *p) { CreateDirectoryA(p, NULL); }

static int dir_exists(const char *p)
{
    DWORD a = GetFileAttributesA(p);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

static void migrate(const char *from, const char *to)
{
    char a[MAX_PATH * 2], b[MAX_PATH * 2];
    snprintf(a, sizeof a, "%s%s", host_home, from);
    snprintf(b, sizeof b, "%s%s", host_home, to);
    if (!dir_exists(a) || GetFileAttributesA(b) != INVALID_FILE_ATTRIBUTES)
        return;
    if (MoveFileExA(a, b, 0))
        rt_log("[ns] moved %s to %s\n", from + 1, to + 1);
    else
        rt_log("[ns] moving %s to %s failed (error %lu)\n", from + 1, to + 1, GetLastError());
}

void rt_paths_init(const char *bundle, const char *exe_dir)
{
    snprintf(host_bundle, sizeof host_bundle, "%s", bundle);
    snprintf(host_home, sizeof host_home, "%s", exe_dir);
    migrate(RT_SEP "Documents", RT_SEP "savegame");
    snprintf(host_save, sizeof host_save, "%s" RT_SEP "savegame", host_home);
    char old[MAX_PATH * 2];
    snprintf(old, sizeof old, "%s" RT_SEP "Documents", host_home);
    if (!dir_exists(host_save) && dir_exists(old)) {
        snprintf(host_save, sizeof host_save, "%s", old);
        rt_log("[ns] saves stay in Documents\n");
    }
    mkdir_host(host_save);
    char p[MAX_PATH * 2];
    snprintf(p, sizeof p, "%s" RT_SEP "Library" RT_SEP "Preferences", host_home);
    RemoveDirectoryA(p);
    snprintf(p, sizeof p, "%s" RT_SEP "Preferences", host_save + strlen(host_home));
    migrate(RT_SEP "Library" RT_SEP "Preferences", p);
    migrate(RT_SEP "tmp", RT_SEP "cache");
    snprintf(host_cache, sizeof host_cache, "%s" RT_SEP "cache", host_home);
    mkdir_host(host_cache);
    migrate(RT_SEP "Library", RT_SEP "cache" RT_SEP "Library");
    snprintf(p, sizeof p, "%s" RT_SEP "Library", host_cache);
    mkdir_host(p);
    snprintf(p, sizeof p, "%s" RT_SEP "Library" RT_SEP "Caches", host_cache);
    mkdir_host(p);
    ns_main_thread_id = GetCurrentThreadId();
    rt_log("[ns] guest home %s = exe folder; saves in %s, caches in cache\n", rt_guest_home,
           host_save + strlen(host_home) + 1);
}

const char *rt_cache_dir(void) { return host_cache; }
const char *rt_home_dir(void) { return host_home; }
const char *rt_save_dir(void) { return host_save; }

u8 *rt_read_file(const char *g, u32 *len)
{
    char p[MAX_PATH * 2];
    FILE *f = fopen(rt_host_path(g, p, sizeof p), "rb");
    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    u8 *d = malloc((size_t)(n > 0 ? n : 0) + 2);
    if (!d || (n > 0 && fread(d, 1, (size_t)n, f) != (size_t)n)) {
        fclose(f);
        free(d);
        return NULL;
    }
    fclose(f);
    d[n > 0 ? n : 0] = 0;
    d[(n > 0 ? n : 0) + 1] = 0;
    if (len)
        *len = (u32)(n > 0 ? n : 0);
    return d;
}

int rt_write_file(const char *g, const void *data, u32 n)
{
    char p[MAX_PATH * 2];
    rt_write_begin();
    FILE *f = fopen(rt_host_path(g, p, sizeof p), "wb");
    if (!f) {
        rt_write_end();
        rt_log("[ns] cannot write %s (%s)\n", g, p);
        return 0;
    }
    int ok = fwrite(data, 1, n, f) == n;
    ok &= !fclose(f);
    rt_write_end();
    return ok;
}

static DWORD attrs(const char *g)
{
    char p[MAX_PATH * 2];
    return GetFileAttributesA(rt_host_path(g, p, sizeof p));
}

u32 h_NSSearchPathForDirectoriesInDomains(u32 dir, u32 mask, u32 expand)
{
    (void)mask;
    const char *sub;
    switch (dir) {
    case 9: sub = "/Documents"; break;
    case 13: sub = "/Library/Caches"; break;
    case 14: sub = "/Library/Application Support"; break;
    case 1: sub = "/Applications"; break;
    default: sub = "/Library"; break;
    }
    id s = expand ? ns_stringf("%s%s", rt_guest_home, sub) : ns_stringf("~%s", sub);
    return objc_autorelease(ns_array_new(&s, 1));
}
u32 h_NSHomeDirectory(void) { return ns_string(rt_guest_home); }
u32 h_NSTemporaryDirectory(void) { return ns_stringf("%s/tmp/", rt_guest_home); }

static void alloc16(CPU *c) { ret_i(c, ns_alloc(SELF, 16)); }
static void alloc32(CPU *c) { ret_i(c, ns_alloc(SELF, 32)); }
static void alloc64(CPU *c) { ret_i(c, ns_alloc(SELF, 64)); }

id ns_singleton(id *slot, const char *cls, u32 bytes)
{
    if (!*slot) {
        *slot = ns_alloc(ns_class(cls), bytes);
        objc_retain(*slot);
    }
    return *slot;
}

typedef struct { u32 isa; u32 path, info, strings; } Bundle;
#define BU(o) ((Bundle *)GP(o))
static id main_bundle;

static id bundle_info(void)
{
    Bundle *b = BU(main_bundle);
    if (!b->info) {
        char p[1024];
        snprintf(p, sizeof p, "%s/Info.plist", rt_guest_bundle);
        b->info = plist_read_file(p);
        if (!b->info)
            b->info = ns_dict_new();
    }
    return b->info;
}

static void bu_main(CPU *c)
{
    if (!main_bundle) {
        main_bundle = ns_alloc(ns_class("NSBundle"), sizeof(Bundle));
        objc_retain(main_bundle);
        BU(main_bundle)->path = objc_retain(ns_string(rt_guest_bundle));
    }
    ret_i(c, main_bundle);
}
static void bu_path(CPU *c) { ret_i(c, BU(SELF)->path); }
static void bu_exe(CPU *c) { ret_i(c, ns_stringf("%s/%s", rt_guest_bundle, RT_GAME_NAME)); }
static void bu_info(CPU *c) { ret_i(c, bundle_info()); }
static void bu_infoKey(CPU *c) { ret_i(c, ns_dict_get(bundle_info(), ARG(0))); }
static void bu_identifier(CPU *c) { ret_i(c, ns_dict_get(bundle_info(), ns_string("CFBundleIdentifier"))); }

static int exists(const char *g) { return attrs(g) != INVALID_FILE_ATTRIBUTES; }

static id find_resource(id name, id type, id dir)
{
    const char *n = ns_utf8(name), *t = type ? ns_utf8(type) : "", *d = dir ? ns_utf8(dir) : "";
    if (!*n && !*t)
        return 0;
    static const char *const loc[] = {"", "en.lproj/", "English.lproj/", NULL};
    for (int i = 0; loc[i]; i++) {
        char p[1024];
        snprintf(p, sizeof p, "%s/%s%s%s%s%s%s", rt_guest_bundle, d, *d ? "/" : "", loc[i], n, *t ? "." : "", t);
        if (exists(p))
            return ns_string(p);
    }
    return 0;
}
static void bu_pathForResource(CPU *c)
{
    int in_dir = c->r[1] == sel_get("pathForResource:ofType:inDirectory:");
    id r = find_resource(ARG(0), ARG(1), in_dir ? ARG(2) : 0);
    if (!r && rt_trace)
        rt_log("[ns] pathForResource %s.%s: not in the bundle\n", ns_utf8(ARG(0)), ARG(1) ? ns_utf8(ARG(1)) : "");
    ret_i(c, r);
}
static void bu_URLForResource(CPU *c)
{
    id p = find_resource(ARG(0), ARG(1), 0);
    ret_i(c, p ? msg1(ns_class("NSURL"), "fileURLWithPath:", p) : 0);
}

static void parse_strings(id dict, const char *s)
{
    const char *p = s;
    char key[1024], val[4096];
    for (;;) {
        while (*p && *p != '"') {
            if (p[0] == '/' && p[1] == '*') {
                const char *e = strstr(p + 2, "*/");
                p = e ? e + 2 : p + strlen(p);
            } else if (p[0] == '/' && p[1] == '/') {
                while (*p && *p != '\n')
                    p++;
            } else {
                p++;
            }
        }
        if (!*p)
            break;
        for (int part = 0; part < 2; part++) {
            char *o = part ? val : key;
            size_t cap = part ? sizeof val : sizeof key, k = 0;
            if (*p != '"')
                return;
            p++;
            while (*p && *p != '"') {
                char ch = *p++;
                if (ch == '\\' && *p) {
                    ch = *p++;
                    ch = ch == 'n' ? '\n' : ch == 't' ? '\t' : ch == 'r' ? '\r' : ch;
                }
                if (k + 1 < cap)
                    o[k++] = ch;
            }
            o[k] = 0;
            if (*p)
                p++;
            if (!part) {
                while (*p && *p != '=' && *p != ';')
                    p++;
                if (*p != '=')
                    break;
                p++;
                while (*p && *p != '"')
                    p++;
            }
        }
        id k = ns_string(key), v = ns_string(val);
        ns_dict_set(dict, k, v);
        while (*p && *p != ';')
            p++;
    }
}
static id strings_table(id table)
{
    Bundle *b = BU(main_bundle);
    if (!b->strings)
        b->strings = ns_dict_new();
    id name = table ? table : ns_string("Localizable");
    id t = ns_dict_get(b->strings, name);
    if (t)
        return t;
    id d = 0;
    id path = find_resource(name, ns_string("strings"), 0);
    if (path) {
        u32 n;
        u8 *p = rt_read_file(ns_utf8(path), &n);
        if (p) {
            d = plist_parse(p, n);
            if (d && !ns_is_dict(d)) {
                objc_release(d);
                d = 0;
            }
            if (!d) {
                d = ns_dict_new();
                id text = msg2(msg0(ns_class("NSString"), "alloc"), "initWithData:encoding:",
                               objc_autorelease(ns_data_new(p, n)), (p[0] == 0xFF || p[0] == 0xFE) ? 10 : 4);
                parse_strings(d, ns_utf8(text));
                objc_release(text);
            }
            free(p);
        }
    }
    if (!d)
        d = ns_dict_new();
    ns_dict_set(b->strings, name, d);
    objc_release(d);
    return d;
}
static void bu_localized(CPU *c)
{
    id v = ns_dict_get(strings_table(ARG(2)), ARG(0));
    if (!v)
        v = ARG(1) && ns_utf8_len(ARG(1)) ? ARG(1) : ARG(0);
    ret_i(c, v);
}
static void bu_preferredLocalizations(CPU *c)
{
    id s = ns_string("en");
    ret_i(c, objc_autorelease(ns_array_new(&s, 1)));
}

static id file_manager;
static void fm_default(CPU *c) { ret_i(c, ns_singleton(&file_manager, "NSFileManager", 8)); }

static void fm_exists(CPU *c)
{
    DWORD a = attrs(ns_utf8(ARG(0)));
    if (c->r[1] == sel_get("fileExistsAtPath:isDirectory:") && ARG(1))
        *(u8 *)GP(ARG(1)) = a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
    ret_i(c, a != INVALID_FILE_ATTRIBUTES);
}
static int mkdirs(const char *g, int parents)
{
    char p[MAX_PATH * 2];
    rt_host_path(g, p, sizeof p);
    if (!parents)
        return CreateDirectoryA(p, NULL) || GetLastError() == ERROR_ALREADY_EXISTS;
    for (char *s = p + 3; *s; s++)
        if (*s == RT_SEPC) {
            *s = 0;
            CreateDirectoryA(p, NULL);
            *s = RT_SEPC;
        }
    CreateDirectoryA(p, NULL);
    DWORD a = GetFileAttributesA(p);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}
static void fm_createDir(CPU *c)
{
    int full = c->r[1] == sel_get("createDirectoryAtPath:withIntermediateDirectories:attributes:error:");
    int ok = mkdirs(ns_utf8(ARG(0)), full && (u8)ARG(1));
    if (!ok && full && ARG(3))
        wr32(ARG(3), 0);
    ret_i(c, ok);
}
static int remove_tree(const char *hp)
{
    DWORD a = GetFileAttributesA(hp);
    if (a == INVALID_FILE_ATTRIBUTES)
        return 0;
    if (!(a & FILE_ATTRIBUTE_DIRECTORY))
        return DeleteFileA(hp) != 0;
    char pat[MAX_PATH * 2];
    snprintf(pat, sizeof pat, "%s" RT_SEP "*", hp);
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!strcmp(fd.cFileName, ".") || !strcmp(fd.cFileName, ".."))
                continue;
            char sub[MAX_PATH * 2];
            snprintf(sub, sizeof sub, "%s" RT_SEP "%s", hp, fd.cFileName);
            remove_tree(sub);
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    return RemoveDirectoryA(hp) != 0;
}
static void fm_remove(CPU *c)
{
    char p[MAX_PATH * 2];
    int ok = remove_tree(rt_host_path(ns_utf8(ARG(0)), p, sizeof p));
    if (!ok && ARG(1) && c->r[1] == sel_get("removeItemAtPath:error:"))
        wr32(ARG(1), 0);
    ret_i(c, ok);
}
static void fm_contents(CPU *c)
{
    char p[MAX_PATH * 2], pat[MAX_PATH * 2 + 4];
    rt_host_path(ns_utf8(ARG(0)), p, sizeof p);
    snprintf(pat, sizeof pat, "%s" RT_SEP "*", p);
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) {
        if (c->r[1] == sel_get("contentsOfDirectoryAtPath:error:") && ARG(1))
            wr32(ARG(1), 0);
        ret_i(c, 0);
        return;
    }
    id a = ns_array_new(NULL, 0);
    do {
        if (strcmp(fd.cFileName, ".") && strcmp(fd.cFileName, ".."))
            ns_array_add(a, ns_string(fd.cFileName));
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    ret_i(c, objc_autorelease(a));
}
static double filetime_ref(FILETIME ft)
{
    u64 v = (u64)ft.dwHighDateTime << 32 | ft.dwLowDateTime;
    return (double)v / 1e7 - 11644473600.0 - SINCE_1970;
}
static void fm_attributes(CPU *c)
{
    char p[MAX_PATH * 2];
    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (!GetFileAttributesExA(rt_host_path(ns_utf8(ARG(0)), p, sizeof p), GetFileExInfoStandard, &fa)) {
        if (c->r[1] == sel_get("attributesOfItemAtPath:error:") && ARG(1))
            wr32(ARG(1), 0);
        ret_i(c, 0);
        return;
    }
    id d = ns_dict_new();
    u64 size = (u64)fa.nFileSizeHigh << 32 | fa.nFileSizeLow;
    ns_dict_set(d, ns_string("NSFileSize"), ns_num_ll((int64_t)size));
    ns_dict_set(d, ns_string("NSFileModificationDate"), ns_date(filetime_ref(fa.ftLastWriteTime)));
    ns_dict_set(d, ns_string("NSFileCreationDate"), ns_date(filetime_ref(fa.ftCreationTime)));
    ns_dict_set(d, ns_string("NSFileType"),
                ns_string(fa.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ? "NSFileTypeDirectory" : "NSFileTypeRegular"));
    ret_i(c, objc_autorelease(d));
}
static void fm_fsAttributes(CPU *c)
{
    ULARGE_INTEGER freeb, total, totalfree;
    char p[MAX_PATH * 2];
    rt_host_path(rt_guest_home, p, sizeof p);
    if (!GetDiskFreeSpaceExA(p, &freeb, &total, &totalfree))
        freeb.QuadPart = total.QuadPart = 8ull << 30;
    id d = ns_dict_new();
    ns_dict_set(d, ns_string("NSFileSystemSize"), ns_num_ll((int64_t)total.QuadPart));
    ns_dict_set(d, ns_string("NSFileSystemFreeSize"), ns_num_ll((int64_t)freeb.QuadPart));
    ret_i(c, objc_autorelease(d));
}
static void fm_copy(CPU *c)
{
    char a[MAX_PATH * 2], b[MAX_PATH * 2];
    int ok = CopyFileA(rt_host_path(ns_utf8(ARG(0)), a, sizeof a), rt_host_path(ns_utf8(ARG(1)), b, sizeof b), TRUE);
    if (!ok && ARG(2))
        wr32(ARG(2), 0);
    ret_i(c, ok != 0);
}
static void fm_move(CPU *c)
{
    char a[MAX_PATH * 2], b[MAX_PATH * 2];
    int ok = MoveFileA(rt_host_path(ns_utf8(ARG(0)), a, sizeof a), rt_host_path(ns_utf8(ARG(1)), b, sizeof b));
    if (!ok && ARG(2))
        wr32(ARG(2), 0);
    ret_i(c, ok != 0);
}
static void fm_createFile(CPU *c)
{
    u32 n = 0;
    const u8 *p = ARG(1) ? ns_data_bytes(ARG(1), &n) : (const u8 *)"";
    ret_i(c, rt_write_file(ns_utf8(ARG(0)), p, n));
}
static void fm_contentsAt(CPU *c)
{
    u32 n;
    u8 *p = rt_read_file(ns_utf8(ARG(0)), &n);
    if (!p) {
        ret_i(c, 0);
        return;
    }
    id d = ns_data_new(p, n);
    free(p);
    ret_i(c, objc_autorelease(d));
}
static void fm_chdir(CPU *c)
{
    ret_i(c, h_chdir(GA(ns_utf8(ARG(0)))) == 0);
}
static void fm_cwd(CPU *c) { ret_i(c, ns_string(guest_cwd)); }
static void fm_isReadable(CPU *c) { ret_i(c, exists(ns_utf8(ARG(0)))); }
static void fm_displayName(CPU *c) { ret_i(c, msg0(ARG(0), "lastPathComponent")); }

typedef struct { u32 isa; u32 values, registered, dirty; } Defaults;
#define DF(o) ((Defaults *)GP(o))
static id defaults_obj;
static char defaults_path[1024];

void ns_defaults_save(void)
{
    if (defaults_obj && DF(defaults_obj)->dirty) {
        char p[MAX_PATH * 2];
        snprintf(p, sizeof p, "%s" RT_SEP "Preferences", host_save);
        mkdir_host(p);
        plist_write_file(defaults_path, DF(defaults_obj)->values);
        DF(defaults_obj)->dirty = 0;
    }
}
static id defaults(void)
{
    if (!defaults_obj) {
        defaults_obj = ns_alloc(ns_class("NSUserDefaults"), sizeof(Defaults));
        objc_retain(defaults_obj);
        if (!main_bundle) {
            CPU tmp = {0};
            bu_main(&tmp);
        }
        id bid = ns_dict_get(bundle_info(), ns_string("CFBundleIdentifier"));
        snprintf(defaults_path, sizeof defaults_path, "%s/Library/Preferences/%s.plist", rt_guest_home,
                 bid ? ns_utf8(bid) : "game");
        id v = plist_read_file(defaults_path);
        if (v && !ns_is_dict(v)) {
            objc_release(v);
            v = 0;
        }
        DF(defaults_obj)->values = v ? v : ns_dict_new();
        DF(defaults_obj)->registered = ns_dict_new();
        const char *lang = getenv("RT_LANG") ? getenv("RT_LANG") : "en";
        id l = ns_string(lang);
        id langs = ns_array_new(&l, 1);
        ns_dict_set(DF(defaults_obj)->registered, ns_string("AppleLanguages"), langs);
        objc_release(langs);
        ns_dict_set(DF(defaults_obj)->registered, ns_string("AppleLocale"), ns_string("en_US"));
        atexit(ns_defaults_save);
    }
    return defaults_obj;
}
static id df_get(id key)
{
    id v = ns_dict_get(DF(defaults())->values, key);
    return v ? v : ns_dict_get(DF(defaults())->registered, key);
}
static void df_set(id key, id v)
{
    if (v)
        ns_dict_set(DF(defaults())->values, key, v);
    else
        msg1(DF(defaults())->values, "removeObjectForKey:", key);
    DF(defaults())->dirty = 1;
}
static void ud_standard(CPU *c) { ret_i(c, defaults()); }
static void ud_objectForKey(CPU *c) { ret_i(c, df_get(ARG(0))); }
static void ud_typed(CPU *c)
{
    id v = df_get(ARG(0));
    const char *s = sel_name(c->r[1]);
    int ok = !v || (s[0] == 's' ? ns_is_string(v) : s[0] == 'a' ? ns_is_array(v) : s[0] == 'd' && s[1] == 'i' ? ns_is_dict(v) : ns_is_data(v));
    if (v && s[0] == 's' && ns_is_number(v)) {
        ret_i(c, msg0(v, "stringValue"));
        return;
    }
    ret_i(c, ok ? v : 0);
}
static void ud_int(CPU *c)
{
    id v = df_get(ARG(0));
    ret_i(c, v ? (ns_is_number(v) ? (u32)ns_num_int(v) : msg0(v, "intValue")) : 0);
}
static void ud_bool(CPU *c)
{
    id v = df_get(ARG(0));
    ret_i(c, v ? (ns_is_number(v) ? ns_num_int(v) != 0 : msg0(v, "boolValue") & 0xFF) : 0);
}
static double df_double(id key)
{
    id v = df_get(key);
    if (!v)
        return 0;
    if (ns_is_number(v))
        return ns_num_double(v);
    return strtod(ns_utf8(v), NULL);
}
static void ud_float(CPU *c) { ret_f(c, (float)df_double(ARG(0))); }
static void ud_double(CPU *c) { ret_d(c, df_double(ARG(0))); }
static void ud_setObject(CPU *c) { df_set(ARG(1), ARG(0)); }
static void ud_setInt(CPU *c) { df_set(ARG(1), ns_num_ll((int32_t)ARG(0))); }
static void ud_setBool(CPU *c) { df_set(ARG(1), ns_num_bool((u8)ARG(0))); }
static void ud_setFloat(CPU *c) { df_set(ARG(1), ns_num_d(ARGF(0))); }
static void ud_setDouble(CPU *c) { df_set(arg_word(c, 4), ns_num_d(ARGD(0))); }
static void ud_remove(CPU *c) { df_set(ARG(0), 0); }
static void ud_register(CPU *c) { msg1(DF(defaults())->registered, "addEntriesFromDictionary:", ARG(0)); }
static void ud_sync(CPU *c)
{
    defaults();
    ns_defaults_save();
    ret_i(c, 1);
}
static void ud_dictRep(CPU *c)
{
    id d = ns_dict_new();
    msg1(d, "addEntriesFromDictionary:", DF(defaults())->registered);
    msg1(d, "addEntriesFromDictionary:", DF(defaults())->values);
    ret_i(c, objc_autorelease(d));
}

static id process_info;
static void pi_info(CPU *c) { ret_i(c, ns_singleton(&process_info, "NSProcessInfo", 8)); }
static void pi_name(CPU *c) { ret_i(c, ns_string(RT_GAME_NAME)); }
static void pi_guid(CPU *c)
{
    static u64 s;
    LARGE_INTEGER q;
    QueryPerformanceCounter(&q);
    u8 b[16];
    for (int i = 0; i < 16; i++) {
        s += (u64)q.QuadPart + 0x9E3779B97F4A7C15ull;
        u64 z = s;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        b[i] = (u8)(z ^ (z >> 31));
    }
    b[6] = (u8)((b[6] & 0x0F) | 0x40);
    b[8] = (u8)((b[8] & 0x3F) | 0x80);
    ret_i(c, ns_stringf("%02X%02X%02X%02X-%02X%02X-%02X%02X-%02X%02X-%02X%02X%02X%02X%02X%02X", b[0], b[1], b[2],
                        b[3], b[4], b[5], b[6], b[7], b[8], b[9], b[10], b[11], b[12], b[13], b[14], b[15]));
}
static void pi_arguments(CPU *c)
{
    id s = ns_stringf("%s/%s", rt_guest_bundle, RT_GAME_NAME);
    ret_i(c, objc_autorelease(ns_array_new(&s, 1)));
}
static void pi_environment(CPU *c) { ret_i(c, objc_autorelease(ns_dict_new())); }
static void pi_uptime(CPU *c) { ret_d(c, (double)GetTickCount64() / 1000.0); }
static void pi_pid(CPU *c) { ret_i(c, GetCurrentProcessId()); }
static void pi_memory(CPU *c) { ret_l(c, 512ull << 20); }
static void pi_cpus(CPU *c) { ret_i(c, 2); }
static void pi_osString(CPU *c) { ret_i(c, ns_string("Version 4.3.3 (Build 8J2)")); }

typedef struct { u32 isa; u32 name, object, info; } Note;
#define NT(o) ((Note *)GP(o))
typedef struct Observer { u32 obs, sel, name, object; struct Observer *next; } Observer;
static Observer *observers;
static CRITICAL_SECTION note_lock;
static id note_center;
static u32 cls_note;

static id note_make(id name, id obj, id info)
{
    id n = ns_alloc(cls_note, sizeof(Note));
    NT(n)->name = objc_retain(name);
    NT(n)->object = objc_retain(obj);
    NT(n)->info = objc_retain(info);
    return objc_autorelease(n);
}
static void nt_with(CPU *c)
{
    int info = c->r[1] == sel_get("notificationWithName:object:userInfo:");
    ret_i(c, note_make(ARG(0), ARG(1), info ? ARG(2) : 0));
}
static void nt_init(CPU *c)
{
    NT(SELF)->name = objc_retain(ARG(0));
    NT(SELF)->object = objc_retain(ARG(1));
    NT(SELF)->info = objc_retain(ARG(2));
}
static void nt_name(CPU *c) { ret_i(c, NT(SELF)->name); }
static void nt_object(CPU *c) { ret_i(c, NT(SELF)->object); }
static void nt_info(CPU *c) { ret_i(c, NT(SELF)->info); }
static void nt_dealloc(CPU *c)
{
    objc_release(NT(SELF)->name);
    objc_release(NT(SELF)->object);
    objc_release(NT(SELF)->info);
    objc_free_instance(SELF);
}

static void nc_default(CPU *c) { ret_i(c, ns_singleton(&note_center, "NSNotificationCenter", 8)); }
static void nc_add(CPU *c)
{
    Observer *o = calloc(1, sizeof *o);
    o->obs = ARG(0);
    o->sel = ARG(1);
    o->name = ARG(2) ? msg1(ARG(2), "copyWithZone:", 0) : 0;
    o->object = ARG(3);
    EnterCriticalSection(&note_lock);
    Observer **pp = &observers;
    while (*pp)
        pp = &(*pp)->next;
    *pp = o;
    LeaveCriticalSection(&note_lock);
}
static void nc_remove(CPU *c)
{
    int all = c->r[1] == sel_get("removeObserver:");
    id obs = ARG(0), name = all ? 0 : ARG(1), obj = all ? 0 : ARG(2);
    EnterCriticalSection(&note_lock);
    for (Observer **pp = &observers; *pp;) {
        Observer *o = *pp;
        if (o->obs == obs && (!name || (o->name && ns_equal(o->name, name))) && (!obj || o->object == obj)) {
            *pp = o->next;
            objc_release(o->name);
            free(o);
        } else {
            pp = &o->next;
        }
    }
    LeaveCriticalSection(&note_lock);
}
static void post(id note)
{
    id name = NT(note)->name, obj = NT(note)->object;
    u32 n = 0, cap = 16, *list = rt_grow(NULL, cap, 8, "notification");
    EnterCriticalSection(&note_lock);
    for (Observer *o = observers; o; o = o->next)
        if ((!o->name || ns_equal(o->name, name)) && (!o->object || o->object == obj)) {
            if (n == cap)
                list = rt_grow(list, cap *= 2, 8, "notification");
            list[2 * n] = o->obs;
            list[2 * n + 1] = o->sel;
            n++;
        }
    LeaveCriticalSection(&note_lock);
    if (rt_trace)
        rt_log("[ns] notification %s -> %u observers\n", ns_utf8(name), n);
    for (u32 i = 0; i < n; i++)
        msg1(list[2 * i], sel_name(list[2 * i + 1]), note);
    free(list);
}
static void nc_postName(CPU *c)
{
    int info = c->r[1] == sel_get("postNotificationName:object:userInfo:");
    post(note_make(ARG(0), ARG(1), info ? ARG(2) : 0));
}
static void nc_post(CPU *c) { post(ARG(0)); }
void ns_post_notification(const char *name, id object)
{
    post(note_make(ns_string(name), object, 0));
}

void h_objc_exception_throw(CPU *c, u32 exc);

typedef struct { u32 isa; u32 name, reason, info; } Exc;
#define EX(o) ((Exc *)GP(o))

static id exc_make(u32 cls, id name, id reason, id info)
{
    id e = ns_alloc(cls, sizeof(Exc));
    EX(e)->name = objc_retain(name);
    EX(e)->reason = objc_retain(reason);
    EX(e)->info = objc_retain(info);
    return e;
}
static void ex_with(CPU *c) { ret_i(c, objc_autorelease(exc_make(SELF, ARG(0), ARG(1), ARG(2)))); }
static void ex_init(CPU *c)
{
    EX(SELF)->name = objc_retain(ARG(0));
    EX(SELF)->reason = objc_retain(ARG(1));
    EX(SELF)->info = objc_retain(ARG(2));
}
static void ex_raiseFormat(CPU *c)
{
    u32 w[VA_WORDS];
    Buf b = {0};
    ns_format(&b, ns_utf8(ARG(1)), va_words(c, 4, w));
    id e = objc_autorelease(exc_make(SELF, ARG(0), ns_string(b.p ? b.p : ""), 0));
    buf_free(&b);
    rt_log("[ns] +[NSException raise:%s format:] %s\n", ns_utf8(ARG(0)), ns_utf8(EX(e)->reason));
    h_objc_exception_throw(c, e);
}
static void ex_raise(CPU *c)
{
    rt_log("[ns] -[NSException raise] %s: %s\n", ns_utf8(EX(SELF)->name), ns_utf8(EX(SELF)->reason));
    h_objc_exception_throw(c, SELF);
}
static void ex_name(CPU *c) { ret_i(c, EX(SELF)->name); }
static void ex_reason(CPU *c) { ret_i(c, EX(SELF)->reason); }
static void ex_info(CPU *c) { ret_i(c, EX(SELF)->info); }
static void ex_stack(CPU *c) { ret_i(c, objc_autorelease(ns_array_new(NULL, 0))); }
static void ex_description(CPU *c) { ret_i(c, EX(SELF)->reason ? EX(SELF)->reason : EX(SELF)->name); }
static void ex_dealloc(CPU *c)
{
    objc_release(EX(SELF)->name);
    objc_release(EX(SELF)->reason);
    objc_release(EX(SELF)->info);
    objc_free_instance(SELF);
}

static void er_with(CPU *c)
{
    id e = ns_alloc(SELF, 16);
    W(e, 1) = objc_retain(ARG(0));
    W(e, 2) = ARG(1);
    W(e, 3) = objc_retain(ARG(2));
    ret_i(c, objc_autorelease(e));
}
static void er_init(CPU *c)
{
    set_copy(SELF, 1, ARG(0));
    W(SELF, 2) = ARG(1);
    set_obj(SELF, 3, ARG(2));
}
static void er_domain(CPU *c) { ret_i(c, W(SELF, 1)); }
static void er_code(CPU *c) { ret_i(c, W(SELF, 2)); }
static void er_info(CPU *c) { ret_i(c, W(SELF, 3)); }
static void er_localized(CPU *c)
{
    id d = W(SELF, 3) ? ns_dict_get(W(SELF, 3), ns_string("NSLocalizedDescription")) : 0;
    ret_i(c, d ? d : ns_stringf("The operation couldn't be completed. (%s error %d.)", ns_utf8(W(SELF, 1)), (int)W(SELF, 2)));
}
static void er_reason(CPU *c)
{
    ret_i(c, W(SELF, 3) ? ns_dict_get(W(SELF, 3), ns_string("NSLocalizedFailureReason")) : 0);
}
static void er_dealloc(CPU *c)
{
    objc_release(W(SELF, 1));
    objc_release(W(SELF, 3));
    objc_free_instance(SELF);
}
id ns_error(const char *domain, int code)
{
    id e = ns_alloc(ns_class("NSError"), 16);
    W(e, 1) = objc_retain(ns_string(domain));
    W(e, 2) = (u32)code;
    return objc_autorelease(e);
}

typedef struct { u32 isa; u32 str, file; } Url;
#define UR(o) ((Url *)GP(o))
static u32 cls_url;

static id url_make(u32 cls, id s, int file)
{
    id u = ns_alloc(cls ? cls : cls_url, sizeof(Url));
    UR(u)->str = objc_retain(s);
    UR(u)->file = (u32)file;
    return u;
}
static void ur_withString(CPU *c)
{
    if (!ARG(0)) {
        ret_i(c, 0);
        return;
    }
    const char *s = ns_utf8(ARG(0));
    ret_i(c, objc_autorelease(url_make(SELF, ARG(0), !strncmp(s, "file:", 5))));
}
static void ur_fileURL(CPU *c)
{
    id p = ARG(0);
    if (!p) {
        ret_i(c, 0);
        return;
    }
    ret_i(c, objc_autorelease(url_make(SELF, ns_stringf("file://localhost%s", ns_utf8(p)), 1)));
}
static void ur_initWithString(CPU *c)
{
    set_copy(SELF, 1, ARG(0));
    UR(SELF)->file = ARG(0) && !strncmp(ns_utf8(ARG(0)), "file:", 5);
}
static void ur_initFile(CPU *c)
{
    set_obj(SELF, 1, ns_stringf("file://localhost%s", ns_utf8(ARG(0))));
    UR(SELF)->file = 1;
}
static void ur_absolute(CPU *c) { ret_i(c, UR(SELF)->str); }
static void url_parts(id u, const char **scheme_end, const char **host, const char **path)
{
    const char *s = ns_utf8(UR(u)->str), *p = strstr(s, "://");
    *scheme_end = p ? p : s;
    *host = p ? p + 3 : s;
    const char *q = *host;
    while (*q && *q != '/' && *q != '?' && *q != '#')
        q++;
    *path = q;
}
static void ur_scheme(CPU *c)
{
    const char *se, *h, *p, *s = ns_utf8(UR(SELF)->str);
    url_parts(SELF, &se, &h, &p);
    ret_i(c, se > s ? objc_autorelease(ns_string_new(s, (u32)(se - s))) : 0);
}
static void ur_host(CPU *c)
{
    const char *se, *h, *p;
    url_parts(SELF, &se, &h, &p);
    const char *colon = memchr(h, ':', (size_t)(p - h));
    ret_i(c, objc_autorelease(ns_string_new(h, (u32)((colon ? colon : p) - h))));
}
static void ur_path(CPU *c)
{
    const char *se, *h, *p;
    url_parts(SELF, &se, &h, &p);
    const char *e = p;
    while (*e && *e != '?' && *e != '#')
        e++;
    id raw = objc_autorelease(ns_string_new(p, (u32)(e - p)));
    ret_i(c, msg1(raw, "stringByReplacingPercentEscapesUsingEncoding:", 4));
}
static void ur_query(CPU *c)
{
    const char *s = ns_utf8(UR(SELF)->str), *q = strchr(s, '?');
    if (!q) {
        ret_i(c, 0);
        return;
    }
    const char *e = strchr(q, '#');
    ret_i(c, objc_autorelease(ns_string_new(q + 1, (u32)(e ? e - q - 1 : (long)strlen(q + 1)))));
}
static void ur_fragment(CPU *c)
{
    const char *q = strchr(ns_utf8(UR(SELF)->str), '#');
    ret_i(c, q ? ns_string(q + 1) : 0);
}
static void ur_resourceSpecifier(CPU *c)
{
    const char *s = ns_utf8(UR(SELF)->str), *q = strchr(s, ':');
    ret_i(c, ns_string(q ? q + 1 : s));
}
static void ur_port(CPU *c)
{
    const char *se, *h, *p;
    url_parts(SELF, &se, &h, &p);
    const char *colon = memchr(h, ':', (size_t)(p - h));
    ret_i(c, colon ? ns_num_ll(atoi(colon + 1)) : 0);
}
static void ur_isFile(CPU *c) { ret_i(c, UR(SELF)->file); }
static void ur_isEqual(CPU *c)
{
    id o = ARG(0);
    ret_i(c, o && objc_is_kind(o, cls_url) && ns_str_eq(UR(SELF)->str, UR(o)->str));
}
static void ur_hash(CPU *c) { ret_i(c, ns_hash(UR(SELF)->str)); }
static void ur_copy(CPU *c) { ret_i(c, objc_retain(SELF)); }
static void ur_dealloc(CPU *c)
{
    objc_release(UR(SELF)->str);
    objc_free_instance(SELF);
}

static id locale_obj;
static void lc_current(CPU *c) { ret_i(c, ns_singleton(&locale_obj, "NSLocale", 8)); }
static void lc_init(CPU *c) { (void)c; }
static void lc_languages(CPU *c)
{
    id s = ns_string("en");
    ret_i(c, objc_autorelease(ns_array_new(&s, 1)));
}
static void lc_identifier(CPU *c) { ret_i(c, ns_string("en_US")); }
static void lc_objectForKey(CPU *c)
{
    const char *k = ns_utf8(ARG(0));
    if (strstr(k, "CountryCode"))
        ret_i(c, ns_string("US"));
    else if (strstr(k, "LanguageCode"))
        ret_i(c, ns_string("en"));
    else if (strstr(k, "CurrencyCode"))
        ret_i(c, ns_string("USD"));
    else if (strstr(k, "CurrencySymbol"))
        ret_i(c, ns_string("$"));
    else if (strstr(k, "DecimalSeparator"))
        ret_i(c, ns_string("."));
    else if (strstr(k, "Identifier"))
        ret_i(c, ns_string("en_US"));
    else
        ret_i(c, 0);
}
static void lc_displayName(CPU *c) { ret_i(c, ARG(1)); }

typedef struct { u32 isa; s32 secs; u32 name; } Tz;
static id tz_local;
static id tz_make(s32 secs, const char *name)
{
    id t = ns_alloc(ns_class("NSTimeZone"), sizeof(Tz));
    ((Tz *)GP(t))->secs = secs;
    ((Tz *)GP(t))->name = objc_retain(ns_string(name));
    return t;
}
static void tz_localZone(CPU *c)
{
    if (!tz_local) {
        TIME_ZONE_INFORMATION z;
        DWORD r = GetTimeZoneInformation(&z);
        s32 bias = -(s32)(z.Bias + (r == TIME_ZONE_ID_DAYLIGHT ? z.DaylightBias : 0)) * 60;
        tz_local = tz_make(bias, "Local");
        objc_retain(tz_local);
    }
    ret_i(c, tz_local);
}
static void tz_forSeconds(CPU *c) { ret_i(c, objc_autorelease(tz_make((s32)ARG(0), "GMT"))); }
static void tz_withName(CPU *c)
{
    const char *n = ns_utf8(ARG(0));
    ret_i(c, objc_autorelease(tz_make(0, *n ? n : "GMT")));
}
static void tz_secs(CPU *c) { ret_i(c, (u32)((Tz *)GP(SELF))->secs); }
static void tz_name(CPU *c) { ret_i(c, ((Tz *)GP(SELF))->name); }
static void tz_known(CPU *c)
{
    static const char *const names[] = {
        "Africa/Abidjan", "Africa/Accra", "Africa/Addis_Ababa", "Africa/Algiers", "Africa/Asmara", "Africa/Bamako",
        "Africa/Bangui", "Africa/Banjul", "Africa/Bissau", "Africa/Blantyre", "Africa/Brazzaville", "Africa/Bujumbura",
        "Africa/Cairo", "Africa/Casablanca", "Africa/Johannesburg", "Africa/Lagos", "Africa/Nairobi",
        "America/Anchorage", "America/Argentina/Buenos_Aires", "America/Bogota", "America/Caracas",
        "America/Chicago", "America/Denver", "America/Halifax", "America/Lima", "America/Los_Angeles",
        "America/Mexico_City", "America/New_York", "America/Phoenix", "America/Santiago", "America/Sao_Paulo",
        "America/St_Johns", "America/Toronto", "America/Vancouver", "Asia/Bangkok", "Asia/Dhaka", "Asia/Dubai",
        "Asia/Hong_Kong", "Asia/Jakarta", "Asia/Jerusalem", "Asia/Karachi", "Asia/Kathmandu", "Asia/Kolkata",
        "Asia/Kuala_Lumpur", "Asia/Manila", "Asia/Seoul", "Asia/Shanghai", "Asia/Singapore", "Asia/Taipei",
        "Asia/Tehran", "Asia/Tokyo", "Atlantic/Azores", "Atlantic/Reykjavik", "Australia/Adelaide",
        "Australia/Brisbane", "Australia/Melbourne", "Australia/Perth", "Australia/Sydney", "Europe/Amsterdam",
        "Europe/Athens", "Europe/Berlin", "Europe/Brussels", "Europe/Dublin", "Europe/Helsinki", "Europe/Istanbul",
        "Europe/Lisbon", "Europe/London", "Europe/Madrid", "Europe/Moscow", "Europe/Paris", "Europe/Prague",
        "Europe/Rome", "Europe/Stockholm", "Europe/Vienna", "Europe/Warsaw", "Europe/Zurich", "GMT",
        "Pacific/Auckland", "Pacific/Honolulu", NULL};
    id a = ns_array_new(NULL, 0);
    for (int i = 0; names[i]; i++)
        ns_array_add(a, ns_string(names[i]));
    ret_i(c, objc_autorelease(a));
}

typedef struct { u32 isa; u32 format; } DateFmt;
#define FMT(o) ((DateFmt *)GP(o))

static void df_alloc(CPU *c) { ret_i(c, ns_alloc(SELF, sizeof(DateFmt))); }
static void df_setFormat(CPU *c) { set_copy(SELF, 1, ARG(0)); }
static void df_format(CPU *c) { ret_i(c, FMT(SELF)->format); }
static void df_dealloc(CPU *c)
{
    objc_release(FMT(SELF)->format);
    objc_free_instance(SELF);
}

static void df_field(Buf *b, char ch, int n, const struct tm *tm, double frac, long gmt_off, u32 lr)
{
    static const char *const months[] = {"January", "February", "March", "April", "May", "June", "July",
                                         "August", "September", "October", "November", "December"};
    static const char *const days[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday",
                                       "Saturday"};
    int v;
    switch (ch) {
    case 'y':
        if (n == 2)
            buf_printf(b, "%02d", (tm->tm_year + 1900) % 100);
        else
            buf_printf(b, "%0*d", n, tm->tm_year + 1900);
        return;
    case 'M':
    case 'L':
        if (n >= 4)
            buf_puts(b, months[tm->tm_mon]);
        else if (n == 3)
            buf_printf(b, "%.3s", months[tm->tm_mon]);
        else
            buf_printf(b, "%0*d", n, tm->tm_mon + 1);
        return;
    case 'E':
        if (n >= 4)
            buf_puts(b, days[tm->tm_wday]);
        else
            buf_printf(b, "%.3s", days[tm->tm_wday]);
        return;
    case 'a':
        buf_puts(b, tm->tm_hour < 12 ? "AM" : "PM");
        return;
    case 'd': v = tm->tm_mday; break;
    case 'D': v = tm->tm_yday + 1; break;
    case 'H': v = tm->tm_hour; break;
    case 'k': v = tm->tm_hour ? tm->tm_hour : 24; break;
    case 'K': v = tm->tm_hour % 12; break;
    case 'h': v = tm->tm_hour % 12 ? tm->tm_hour % 12 : 12; break;
    case 'm': v = tm->tm_min; break;
    case 's': v = tm->tm_sec; break;
    case 'S': {
        char digits[16];
        snprintf(digits, sizeof digits, "%.*f", n < 9 ? n : 9, frac);
        buf_puts(b, digits + 2);
        return;
    }
    case 'Z': {
        long a = gmt_off < 0 ? -gmt_off : gmt_off;
        buf_printf(b, "%c%02ld%02ld", gmt_off < 0 ? '-' : '+', a / 3600, a / 60 % 60);
        return;
    }
    default: {
        char what[64];
        snprintf(what, sizeof what, "NSDateFormatter pattern letter '%c'", ch);
        rt_unimpl(what, lr);
        return;
    }
    }
    buf_printf(b, "%0*d", n, v);
}

static void df_stringFromDate(CPU *c)
{
    if (!ARG(0) || !FMT(SELF)->format) {
        ret_i(c, ns_string(""));
        return;
    }
    double unix_t = ns_date_value(ARG(0)) + SINCE_1970, whole = floor(unix_t);
    time_t t = (time_t)whole;
    struct tm tm;
    if (localtime_s(&tm, &t)) {
        ret_i(c, ns_string(""));
        return;
    }
    struct tm as_utc = tm;
    long gmt_off = (long)(_mkgmtime(&as_utc) - t);
    const char *f = ns_utf8(FMT(SELF)->format);
    Buf b = {0};
    while (*f) {
        char ch = *f;
        if (ch == '\'') {
            if (f[1] == '\'') {
                buf_put(&b, "'", 1);
                f += 2;
                continue;
            }
            const char *e = strchr(f + 1, '\'');
            u32 n = (u32)(e ? e - f - 1 : (long)strlen(f + 1));
            buf_put(&b, f + 1, n);
            f += n + 1 + (e != NULL);
            continue;
        }
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z')) {
            int n = 0;
            while (f[n] == ch)
                n++;
            df_field(&b, ch, n, &tm, unix_t - whole, gmt_off, c->r[14]);
            f += n;
            continue;
        }
        buf_put(&b, f, 1);
        f++;
    }
    id r = objc_autorelease(ns_string_new(b.p ? b.p : "", b.n));
    buf_free(&b);
    ret_i(c, r);
}

u32 h_NSClassFromString(u32 s) { return s ? objc_getClass_addr(ns_utf8(s)) : 0; }

void ns_init_runloop(void);
void ns_init_net(void);

static void ns_init_misc(void)
{
    ns_init_runloop();
    ns_init_net();
    InitializeCriticalSection(&note_lock);
    cls_note = ns_class("NSNotification");
    cls_url = ns_class("NSURL");

    static const NsMethod bundle[] = {
        {"mainBundle", bu_main, 1}, {"bundlePath", bu_path, 0}, {"resourcePath", bu_path, 0},
        {"executablePath", bu_exe, 0}, {"infoDictionary", bu_info, 0}, {"localizedInfoDictionary", bu_info, 0},
        {"objectForInfoDictionaryKey:", bu_infoKey, 0}, {"bundleIdentifier", bu_identifier, 0},
        {"pathForResource:ofType:", bu_pathForResource, 0}, {"pathForResource:ofType:inDirectory:", bu_pathForResource, 0},
        {"URLForResource:withExtension:", bu_URLForResource, 0},
        {"localizedStringForKey:value:table:", bu_localized, 0},
        {"preferredLocalizations", bu_preferredLocalizations, 0}, {"localizations", bu_preferredLocalizations, 0},
        {"load", ret_yes, 0}, {"isLoaded", ret_yes, 0}, {NULL, NULL, 0}};
    ns_methods("NSBundle", bundle);

    static const NsMethod fm[] = {
        {"defaultManager", fm_default, 1}, {"fileExistsAtPath:", fm_exists, 0},
        {"fileExistsAtPath:isDirectory:", fm_exists, 0},
        {"createDirectoryAtPath:withIntermediateDirectories:attributes:error:", fm_createDir, 0},
        {"createDirectoryAtPath:attributes:", fm_createDir, 0}, {"removeItemAtPath:error:", fm_remove, 0},
        {"removeFileAtPath:handler:", fm_remove, 0}, {"contentsOfDirectoryAtPath:error:", fm_contents, 0},
        {"directoryContentsAtPath:", fm_contents, 0}, {"attributesOfItemAtPath:error:", fm_attributes, 0},
        {"fileAttributesAtPath:traverseLink:", fm_attributes, 0},
        {"attributesOfFileSystemForPath:error:", fm_fsAttributes, 0},
        {"fileSystemAttributesAtPath:", fm_fsAttributes, 0},
        {"copyItemAtPath:toPath:error:", fm_copy, 0}, {"moveItemAtPath:toPath:error:", fm_move, 0},
        {"createFileAtPath:contents:attributes:", fm_createFile, 0}, {"contentsAtPath:", fm_contentsAt, 0},
        {"changeCurrentDirectoryPath:", fm_chdir, 0}, {"currentDirectoryPath", fm_cwd, 0},
        {"isReadableFileAtPath:", fm_isReadable, 0}, {"isWritableFileAtPath:", fm_isReadable, 0},
        {"isDeletableFileAtPath:", fm_isReadable, 0}, {"displayNameAtPath:", fm_displayName, 0},
        {"setAttributes:ofItemAtPath:error:", ret_yes, 0},
        {"createSymbolicLinkAtPath:withDestinationPath:error:", ret_zero, 0}, {NULL, NULL, 0}};
    ns_methods("NSFileManager", fm);

    static const NsMethod ud[] = {
        {"standardUserDefaults", ud_standard, 1}, {"objectForKey:", ud_objectForKey, 0},
        {"stringForKey:", ud_typed, 0}, {"arrayForKey:", ud_typed, 0}, {"dictionaryForKey:", ud_typed, 0},
        {"dataForKey:", ud_typed, 0}, {"integerForKey:", ud_int, 0}, {"boolForKey:", ud_bool, 0},
        {"floatForKey:", ud_float, 0}, {"doubleForKey:", ud_double, 0}, {"setObject:forKey:", ud_setObject, 0},
        {"setValue:forKey:", ud_setObject, 0}, {"setInteger:forKey:", ud_setInt, 0}, {"setBool:forKey:", ud_setBool, 0},
        {"setFloat:forKey:", ud_setFloat, 0}, {"setDouble:forKey:", ud_setDouble, 0},
        {"removeObjectForKey:", ud_remove, 0}, {"registerDefaults:", ud_register, 0}, {"synchronize", ud_sync, 0},
        {"dictionaryRepresentation", ud_dictRep, 0}, {NULL, NULL, 0}};
    ns_methods("NSUserDefaults", ud);

    static const NsMethod pi[] = {
        {"processInfo", pi_info, 1}, {"processName", pi_name, 0}, {"globallyUniqueString", pi_guid, 0},
        {"arguments", pi_arguments, 0}, {"environment", pi_environment, 0}, {"systemUptime", pi_uptime, 0},
        {"processIdentifier", pi_pid, 0}, {"physicalMemory", pi_memory, 0}, {"processorCount", pi_cpus, 0},
        {"activeProcessorCount", pi_cpus, 0}, {"operatingSystemVersionString", pi_osString, 0}, {NULL, NULL, 0}};
    ns_methods("NSProcessInfo", pi);

    static const NsMethod note[] = {
        {"alloc", alloc16, 1}, {"notificationWithName:object:", nt_with, 1},
        {"notificationWithName:object:userInfo:", nt_with, 1}, {"initWithName:object:userInfo:", nt_init, 0},
        {"name", nt_name, 0}, {"object", nt_object, 0}, {"userInfo", nt_info, 0}, {"dealloc", nt_dealloc, 0},
        {NULL, NULL, 0}};
    ns_methods("NSNotification", note);
    static const NsMethod nc[] = {
        {"defaultCenter", nc_default, 1}, {"addObserver:selector:name:object:", nc_add, 0},
        {"removeObserver:", nc_remove, 0}, {"removeObserver:name:object:", nc_remove, 0},
        {"postNotificationName:object:", nc_postName, 0}, {"postNotificationName:object:userInfo:", nc_postName, 0},
        {"postNotification:", nc_post, 0}, {NULL, NULL, 0}};
    ns_methods("NSNotificationCenter", nc);

    static const NsMethod exc[] = {
        {"alloc", alloc16, 1}, {"allocWithZone:", alloc16, 1}, {"exceptionWithName:reason:userInfo:", ex_with, 1},
        {"raise:format:", ex_raiseFormat, 1}, {"initWithName:reason:userInfo:", ex_init, 0},
        {"raise", ex_raise, 0}, {"name", ex_name, 0}, {"reason", ex_reason, 0}, {"userInfo", ex_info, 0},
        {"callStackReturnAddresses", ex_stack, 0}, {"callStackSymbols", ex_stack, 0},
        {"description", ex_description, 0}, {"dealloc", ex_dealloc, 0}, {NULL, NULL, 0}};
    ns_methods("NSException", exc);
    static const NsMethod err[] = {
        {"alloc", alloc16, 1}, {"allocWithZone:", alloc16, 1}, {"errorWithDomain:code:userInfo:", er_with, 1},
        {"initWithDomain:code:userInfo:", er_init, 0}, {"domain", er_domain, 0}, {"code", er_code, 0},
        {"userInfo", er_info, 0}, {"localizedDescription", er_localized, 0},
        {"localizedFailureReason", er_reason, 0}, {"description", er_localized, 0}, {"dealloc", er_dealloc, 0},
        {NULL, NULL, 0}};
    ns_methods("NSError", err);

    static const NsMethod url[] = {
        {"alloc", alloc16, 1}, {"allocWithZone:", alloc16, 1}, {"URLWithString:", ur_withString, 1},
        {"fileURLWithPath:", ur_fileURL, 1}, {"fileURLWithPath:isDirectory:", ur_fileURL, 1},
        {"initWithString:", ur_initWithString, 0}, {"initFileURLWithPath:", ur_initFile, 0},
        {"absoluteString", ur_absolute, 0}, {"description", ur_absolute, 0}, {"relativeString", ur_absolute, 0},
        {"scheme", ur_scheme, 0}, {"host", ur_host, 0}, {"path", ur_path, 0}, {"query", ur_query, 0},
        {"fragment", ur_fragment, 0}, {"resourceSpecifier", ur_resourceSpecifier, 0}, {"port", ur_port, 0},
        {"isFileURL", ur_isFile, 0}, {"isEqual:", ur_isEqual, 0}, {"hash", ur_hash, 0},
        {"copyWithZone:", ur_copy, 0}, {"dealloc", ur_dealloc, 0}, {NULL, NULL, 0}};
    ns_methods("NSURL", url);

    static const NsMethod loc[] = {
        {"currentLocale", lc_current, 1}, {"systemLocale", lc_current, 1}, {"autoupdatingCurrentLocale", lc_current, 1},
        {"preferredLanguages", lc_languages, 1}, {"alloc", alloc16, 1}, {"initWithLocaleIdentifier:", lc_init, 0},
        {"localeIdentifier", lc_identifier, 0}, {"objectForKey:", lc_objectForKey, 0},
        {"displayNameForKey:value:", lc_displayName, 0}, {NULL, NULL, 0}};
    ns_methods("NSLocale", loc);
    static const NsMethod tz[] = {
        {"localTimeZone", tz_localZone, 1}, {"systemTimeZone", tz_localZone, 1}, {"defaultTimeZone", tz_localZone, 1},
        {"timeZoneForSecondsFromGMT:", tz_forSeconds, 1}, {"timeZoneWithName:", tz_withName, 1},
        {"timeZoneWithAbbreviation:", tz_withName, 1}, {"knownTimeZoneNames", tz_known, 1},
        {"setDefaultTimeZone:", ret_self, 1}, {"secondsFromGMT", tz_secs, 0}, {"name", tz_name, 0},
        {"abbreviation", tz_name, 0}, {NULL, NULL, 0}};
    ns_methods("NSTimeZone", tz);
    static const NsMethod df[] = {
        {"alloc", df_alloc, 1}, {"allocWithZone:", df_alloc, 1}, {"setDateFormat:", df_setFormat, 0},
        {"dateFormat", df_format, 0}, {"stringFromDate:", df_stringFromDate, 0}, {"dealloc", df_dealloc, 0},
        {NULL, NULL, 0}};
    ns_methods("NSDateFormatter", df);
    (void)alloc32;
    (void)alloc64;
}

void ns_init_strings(void);
void ns_init_collections(void);
void sk_init(void);

void ns_init(void)
{
    ns_init_strings();
    ns_init_collections();
    ns_init_misc();
    sk_init();
}
