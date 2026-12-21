#define COBJMACROS
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "compat.h"
#include <initguid.h>
#include <wincodec.h>

#include "rt.h"
#include "bridge.h"
#include "ns.h"

static RtRect standard(RtRect r)
{
    if (r.w < 0)
        r.x += r.w, r.w = -r.w;
    if (r.h < 0)
        r.y += r.h, r.h = -r.h;
    return r;
}
static int is_null(RtRect r) { return isinf(r.x) || isinf(r.y); }
static void put_rect(u32 out, RtRect r) { memcpy(GP(out), &r, sizeof r); }
static void put_aff(u32 out, RtAffine t) { memcpy(GP(out), &t, sizeof t); }

float h_CGRectGetMinX(RtRect r) { return standard(r).x; }
float h_CGRectGetMinY(RtRect r) { return standard(r).y; }
float h_CGRectGetWidth(RtRect r) { return fabsf(r.w); }
float h_CGRectGetHeight(RtRect r) { return fabsf(r.h); }
u32 h_CGRectIsEmpty(RtRect r) { return is_null(r) || r.w == 0 || r.h == 0; }
void h_CGRectInset(u32 out, RtRect r, float dx, float dy)
{
    if (is_null(r)) {
        put_rect(out, r);
        return;
    }
    r = standard(r);
    r.x += dx, r.y += dy, r.w -= 2 * dx, r.h -= 2 * dy;
    if (r.w < 0 || r.h < 0)
        r = (RtRect){INFINITY, INFINITY, 0, 0};
    put_rect(out, r);
}
void h_CGRectOffset(u32 out, RtRect r, float dx, float dy)
{
    if (!is_null(r)) {
        r = standard(r);
        r.x += dx, r.y += dy;
    }
    put_rect(out, r);
}

static RtAffine concat(RtAffine t1, RtAffine t2)
{
    return (RtAffine){t1.a * t2.a + t1.b * t2.c,  t1.a * t2.b + t1.b * t2.d,
                      t1.c * t2.a + t1.d * t2.c,  t1.c * t2.b + t1.d * t2.d,
                      t1.tx * t2.a + t1.ty * t2.c + t2.tx,  t1.tx * t2.b + t1.ty * t2.d + t2.ty};
}
static RtAffine rotation(float a)
{
    float s = sinf(a), c = cosf(a);
    return (RtAffine){c, s, -s, c, 0, 0};
}
void h_CGAffineTransformMakeRotation(u32 out, float a) { put_aff(out, rotation(a)); }
void h_CGAffineTransformScale(u32 out, RtAffine t, float sx, float sy)
{
    put_aff(out, concat((RtAffine){sx, 0, 0, sy, 0, 0}, t));
}

typedef struct { u32 isa; u32 model; } Space;
typedef struct { u32 isa; u32 w, h, bpc, bpp, bpr, info, data, size; } Image;
typedef struct { u32 isa; u32 info, data, size, release; } Provider;
typedef struct { u32 isa; u32 space, count; } Gradient;

#define GSTATES 16
typedef struct {
    RtAffine ctm;
    float fill[4], stroke[4], line;
} GState;
typedef struct {
    u32 isa;
    u32 w, h, bpc, bpr, info, data, space;
    u32 depth;
    GState gs[GSTATES];
} Context;
#define CX(o) ((Context *)GP(o))

static u32 cls_space, cls_image, cls_context;

static id make(u32 *k, const char *name, u32 bytes)
{
    if (!*k)
        *k = ns_class(name);
    return ns_alloc(*k, bytes);
}

static int is_a(id o, u32 k) { return o && k && rd32(o) == k; }

static void not_painted(const char *what)
{
    static int said;
    if (!said) {
        said = 1;
        rt_log("[cg] %s and the other CoreGraphics painting calls leave the pixels as they were: "
               "UIKit views are not drawn in this port\n", what);
    }
}

static id space_new(u32 model)
{
    id o = make(&cls_space, "CGColorSpace", sizeof(Space));
    ((Space *)GP(o))->model = model;
    return o;
}
u32 h_CGColorSpaceCreateDeviceRGB(void) { return space_new(1); }
void h_CGColorSpaceRelease(u32 s) { objc_release(s); }

