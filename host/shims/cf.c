#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "compat.h"

#include "ns.h"

u32 h_CFBundleGetMainBundle(void) { return msg0(ns_class("NSBundle"), "mainBundle"); }
u32 h_CFBundleGetValueForInfoDictionaryKey(u32 b, u32 key) { return msg1(b, "objectForInfoDictionaryKey:", key); }
u32 h_CFBundleCopyBundleURL(u32 b)
{
    return objc_retain(msg1(ns_class("NSURL"), "fileURLWithPath:", msg0(b, "bundlePath")));
}

u32 h_CFURLCopyFileSystemPath(u32 url, u32 style)
{
    (void)style;
    return objc_retain(msg0(url, "path"));
}

u32 h_ABPersonComparePeopleByName(CPU *c)
{
    rt_unimpl("ABPersonComparePeopleByName (no address book records)", c->r[14]);
    return 0;
}

typedef struct { u32 isa; u8 b[16]; } Uuid;

typedef struct { u32 isa; FILE *f; u32 path; int status; } Stream;

typedef struct { u32 isa; u32 bits; u8 *p; } Bits;

u32 h_SCNetworkReachabilityCreateWithAddress(u32 alloc, u32 addr)
{
    (void)alloc, (void)addr;
    return ns_alloc(ns_class("NSObject"), 4);
}
u32 h_SCNetworkReachabilityGetFlags(u32 target, u32 flags)
{
    (void)target;
    wr32(flags, 0);
    return 1;
}
