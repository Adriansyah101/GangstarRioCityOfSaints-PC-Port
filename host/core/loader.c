#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "compat.h"

#include "loader.h"
#include "macho.h"
#include "objc.h"
#include "rt.h"

u32 rt_entry, rt_mh_header;
u32 rt_init_funcs, rt_ninit;
static macho M;
static uint8_t *file_data;

extern unsigned rt_import_count;

static const char *guard_name[RT_DATAGUARD_SIZE / 16];
static unsigned nguard;

const macho *rt_macho(void) { return &M; }
const macho_sect *rt_sect(const char *seg, const char *sect) { return macho_sect_named(&M, seg, sect); }

const char *rt_guard_name(u32 addr)
{
    if (addr - RT_DATAGUARD_BASE >= RT_DATAGUARD_SIZE)
        return NULL;
    unsigned i = (addr - RT_DATAGUARD_BASE) / 16;
    return i < nguard ? guard_name[i] : "?";
}

typedef struct {
    unsigned slots, data, funcs, guards, weak_null, weak_kept;
    char *err;
    size_t errsz;
    int failed;
} bind_ctx;

static u32 guard(bind_ctx *b, const char *name)
{
    for (unsigned i = 0; i < nguard; i++)
        if (!strcmp(guard_name[i], name))
            return RT_DATAGUARD_BASE + 16 * i;
    if (nguard == RT_DATAGUARD_SIZE / 16)
        rt_fatal("too many missing data imports");
    guard_name[nguard] = name;
    b->guards++;
    rt_log("[load] data import %s: not provided (guard 0x%08x)\n", name, RT_DATAGUARD_BASE + 16 * nguard);
    return RT_DATAGUARD_BASE + 16 * nguard++;
}

static int is_class_ref(const char *name)
{
    return !strncmp(name, "_OBJC_CLASS_$_", 14) || !strncmp(name, "_OBJC_METACLASS_$_", 18);
}

static u32 *class_slots;
static unsigned nclass_slots;

static void collect_class_slots(void)
{
    const macho_sect *s = macho_sect_named(&M, "__DATA", "__objc_classlist");
    unsigned n = s ? s->size / 4 : 0;
    class_slots = calloc(3 * (size_t)n + 1, sizeof *class_slots);
    if (!class_slots)
        rt_fatal("out of memory (class slots)");
    for (unsigned i = 0; i < n; i++) {
        u32 cls = rd32(s->addr + 4 * i), meta = rd32(cls);
        class_slots[nclass_slots++] = cls + 4;
        class_slots[nclass_slots++] = meta;
        class_slots[nclass_slots++] = meta + 4;
    }
}

static int is_class_slot(u32 slot)
{
    for (unsigned i = 0; i < nclass_slots; i++)
        if (class_slots[i] == slot)
            return 1;
    return 0;
}

static u32 resolve(bind_ctx *b, const char *name, int weak, u32 slot)
{
    char what[192];
    if (weak && is_class_ref(name) && !is_class_slot(slot) &&
        !objc_getClass_addr(name + (name[6] == 'C' ? 14 : 18))) {
        snprintf(what, sizeof what, "weak class %s -> nil", name + (name[6] == 'C' ? 14 : 18));
        rt_unimpl(what, 0);
        b->weak_null++;
        return 0;
    }
    u32 v = rt_data_import(name);
    if (v) {
        b->data++;
        return v;
    }
    const RtBridgeEntry *e = rt_bridge_by_name(name);
    if (e && (e->impl || !weak)) {
        b->funcs++;
        return rt_import_addr(name);
    }
    if (weak) {
        snprintf(what, sizeof what, "weak %s %s -> NULL", e ? "function" : "data", name);
        rt_unimpl(what, 0);
        b->weak_null++;
        return 0;
    }
    return guard(b, name);
}

static int bind_cb(void *ctx, uint32_t slot, const char *name, int ordinal, int32_t addend, int flags)
{
    bind_ctx *b = ctx;
    if (slot < RT_PAGEZERO_END || slot + 4 > RT_IMAGE_END) {
        snprintf(b->err, b->errsz, "bind slot 0x%x for %s outside the image", slot, name);
        b->failed = 1;
        return 1;
    }
    int weak = (flags & BINDF_WEAK_IMPORT) || (ordinal > 0 && ordinal <= M.ndylibs && M.dylib_weak[ordinal - 1]);
    u32 v = resolve(b, name, weak, slot);
    wr32(slot, v ? v + (u32)addend : 0);
    b->slots++;
    return 0;
}

static int bind_weakdef(void *ctx, uint32_t slot, const char *name, int ordinal, int32_t addend, int flags)
{
    bind_ctx *b = ctx;
    if (flags & BINDF_STRONG_DEF)
        return 0;
    if (macho_lookup(&M, name)) {
        b->weak_kept++;
        return 0;
    }
    return bind_cb(ctx, slot, name, ordinal, addend, flags);
}