u32 h_CGImageGetWidth(u32 img) { return is_a(img, cls_image) ? ((Image *)GP(img))->w : 0; }
u32 h_CGImageGetHeight(u32 img) { return is_a(img, cls_image) ? ((Image *)GP(img))->h : 0; }

#define RGBA_PREMUL_LAST 1u
#define IMAGE_MAX_SIDE 8192u
#define IMAGE_MAX_FILE (64u << 20)

static id image_new(u32 w, u32 h, u8 *px)
{
    id o = make(&cls_image, "CGImage", sizeof(Image));
    Image *m = (Image *)GP(o);
    m->w = w, m->h = h, m->bpc = 8, m->bpp = 32, m->bpr = w * 4, m->info = RGBA_PREMUL_LAST;
    m->data = GA(px), m->size = w * h * 4;
    return o;
}
static void image_dealloc(CPU *c)
{
    free(GP(((Image *)GP(SELF))->data));
    objc_free_instance(SELF);
}

static int is_cgbi(const u8 *p, u32 n) { return n >= 16 && !memcmp(p + 12, "CgBI", 4); }

static u8 *cg_decode_pixels(const u8 *p, u32 n, u32 *out_w, u32 *out_h, long *out_hr)
{
    IWICImagingFactory *f = NULL;
    IWICStream *s = NULL;
    IWICBitmapDecoder *d = NULL;
    IWICBitmapFrameDecode *fr = NULL;
    IWICFormatConverter *cv = NULL;
    u8 *px = NULL;
    UINT w = 0, h = 0;
    HRESULT hr = E_INVALIDARG;
    HRESULT co = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (!p || n < 8 || n > IMAGE_MAX_FILE)
        goto cleanup;
    if (FAILED(hr = CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory,
                                     (void **)&f)) ||
        FAILED(hr = IWICImagingFactory_CreateStream(f, &s)) ||
        FAILED(hr = IWICStream_InitializeFromMemory(s, (BYTE *)p, n)) ||
        FAILED(hr = IWICImagingFactory_CreateDecoderFromStream(f, (IStream *)s, NULL, WICDecodeMetadataCacheOnDemand,
                                                               &d)) ||
        FAILED(hr = IWICBitmapDecoder_GetFrame(d, 0, &fr)) ||
        FAILED(hr = IWICBitmapFrameDecode_GetSize(fr, &w, &h)))
        goto cleanup;
    if (!w || !h || w > IMAGE_MAX_SIDE || h > IMAGE_MAX_SIDE) {
        hr = E_INVALIDARG;
        goto cleanup;
    }
    if (FAILED(hr = IWICImagingFactory_CreateFormatConverter(f, &cv)) ||
        FAILED(hr = IWICFormatConverter_Initialize(cv, (IWICBitmapSource *)fr, &GUID_WICPixelFormat32bppPRGBA,
                                                   WICBitmapDitherTypeNone, NULL, 0.0, WICBitmapPaletteTypeCustom)))
        goto cleanup;
    if (!(px = malloc((size_t)w * h * 4))) {
        hr = E_OUTOFMEMORY;
        goto cleanup;
    }
    if (FAILED(hr = IWICFormatConverter_CopyPixels(cv, NULL, w * 4, w * h * 4, px))) {
        free(px);
        px = NULL;
        goto cleanup;
    }
    *out_w = w;
    *out_h = h;
cleanup:
    *out_hr = hr;
    if (cv)
        IWICFormatConverter_Release(cv);
    if (fr)
        IWICBitmapFrameDecode_Release(fr);
    if (d)
        IWICBitmapDecoder_Release(d);
    if (s)
        IWICStream_Release(s);
    if (f)
        IWICImagingFactory_Release(f);
    if (SUCCEEDED(co))
        CoUninitialize();
    return px;
}

