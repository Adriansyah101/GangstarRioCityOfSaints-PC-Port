#include <stdlib.h>
#include <string.h>
#include "compat.h"

#include "ns.h"

enum {
    BLOCK_REFCOUNT_MASK = 0xfffe, BLOCK_NEEDS_FREE = 1 << 24, BLOCK_HAS_COPY_DISPOSE = 1 << 25,
    BLOCK_IS_GLOBAL = 1 << 28,
    FIELD_IS_OBJECT = 3, FIELD_IS_BLOCK = 7, FIELD_IS_BYREF = 8, FIELD_IS_WEAK = 16, BYREF_CALLER = 128
};

typedef struct { u32 isa; volatile LONG flags; u32 reserved, invoke, desc; } Block;
typedef struct { u32 isa, forwarding; volatile LONG flags; u32 size, keep, destroy; } Byref;

static u32 cls_malloc_block;

u32 rt_block_copy(u32 b)
{
    if (!b)
        return 0;
    Block *s = GP(b);
    if (s->flags & BLOCK_NEEDS_FREE) {
        InterlockedAdd(&s->flags, 2);
        return b;
    }
    if (s->flags & BLOCK_IS_GLOBAL)
        return b;
    u32 size = rd32(s->desc + 4);
    Block *d = malloc(size);
    memcpy(d, s, size);
    d->isa = cls_malloc_block;
    d->flags = (s->flags & ~BLOCK_REFCOUNT_MASK) | BLOCK_NEEDS_FREE | 2;
    if (s->flags & BLOCK_HAS_COPY_DISPOSE)
        rt_call2(rd32(s->desc + 8), GA(d), b);
    return GA(d);
}

static void rt_block_release(u32 b)
{
    if (!b)
        return;
    Block *s = GP(b);
    if (!(s->flags & BLOCK_NEEDS_FREE))
        return;
    if ((InterlockedAdd(&s->flags, -2) & BLOCK_REFCOUNT_MASK) != 0)
        return;
    if (s->flags & BLOCK_HAS_COPY_DISPOSE)
        rt_call1(rd32(s->desc + 12), b);
    free(s);
}

static void b_copy(CPU *c) { ret_i(c, rt_block_copy(SELF)); }
static void b_retain(CPU *c)
{
    Block *b = GP(SELF);
    if (b->flags & BLOCK_NEEDS_FREE)
        InterlockedAdd(&b->flags, 2);
}
static void b_release(CPU *c) { rt_block_release(SELF); }
static void b_autorelease(CPU *c)
{
    if (((Block *)GP(SELF))->flags & BLOCK_NEEDS_FREE)
        objc_autorelease(SELF);
}
static void b_retainCount(CPU *c) { ret_i(c, (((Block *)GP(SELF))->flags & BLOCK_REFCOUNT_MASK) / 2); }
static void b_invoke(CPU *c) { rt_call1(((Block *)GP(SELF))->invoke, SELF); }

static void b_dealloc(CPU *c) { rt_block_release(SELF); }

void rt_blocks_init(void)
{
    cls_malloc_block = ns_class("__NSMallocBlock__");
    static const NsMethod m[] = {
        {"copy", b_copy, 0}, {"copyWithZone:", b_copy, 0}, {"retain", b_retain, 0}, {"release", b_release, 0},
        {"autorelease", b_autorelease, 0}, {"retainCount", b_retainCount, 0}, {"gtInvoke", b_invoke, 0},
        {"invoke", b_invoke, 0}, {"dealloc", b_dealloc, 0}, {NULL, NULL, 0}};
    ns_methods("NSBlock", m);
}