typedef struct {
    char *err;
    size_t errsz;
    unsigned count;
    int failed;
} rebase_ctx;

static int rebase_cb(void *ctx, uint32_t a)
{
    rebase_ctx *r = ctx;
    if (a < RT_PAGEZERO_END || a + 4 > RT_IMAGE_END) {
        snprintf(r->err, r->errsz, "rebase 0x%x outside the image", a);
        return r->failed = 1;
    }
    wr32(a, rd32(a) + RT_SLIDE);
    r->count++;
    return 0;
}

static DWORD page_prot(u32 initprot)
{
    return initprot & 2 ? PAGE_READWRITE : initprot ? PAGE_READONLY : PAGE_NOACCESS;
}

int rt_load(const char *path, char *err, size_t errsz)
{
    int rc = -1;
    FILE *f = fopen(path, "rb");
    if (!f) {
        snprintf(err, errsz, "cannot open %s", path);
        goto cleanup;
    }
    if (fseek(f, 0, SEEK_END) || ftell(f) <= 0) {
        snprintf(err, errsz, "cannot size %s", path);
        goto cleanup;
    }
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    file_data = malloc((size_t)sz);
    if (!file_data || fread(file_data, 1, (size_t)sz, f) != (size_t)sz) {
        snprintf(err, errsz, "cannot read %s", path);
        goto cleanup;
    }
    if (macho_parse(&M, file_data, (uint32_t)sz, err, errsz))
        goto cleanup;
    for (int i = 0; i < M.nsegs; i++)
        M.segs[i].vmaddr += RT_SLIDE;
    for (int i = 0; i < M.nsects; i++)
        M.sects[i].addr += RT_SLIDE;
    M.entry += RT_SLIDE;

    for (int i = 0; i < M.nsegs; i++) {
        const macho_seg *s = &M.segs[i];
        if (!strcmp(s->name, "__PAGEZERO"))
            continue;
        if (s->vmaddr < RT_PAGEZERO_END || s->vmaddr + s->vmsize > RT_IMAGE_END) {
            snprintf(err, errsz, "segment %s 0x%x+0x%x does not fit the reserved range", s->name, s->vmaddr,
                     s->vmsize);
            goto cleanup;
        }
        memcpy(GP(s->vmaddr), M.data + s->fileoff, s->filesize);
    }

    rebase_ctx r = {err, errsz, 0, 0};
    if (macho_rebases(&M, rebase_cb, &r, err, errsz) || r.failed)
        goto cleanup;

    collect_class_slots();
    bind_ctx b = {0};
    b.err = err;
    b.errsz = errsz;
    if (macho_binds(&M, BIND_REGULAR, bind_cb, &b, err, errsz) || b.failed)
        goto cleanup;
    if (macho_binds(&M, BIND_LAZY, bind_cb, &b, err, errsz) || b.failed)
        goto cleanup;
    if (macho_binds(&M, BIND_WEAK, bind_weakdef, &b, err, errsz) || b.failed)
        goto cleanup;

    DWORD old;
    VirtualProtect(GP(RT_RESERVE_START), RT_PAGEZERO_END - RT_RESERVE_START, PAGE_NOACCESS, &old);
    VirtualProtect(GP(RT_IMPORT_BASE), RT_IMPORT_SIZE + RT_DATAGUARD_SIZE + RT_HOSTFN_SIZE, PAGE_NOACCESS, &old);

    const macho_sect *init = macho_sect_named(&M, "__DATA", "__mod_init_func");
    rt_init_funcs = init ? init->addr : 0;
    rt_ninit = init ? init->size / 4 : 0;
    rt_entry = M.entry;
    for (int i = 0; i < M.nsegs; i++)
        if (!strcmp(M.segs[i].name, "__TEXT"))
            rt_mh_header = M.segs[i].vmaddr;
    rt_log("[load] entry 0x%x, header 0x%x, %u rebases, %u bind slots (%u data, %u functions, %u missing data, "
           "%u weak to NULL, %u weak definitions kept), %u function imports, %u initializers\n", rt_entry,
           rt_mh_header, r.count, b.slots, b.data, b.funcs, b.guards, b.weak_null, b.weak_kept,
           rt_import_count, rt_ninit);
    rc = 0;
cleanup:
    if (f)
        fclose(f);
    if (rc) {
        free(file_data);
        file_data = NULL;
    }
    return rc;
}

void rt_protect_image(void)
{
    for (int i = 0; i < M.nsegs; i++) {
        const macho_seg *s = &M.segs[i];
        DWORD old;
        if (strcmp(s->name, "__PAGEZERO") && !(s->initprot & 2))
            VirtualProtect(GP(s->vmaddr), s->vmsize, page_prot(s->initprot), &old);
    }
}