static id image_decode(const u8 *p, u32 n, u32 lr)
{
    u32 w = 0, h = 0;
    long hr = E_INVALIDARG;
    u8 *px = NULL;
    if (p && is_cgbi(p, n))
        rt_unimpl("UIImage from an Apple CgBI PNG", lr);
    else
        px = cg_decode_pixels(p, n, &w, &h, &hr);
    if (!px) {
        rt_log("[cg] image not decoded: 0x%08lx, %u bytes (lr 0x%08x)\n", (unsigned long)hr, n, lr);
        return 0;
    }
    return image_new(w, h, px);
}

static id context_new(u32 w, u32 h, u32 bpc, u32 bpr, u32 info, u32 data)
{
    id o = make(&cls_context, "CGContext", sizeof(Context));
    Context *x = CX(o);
    x->w = w, x->h = h, x->bpc = bpc, x->bpr = bpr, x->info = info, x->data = data;
    GState *g = &x->gs[0];
    g->ctm = (RtAffine){1, 0, 0, 1, 0, 0};
    g->fill[3] = g->stroke[3] = 1;
    g->line = 1;
    return o;
}
static GState *gs(u32 ctx) { return is_a(ctx, cls_context) ? &CX(ctx)->gs[CX(ctx)->depth] : NULL; }

void h_CGContextSaveGState(u32 ctx)
{
    if (!is_a(ctx, cls_context))
        return;
    Context *x = CX(ctx);
    if (x->depth + 1 < GSTATES) {
        x->gs[x->depth + 1] = x->gs[x->depth];
        x->depth++;
    }
}
void h_CGContextRestoreGState(u32 ctx)
{
    if (is_a(ctx, cls_context) && CX(ctx)->depth)
        CX(ctx)->depth--;
}
void h_CGContextTranslateCTM(u32 ctx, float tx, float ty)
{
    GState *g = gs(ctx);
    if (g)
        g->ctm = concat((RtAffine){1, 0, 0, 1, tx, ty}, g->ctm);
}
void h_CGContextScaleCTM(u32 ctx, float sx, float sy)
{
    GState *g = gs(ctx);
    if (g)
        g->ctm = concat((RtAffine){sx, 0, 0, sy, 0, 0}, g->ctm);
}
void h_CGContextSetLineWidth(u32 ctx, float w)
{
    GState *g = gs(ctx);
    if (g)
        g->line = w;
}
void h_CGContextSetFillColor(u32 ctx, u32 comps)
{
    GState *g = gs(ctx);
    if (g && comps)
        memcpy(g->fill, GP(comps), sizeof g->fill);
}
void h_CGContextSetStrokeColor(u32 ctx, u32 comps)
{
    GState *g = gs(ctx);
    if (g && comps)
        memcpy(g->stroke, GP(comps), sizeof g->stroke);
}
void h_CGContextSetStrokeColorSpace(u32 ctx, u32 space) { (void)ctx, (void)space; }

void h_CGContextBeginPath(u32 ctx) { (void)ctx; }
void h_CGContextClosePath(u32 ctx) { (void)ctx; }
void h_CGContextMoveToPoint(u32 ctx, float x, float y) { (void)ctx, (void)x, (void)y; }
void h_CGContextAddRect(u32 ctx, RtRect r) { (void)ctx, (void)r; }
void h_CGContextAddArcToPoint(u32 ctx, float x1, float y1, float x2, float y2, float rad)
{
    (void)ctx, (void)x1, (void)y1, (void)x2, (void)y2, (void)rad;
}

void h_CGContextFillRect(u32 ctx, RtRect r) { (void)ctx, (void)r; not_painted("CGContextFillRect"); }
void h_CGContextFillPath(u32 ctx) { (void)ctx; not_painted("CGContextFillPath"); }
void h_CGContextStrokeLineSegments(u32 ctx, u32 pts, u32 n) { (void)ctx, (void)pts, (void)n; not_painted("CGContextStrokeLineSegments"); }
void h_CGContextDrawImage(u32 ctx, RtRect r, u32 img)
{
    GState *g = gs(ctx);
    if (!g || !is_a(img, cls_image) || is_null(r) || r.w == 0 || r.h == 0)
        return;
    Context *x = CX(ctx);
    if (!x->data) {
        not_painted("CGContextDrawImage");
        return;
    }
    const Image *m = (const Image *)GP(img);
    RtAffine t = g->ctm;
    float det = t.a * t.d - t.b * t.c;
    if (det == 0)
        return;
    r = standard(r);
    const u8 *src = GP(m->data);
    u8 *dst = GP(x->data);
    for (u32 j = 0; j < x->h; j++) {
        float dy = (float)x->h - (float)j - 0.5f;
        for (u32 i = 0; i < x->w; i++) {
            float dx = (float)i + 0.5f - t.tx, ey = dy - t.ty;
            float ux = (t.d * dx - t.c * ey) / det, uy = (t.a * ey - t.b * dx) / det;
            float u = (ux - r.x) / r.w, v = (r.y + r.h - uy) / r.h;
            if (!(u >= 0 && u < 1 && v >= 0 && v < 1))
                continue;
            u32 sx = (u32)(u * (float)m->w), sy = (u32)(v * (float)m->h);
            if (sx >= m->w || sy >= m->h)
                continue;
            const u8 *s = src + sy * m->bpr + sx * 4;
            u8 *o = dst + j * x->bpr + i * 4;
            u32 keep = 255u - s[3];
            for (int k = 0; k < 4; k++)
                o[k] = (u8)(s[k] + (o[k] * keep + 127u) / 255u);
        }
    }
}

#define UIG_DEPTH 16
static id uig_stack[UIG_DEPTH];
static int uig_n;
static id uig_view_ctx;

static void context_dealloc(CPU *c)
{
    free(GP(CX(SELF)->data));
    objc_free_instance(SELF);
}

void h_UIGraphicsBeginImageContext(RtSize s)
{
    u32 w = s.w > 0 ? (u32)ceilf(s.w) : 0, h = s.h > 0 ? (u32)ceilf(s.h) : 0;
    u8 *px = NULL;
    if (w > IMAGE_MAX_SIDE || h > IMAGE_MAX_SIDE)
        rt_log("[cg] image context %ux%u over %u: no pixels\n", w, h, IMAGE_MAX_SIDE);
    else if (w && h && !(px = calloc((size_t)w * h, 4)))
        rt_log("[cg] image context %ux%u: out of memory\n", w, h);
    id ctx = context_new(w, h, 8, w * 4, RGBA_PREMUL_LAST, px ? GA(px) : 0);
    GState *g = gs(ctx);
    g->ctm = (RtAffine){1, 0, 0, -1, 0, (float)h};
    if (uig_n < UIG_DEPTH)
        uig_stack[uig_n++] = ctx;
    else
        objc_release(ctx);
}
u32 h_UIGraphicsGetCurrentContext(void)
{
    if (uig_n)
        return uig_stack[uig_n - 1];
    if (!uig_view_ctx)
        uig_view_ctx = context_new(0, 0, 8, 0, 1, 0);
    return uig_view_ctx;
}
void h_UIGraphicsEndImageContext(void)
{
    if (uig_n)
        objc_release(uig_stack[--uig_n]);
}

typedef struct { u32 isa; u32 cgimage; } UiImage;
#define UI(o) ((UiImage *)GP(o))

static id uiimage_wrap(id cgimage)
{
    id o = ns_alloc(ns_class("UIImage"), sizeof(UiImage));
    UI(o)->cgimage = objc_retain(cgimage);
    return o;
}
static id uiimage_from_bytes(const u8 *p, u32 n, u32 lr)
{
    id img = image_decode(p, n, lr);
    if (!img)
        return 0;
    id o = uiimage_wrap(img);
    objc_release(img);
    return o;
}
static id uiimage_from_file(const char *path, u32 lr)
{
    u32 n = 0;
    u8 *p = path ? rt_read_file(path, &n) : NULL;
    if (!p) {
        rt_log("[cg] no image file %s (lr 0x%08x)\n", path ? path : "(nil)", lr);
        return 0;
    }
    id o = uiimage_from_bytes(p, n, lr);
    free(p);
    return o;
}

u32 h_UIGraphicsGetImageFromCurrentImageContext(void)
{
    if (!uig_n)
        return 0;
    Context *x = CX(uig_stack[uig_n - 1]);
    if (!x->data)
        return 0;
    u8 *px = malloc((size_t)x->w * x->h * 4);
    if (!px) {
        rt_log("[cg] image from context %ux%u: out of memory\n", x->w, x->h);
        return 0;
    }
    memcpy(px, GP(x->data), (size_t)x->w * x->h * 4);
    id img = image_new(x->w, x->h, px);
    id o = uiimage_wrap(img);
    objc_release(img);
    return objc_autorelease(o);
}

static void uiimage_withCGImage(CPU *c) { ret_i(c, objc_autorelease(uiimage_wrap(ARG(0)))); }
static void uiimage_withData(CPU *c)
{
    u32 n = 0;
    const u8 *p = ns_is_data(ARG(0)) ? ns_data_bytes(ARG(0), &n) : NULL;
    ret_i(c, objc_autorelease(uiimage_from_bytes(p, n, c->r[14])));
}
static void uiimage_withContentsOfFile(CPU *c)
{
    ret_i(c, objc_autorelease(uiimage_from_file(ARG(0) ? ns_utf8(ARG(0)) : NULL, c->r[14])));
}
static void uiimage_named(CPU *c)
{
    const char *name = ARG(0) ? ns_utf8(ARG(0)) : NULL;
    if (!name || !*name) {
        ret_i(c, 0);
        return;
    }
    const char *dot = strrchr(name, '.'), *slash = strrchr(name, '/');
    int ext = dot && (!slash || dot > slash);
    Buf b = {0};
    buf_printf(&b, "%s/%s%s", rt_guest_bundle, name, ext ? "" : ".png");
    buf_put(&b, "", 1);
    ret_i(c, objc_autorelease(uiimage_from_file(b.p, c->r[14])));
    buf_free(&b);
}
static void uiimage_initWithData(CPU *c)
{
    u32 n = 0;
    const u8 *p = ns_is_data(ARG(0)) ? ns_data_bytes(ARG(0), &n) : NULL;
    id o = uiimage_from_bytes(p, n, c->r[14]);
    objc_release(SELF);
    ret_i(c, o);
}
static void uiimage_CGImage(CPU *c) { ret_i(c, UI(SELF)->cgimage); }
static void uiimage_scale(CPU *c) { ret_f(c, 1.0f); }
static void uiimage_size(CPU *c)
{
    id img = UI(ST_SELF)->cgimage;
    RtSize s = {(float)h_CGImageGetWidth(img), (float)h_CGImageGetHeight(img)};
    memcpy(GP(ST_RET), &s, sizeof s);
}
static void uiimage_drawInRect(CPU *c) { (void)c; not_painted("-[UIImage drawInRect:]"); }
static void uiimage_dealloc(CPU *c)
{
    objc_release(UI(SELF)->cgimage);
    objc_free_instance(SELF);
}

void cg_init(void)
{
    static const NsMethod image[] = {
        {"imageWithCGImage:", uiimage_withCGImage, 1}, {"imageWithData:", uiimage_withData, 1},
        {"imageWithContentsOfFile:", uiimage_withContentsOfFile, 1}, {"imageNamed:", uiimage_named, 1},
        {"initWithData:", uiimage_initWithData, 0}, {"CGImage", uiimage_CGImage, 0}, {"scale", uiimage_scale, 0},
        {"size", uiimage_size, 0}, {"drawInRect:", uiimage_drawInRect, 0}, {"dealloc", uiimage_dealloc, 0},
        {NULL, NULL, 0}};
    static const NsMethod cgimage[] = {{"dealloc", image_dealloc, 0}, {NULL, NULL, 0}};
    static const NsMethod context[] = {{"dealloc", context_dealloc, 0}, {NULL, NULL, 0}};
    ns_methods("UIImage", image);
    ns_methods("CGImage", cgimage);
    ns_methods("CGContext", context);
}
