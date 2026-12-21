#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bridge.h"
#include "ns.h"

enum { IOS_PREC = 0x04, IOS_WIDTH = 0x08, IOS_FLAGS = 0x0c, IOS_EXC = 0x10, IOS_STATE = 0x14, IOS_CALLBACKS = 0x18,
       IOS_WORD_ZERO = 0x1c, IOS_LOCAL_WORD = 0x24, IOS_WORD_SIZE = 0x64, IOS_WORD = 0x68, IOS_LOCALE = 0x6c,
       IOS_TIE = 0x70, IOS_FILL = 0x74, IOS_FILL_INIT = 0x75, IOS_SB = 0x78, IOS_CTYPE = 0x7c, IOS_NUMPUT = 0x80,
       IOS_NUMGET = 0x84, IOS_SIZE = 0x88 };
enum { SB_EBACK = 0x04, SB_GPTR = 0x08, SB_EGPTR = 0x0c, SB_PBASE = 0x10, SB_PPTR = 0x14, SB_EPPTR = 0x18,
       SB_LOCALE = 0x1c, SB_MODE = 0x20, SB_STRING = 0x24, SB_FILE = 0x24, STRINGBUF_SIZE = 0x28 };
enum { V_D1, V_D0, V_IMBUE, V_SETBUF, V_SEEKOFF, V_SEEKPOS, V_SYNC, V_SHOWMANYC, V_XSGETN, V_UNDERFLOW, V_UFLOW,
       V_PBACKFAIL, V_XSPUTN, V_OVERFLOW, V_COUNT };

enum { F_DEC = 2, F_FIXED = 4, F_HEX = 8, F_LEFT = 32, F_OCT = 64, F_SCIENTIFIC = 256, F_SHOWBASE = 512,
       F_SHOWPOINT = 1024, F_SHOWPOS = 2048, F_SKIPWS = 4096, F_UPPERCASE = 16384 };
enum { S_BAD = 1, S_EOF = 2, S_FAIL = 4 };
enum { M_APP = 1, M_ATE = 2, M_IN = 8, M_OUT = 16, M_TRUNC = 32 };
#define EOF_ 0xFFFFFFFFu
#define POS_SIZE 136

void rt_string_make(u32 out, const char *s, u32 n);
void rt_string_copy(u32 out, u32 str);
void rt_string_dispose(u32 str);
void rt_string_fresh(u32 str, const char *s, u32 n, u32 cap);
const char *rt_string_cstr(u32 str);
u32 rt_string_len(u32 str);
u32 rt_string_cap(u32 str);
u32 h_ZNSs6assignEPKcm(u32 self, u32 s, u32 n);
u32 rt_rune_table(void);
const char *rt_host_path(const char *guest, char *buf, size_t n);

static u8 rd8(u32 a) { return *(u8 *)GP(a); }
static void wr8(u32 a, u32 v) { *(u8 *)GP(a) = (u8)v; }
static u32 ios_of(u32 p) { return p + rd32(rd32(p) - 12); }
static u32 sb_of(u32 p) { return rd32(ios_of(p) + IOS_SB); }
static u32 state(u32 p) { return rd32(ios_of(p) + IOS_STATE); }

static void ios_set_state(u32 ios, u32 st)
{
    if (!rd32(ios + IOS_SB))
        st |= S_BAD;
    wr32(ios + IOS_STATE, st);
    if (st & rd32(ios + IOS_EXC))
        rt_fatal("std::ios_base::failure: state 0x%x with exceptions 0x%x enabled", st, rd32(ios + IOS_EXC));
}
static void add_state(u32 p, u32 bits) { ios_set_state(ios_of(p), state(p) | bits); }

static u32 vcall(u32 obj, int slot, int n, const u32 *args)
{
    return rt_guest_call(rt_cpu(), rd32(rd32(obj) + 4u * (u32)slot), n, args);
}
static u32 sb_underflow(u32 sb) { u32 a[1] = {sb}; return vcall(sb, V_UNDERFLOW, 1, a); }
static u32 sb_uflow(u32 sb) { u32 a[1] = {sb}; return vcall(sb, V_UFLOW, 1, a); }
static u32 sb_overflow(u32 sb, u32 ch) { u32 a[2] = {sb, ch}; return vcall(sb, V_OVERFLOW, 2, a); }
static u32 sb_xsputn(u32 sb, u32 s, u32 n) { u32 a[3] = {sb, s, n}; return vcall(sb, V_XSPUTN, 3, a); }
static u32 sb_xsgetn(u32 sb, u32 s, u32 n) { u32 a[3] = {sb, s, n}; return vcall(sb, V_XSGETN, 3, a); }

static u32 sgetc(u32 sb)
{
    u32 g = rd32(sb + SB_GPTR);
    return g < rd32(sb + SB_EGPTR) ? rd8(g) : sb_underflow(sb);
}
static u32 sbumpc(u32 sb)
{
    u32 g = rd32(sb + SB_GPTR);
    if (g < rd32(sb + SB_EGPTR)) {
        wr32(sb + SB_GPTR, g + 1);
        return rd8(g);
    }
    return sb_uflow(sb);
}

static s64 sb_seekoff(u32 sb, s64 off, u32 dir, u32 mode)
{
    u8 pos[POS_SIZE];
    u32 a[6] = {GA(pos), sb, (u32)off, (u32)((u64)off >> 32), dir, mode};
    vcall(sb, V_SEEKOFF, 6, a);
    s64 r;
    memcpy(&r, pos, 8);
    return r;
}

static u32 locale_impl[2];
static u32 ctype_facet[8];
static u32 num_facet[2];

static u32 cls_vt_streambuf[2 + V_COUNT], cls_vt_stringbuf[2 + V_COUNT], cls_vt_filebuf[2 + V_COUNT];

static void sb_d1(CPU *c) { (void)c; }
static void sb_d0(CPU *c) { free(GP(c->r[0])); }
static void sb_imbue(CPU *c) { (void)c; }
static void sb_setbuf(CPU *c) { (void)c; }
static void sb_seek_fail(CPU *c)
{
    u8 *pos = GP(c->r[0]);
    memset(pos, 0, POS_SIZE);
    memset(pos, 0xff, 8);
}
static void sb_sync(CPU *c) { c->r[0] = 0; }
static void sb_showmanyc(CPU *c) { c->r[0] = 0; }
static void sb_eof(CPU *c) { c->r[0] = EOF_; }
static void sb_uflow_default(CPU *c)
{
    u32 sb = c->r[0];
    if (sb_underflow(sb) == EOF_) {
        c->r[0] = EOF_;
        return;
    }
    u32 g = rd32(sb + SB_GPTR);
    wr32(sb + SB_GPTR, g + 1);
    c->r[0] = rd8(g);
}
static void sb_xsgetn_default(CPU *c)
{
    u32 sb = c->r[0], s = c->r[1], n = c->r[2], got = 0;
    while (got < n) {
        u32 g = rd32(sb + SB_GPTR), e = rd32(sb + SB_EGPTR);
        if (g < e) {
            u32 k = e - g < n - got ? e - g : n - got;
            memcpy(GP(s + got), GP(g), k);
            wr32(sb + SB_GPTR, g + k);
            got += k;
            continue;
        }
        u32 ch = sb_uflow(sb);
        if (ch == EOF_)
            break;
        wr8(s + got++, ch);
    }
    c->r[0] = got;
}
static void sb_xsputn_default(CPU *c)
{
    u32 sb = c->r[0], s = c->r[1], n = c->r[2], put = 0;
    while (put < n) {
        u32 p = rd32(sb + SB_PPTR), e = rd32(sb + SB_EPPTR);
        if (p < e) {
            u32 k = e - p < n - put ? e - p : n - put;
            memcpy(GP(p), GP(s + put), k);
            wr32(sb + SB_PPTR, p + k);
            put += k;
            continue;
        }
        if (sb_overflow(sb, rd8(s + put)) == EOF_)
            break;
        put++;
    }
    c->r[0] = put;
}

void I_ZNSt15basic_streambufIcSt11char_traitsIcEE4syncEv(CPU *c) { sb_sync(c); }
void I_ZNSt15basic_streambufIcSt11char_traitsIcEE5imbueERKSt6locale(CPU *c) { sb_imbue(c); }
void I_ZNSt15basic_streambufIcSt11char_traitsIcEE5uflowEv(CPU *c) { sb_uflow_default(c); }
void I_ZNSt15basic_streambufIcSt11char_traitsIcEE6xsgetnEPci(CPU *c) { sb_xsgetn_default(c); }
void I_ZNSt15basic_streambufIcSt11char_traitsIcEE6xsputnEPKci(CPU *c) { sb_xsputn_default(c); }

static void strbuf_sync(u32 sb, u32 base, u32 i, u32 o)
{
    u32 mode = rd32(sb + SB_MODE), str = sb + SB_STRING;
    u32 endg = base + rt_string_len(str), endp = base + rt_string_cap(str);
    if (base != GA(rt_string_cstr(str))) {
        endg += i;
        i = 0;
        endp = endg;
    }
    if (mode & M_IN) {
        wr32(sb + SB_EBACK, base);
        wr32(sb + SB_GPTR, base + i);
        wr32(sb + SB_EGPTR, endg);
    }
    if (mode & M_OUT) {
        wr32(sb + SB_PBASE, base);
        wr32(sb + SB_PPTR, base + o);
        wr32(sb + SB_EPPTR, endp);
        if (!(mode & M_IN)) {
            wr32(sb + SB_EBACK, endg);
            wr32(sb + SB_GPTR, endg);
            wr32(sb + SB_EGPTR, endg);
        }
    }
}
static void strbuf_update_egptr(u32 sb)
{
    u32 p = rd32(sb + SB_PPTR);
    if (p && p > rd32(sb + SB_EGPTR)) {
        if (rd32(sb + SB_MODE) & M_IN) {
            wr32(sb + SB_EGPTR, p);
        } else {
            wr32(sb + SB_EBACK, p);
            wr32(sb + SB_GPTR, p);
            wr32(sb + SB_EGPTR, p);
        }
    }
}
static void strbuf_d1(CPU *c) { rt_string_dispose(c->r[0] + SB_STRING); }
static void strbuf_d0(CPU *c)
{
    strbuf_d1(c);
    free(GP(c->r[0]));
}
static void strbuf_underflow(CPU *c)
{
    u32 sb = c->r[0];
    if (rd32(sb + SB_MODE) & M_IN)
        strbuf_update_egptr(sb);
    u32 g = rd32(sb + SB_GPTR);
    c->r[0] = g < rd32(sb + SB_EGPTR) ? rd8(g) : EOF_;
}
static void strbuf_overflow(CPU *c)
{
    u32 sb = c->r[0], ch = c->r[1];
    if (!(rd32(sb + SB_MODE) & M_OUT)) {
        c->r[0] = EOF_;
        return;
    }
    if (ch == EOF_) {
        c->r[0] = 0;
        return;
    }
    u32 p = rd32(sb + SB_PPTR), e = rd32(sb + SB_EPPTR);
    if (p >= e) {
        u32 str = sb + SB_STRING, base = rd32(sb + SB_PBASE), cap = rt_string_cap(str);
        u32 used = base ? e - base : 0, gi = rd32(sb + SB_GPTR) - rd32(sb + SB_EBACK), po = base ? p - base : 0;
        u32 want = 2 * cap > 512 ? 2 * cap : 512;
        char *keep = malloc(used + 1);
        if (!keep)
            rt_fatal("out of memory (stringbuf)");
        if (used)
            memcpy(keep, GP(base), used);
        keep[used] = (char)ch;
        rt_string_fresh(str, keep, used + 1, want);
        free(keep);
        strbuf_sync(sb, GA(rt_string_cstr(str)), gi, po);
    } else {
        wr8(p, ch);
    }
    wr32(sb + SB_PPTR, rd32(sb + SB_PPTR) + 1);
    c->r[0] = ch & 0xff;
}
static void strbuf_pbackfail(CPU *c)
{
    u32 sb = c->r[0], ch = c->r[1], g = rd32(sb + SB_GPTR);
    if (g <= rd32(sb + SB_EBACK)) {
        c->r[0] = EOF_;
        return;
    }
    if (ch == EOF_ || (u8)ch == rd8(g - 1)) {
        wr32(sb + SB_GPTR, g - 1);
        c->r[0] = ch == EOF_ ? 0 : ch;
    } else if (rd32(sb + SB_MODE) & M_OUT) {
        wr32(sb + SB_GPTR, g - 1);
        wr8(g - 1, ch);
        c->r[0] = ch;
    } else {
        c->r[0] = EOF_;
    }
}
static void strbuf_showmanyc(CPU *c)
{
    u32 sb = c->r[0];
    if (!(rd32(sb + SB_MODE) & M_IN)) {
        c->r[0] = (u32)-1;
        return;
    }
    strbuf_update_egptr(sb);
    c->r[0] = rd32(sb + SB_EGPTR) - rd32(sb + SB_GPTR);
}
static s64 strbuf_seek(u32 sb, s64 off, u32 dir, u32 mode)
{
    u32 in = (rd32(sb + SB_MODE) & M_IN & mode) != 0, out = (rd32(sb + SB_MODE) & M_OUT & mode) != 0;
    u32 beg = in ? rd32(sb + SB_EBACK) : rd32(sb + SB_PBASE);
    if ((!in && !out) || (!beg && off))
        return -1;
    strbuf_update_egptr(sb);
    s64 gnew = off, pnew = off;
    if (dir == 1) {
        gnew += rd32(sb + SB_GPTR) - beg;
        pnew += rd32(sb + SB_PPTR) - beg;
    } else if (dir == 2) {
        gnew = pnew = off + (rd32(sb + SB_EGPTR) - beg);
    }
    s64 limit = rd32(sb + SB_EGPTR) - beg;
    if (in && (gnew < 0 || gnew > limit))
        return -1;
    if (out && (pnew < 0 || pnew > limit))
        return -1;
    if (in)
        wr32(sb + SB_GPTR, beg + (u32)gnew);
    if (out)
        wr32(sb + SB_PPTR, beg + (u32)pnew);
    return in ? gnew : pnew;
}
static void strbuf_seekoff(CPU *c)
{
    s64 off = (s64)((u64)c->r[2] | (u64)c->r[3] << 32);
    s64 r = strbuf_seek(c->r[1], off, arg_word(c, 4), arg_word(c, 5));
    memset(GP(c->r[0]), 0, POS_SIZE);
    memcpy(GP(c->r[0]), &r, 8);
}
static void strbuf_seekpos(CPU *c)
{
    s64 off = (s64)((u64)c->r[2] | (u64)c->r[3] << 32);
    s64 r = strbuf_seek(c->r[1], off, 0, arg_word(c, 2 + POS_SIZE / 4));
    memset(GP(c->r[0]), 0, POS_SIZE);
    memcpy(GP(c->r[0]), &r, 8);
}
static void strbuf_setbuf(CPU *c)
{
    rt_unimpl("std::basic_stringbuf::setbuf", c->r[14]);
}

void h_ZNSt15basic_stringbufIcSt11char_traitsIcESaIcEE7_M_syncEPcmm(u32 sb, u32 base, u32 i, u32 o)
{
    strbuf_sync(sb, base, i, o);
}
void h_ZNKSt15basic_stringbufIcSt11char_traitsIcESaIcEE3strEv(u32 out, u32 sb)
{
    u32 p = rd32(sb + SB_PPTR);
    if (p) {
        u32 base = rd32(sb + SB_PBASE), eg = rd32(sb + SB_EGPTR);
        u32 end = p > eg ? p : eg;
        rt_string_make(out, GP(base), end - base);
    } else {
        rt_string_copy(out, sb + SB_STRING);
    }
}

typedef struct { FILE *f; int writes; } HostFile;
static HostFile *hf_of(u32 fb) { return GP(rd32(fb + SB_FILE)); }
static void fb_d1(CPU *c)
{
    HostFile *h = hf_of(c->r[0]);
    if (h && h->f)
        fclose(h->f);
    free(h);
    wr32(c->r[0] + SB_FILE, 0);
}
static void fb_underflow(CPU *c)
{
    HostFile *h = hf_of(c->r[0]);
    int ch = h && h->f ? fgetc(h->f) : EOF;
    if (ch != EOF)
        ungetc(ch, h->f);
    c->r[0] = ch == EOF ? EOF_ : (u32)ch;
}
static void fb_uflow(CPU *c)
{
    HostFile *h = hf_of(c->r[0]);
    int ch = h && h->f ? fgetc(h->f) : EOF;
    c->r[0] = ch == EOF ? EOF_ : (u32)ch;
}
static void fb_xsgetn(CPU *c)
{
    HostFile *h = hf_of(c->r[0]);
    c->r[0] = h && h->f ? (u32)fread(GP(c->r[1]), 1, c->r[2], h->f) : 0;
}
static void fb_xsputn(CPU *c)
{
    HostFile *h = hf_of(c->r[0]);
    c->r[0] = h && h->f ? (u32)fwrite(GP(c->r[1]), 1, c->r[2], h->f) : 0;
}
static void fb_overflow(CPU *c)
{
    HostFile *h = hf_of(c->r[0]);
    u32 ch = c->r[1];
    if (ch == EOF_)
        c->r[0] = 0;
    else
        c->r[0] = h && h->f && fputc((int)ch, h->f) != EOF ? ch : EOF_;
}
static void fb_sync(CPU *c)
{
    HostFile *h = hf_of(c->r[0]);
    c->r[0] = h && h->f && fflush(h->f) ? (u32)-1 : 0;
}
static void fb_seekoff(CPU *c)
{
    HostFile *h = hf_of(c->r[1]);
    s64 off = (s64)((u64)c->r[2] | (u64)c->r[3] << 32), r = -1;
    u32 dir = arg_word(c, 4);
    if (h && h->f && !_fseeki64(h->f, off, dir == 0 ? SEEK_SET : dir == 1 ? SEEK_CUR : SEEK_END))
        r = _ftelli64(h->f);
    memset(GP(c->r[0]), 0, POS_SIZE);
    memcpy(GP(c->r[0]), &r, 8);
}
static void fb_seekpos(CPU *c)
{
    HostFile *h = hf_of(c->r[1]);
    s64 off = (s64)((u64)c->r[2] | (u64)c->r[3] << 32), r = -1;
    if (h && h->f && !_fseeki64(h->f, off, SEEK_SET))
        r = off;
    memset(GP(c->r[0]), 0, POS_SIZE);
    memcpy(GP(c->r[0]), &r, 8);
}

u32 h_ZNKSt13basic_filebufIcSt11char_traitsIcEE7is_openEv(u32 fb)
{
    HostFile *h = rd32(fb) == GA(&cls_vt_filebuf[2]) ? hf_of(fb) : NULL;
    return h && h->f;
}

static void fill_vtable(u32 *vt, RtBridge const *fn, const char *what)
{
    vt[0] = 0;
    vt[1] = 0;
    for (int i = 0; i < V_COUNT; i++)
        vt[2 + i] = rt_host_addr(fn[i], what);
}

typedef struct { u32 w[15]; } Vt3;
typedef struct { u32 w[10]; } Vt2;
static Vt3 vt_ss, vt_fs;
static Vt2 vt_iss, vt_oss;
static u32 vt_ios[5];
static u32 vtt_ss[10], vtt_iss[10], vtt_oss[10];
static Vt3 cvt_ss_istream, cvt_ss_ostream;
static Vt2 cvt_iss, cvt_oss;

static void ios_destroy(u32 ios)
{
    u32 words = rd32(ios + IOS_WORD);
    if (words && words != ios + IOS_LOCAL_WORD)
        free(GP(words));
    wr32(ios + IOS_WORD, ios + IOS_LOCAL_WORD);
}

static u32 complete_of(u32 p) { return p + rd32(rd32(p) - 8); }
static u32 streambuf_member(u32 obj)
{
    u32 vp = rd32(obj);
    if (vp == GA(&vt_ss.w[3]) || vp == GA(&vt_fs.w[3]))
        return obj + 0xc;
    if (vp == GA(&vt_iss.w[3]))
        return obj + 8;
    return obj + 4;
}
static void stream_destroy(u32 obj)
{
    u32 ios = ios_of(obj), sb = streambuf_member(obj);
    u32 a[1] = {sb};
    vcall(sb, V_D1, 1, a);
    ios_destroy(ios);
}
static void st_d1(CPU *c) { stream_destroy(c->r[0]); }
static void st_d0(CPU *c)
{
    stream_destroy(c->r[0]);
    free(GP(c->r[0]));
}
static void st_d1_top(CPU *c)
{
    c->r[0] = complete_of(c->r[0]);
    st_d1(c);
}
static void st_d0_top(CPU *c)
{
    c->r[0] = complete_of(c->r[0]);
    st_d0(c);
}
static void construction_only(CPU *c)
{
    rt_fatal("a stream destructor ran through a construction vtable (return address 0x%08x)", c->r[14]);
}
static void ios_d1(CPU *c) { ios_destroy(c->r[0]); }
static void ios_d0(CPU *c)
{
    ios_destroy(c->r[0]);
    free(GP(c->r[0]));
}

static void group(u32 *g, s32 vbase, s32 top, RtBridge d1, RtBridge d0, const char *what)
{
    g[0] = (u32)vbase;
    g[1] = (u32)top;
    g[2] = 0;
    g[3] = rt_host_addr(d1, what);
    g[4] = rt_host_addr(d0, what);
}

static void vtt_fill(u32 *vtt, u32 complete, u32 primary, u32 secondary, u32 ios)
{
    vtt[0] = complete;
    vtt[1] = primary;
    vtt[2] = primary;
    vtt[3] = ios;
    vtt[4] = secondary;
    vtt[5] = ios;
    vtt[6] = ios;
    vtt[7] = secondary;
    vtt[8] = secondary;
    vtt[9] = ios;
}

static int streams_ready;
static void streams_init(void)
{
    if (streams_ready)
        return;
    streams_ready = 1;
    static const RtBridge base[V_COUNT] = {sb_d1, sb_d0, sb_imbue, sb_setbuf, sb_seek_fail, sb_seek_fail, sb_sync,
                                           sb_showmanyc, sb_xsgetn_default, sb_eof, sb_uflow_default, sb_eof,
                                           sb_xsputn_default, sb_eof};
    static const RtBridge str[V_COUNT] = {strbuf_d1, strbuf_d0, sb_imbue, strbuf_setbuf, strbuf_seekoff,
                                          strbuf_seekpos, sb_sync, strbuf_showmanyc, sb_xsgetn_default,
                                          strbuf_underflow, sb_uflow_default, strbuf_pbackfail, sb_xsputn_default,
                                          strbuf_overflow};
    static const RtBridge file[V_COUNT] = {fb_d1, sb_d0, sb_imbue, sb_setbuf, fb_seekoff, fb_seekpos, fb_sync,
                                           sb_showmanyc, fb_xsgetn, fb_underflow, fb_uflow, sb_eof, fb_xsputn,
                                           fb_overflow};
    fill_vtable(cls_vt_streambuf, base, "std::basic_streambuf virtual");
    fill_vtable(cls_vt_stringbuf, str, "std::basic_stringbuf virtual");
    fill_vtable(cls_vt_filebuf, file, "std::basic_filebuf virtual");
    vt_ios[0] = vt_ios[1] = vt_ios[2] = 0;
    vt_ios[3] = rt_host_addr(ios_d1, "std::basic_ios::~basic_ios");
    vt_ios[4] = rt_host_addr(ios_d0, "std::basic_ios::~basic_ios");

    const char *w = "std::stream destructor";
    group(&vt_ss.w[0], 0x34, 0, st_d1, st_d0, w);
    group(&vt_ss.w[5], 0x2c, -8, st_d1_top, st_d0_top, w);
    group(&vt_ss.w[10], -0x34, -0x34, st_d1_top, st_d0_top, w);
    vt_fs = vt_ss;
    group(&vt_iss.w[0], 0x30, 0, st_d1, st_d0, w);
    group(&vt_iss.w[5], -0x30, -0x30, st_d1_top, st_d0_top, w);
    group(&vt_oss.w[0], 0x2c, 0, st_d1, st_d0, w);
    group(&vt_oss.w[5], -0x2c, -0x2c, st_d1_top, st_d0_top, w);

    const char *cw = "std::stream construction vtable";
    group(&cvt_ss_istream.w[0], 0x34, 0, construction_only, construction_only, cw);
    group(&cvt_ss_istream.w[5], 0x2c, -8, construction_only, construction_only, cw);
    group(&cvt_ss_istream.w[10], -0x34, -0x34, construction_only, construction_only, cw);
    group(&cvt_iss.w[0], 0x30, 0, construction_only, construction_only, cw);
    group(&cvt_iss.w[5], -0x30, -0x30, construction_only, construction_only, cw);
    group(&cvt_oss.w[0], 0x2c, 0, construction_only, construction_only, cw);
    group(&cvt_oss.w[5], -0x2c, -0x2c, construction_only, construction_only, cw);
    cvt_ss_ostream = cvt_ss_istream;
    vtt_fill(vtt_ss, GA(&vt_ss.w[3]), GA(&cvt_ss_istream.w[3]), GA(&cvt_ss_ostream.w[8]),
             GA(&cvt_ss_istream.w[13]));
    vtt_fill(vtt_iss, GA(&vt_iss.w[3]), GA(&cvt_iss.w[3]), GA(&cvt_iss.w[3]), GA(&cvt_iss.w[8]));
    vtt_fill(vtt_oss, GA(&vt_oss.w[3]), GA(&cvt_oss.w[3]), GA(&cvt_oss.w[3]), GA(&cvt_oss.w[8]));

    locale_impl[0] = 1;
    ctype_facet[6] = rt_rune_table();
}

u32 cxx_stream_data_import(const char *name)
{
    static const struct { const char *name; void *p; } t[] = {
        {"__ZTVSt15basic_streambufIcSt11char_traitsIcEE", cls_vt_streambuf},
        {"__ZTVSt15basic_stringbufIcSt11char_traitsIcESaIcEE", cls_vt_stringbuf},
        {"__ZTVSt9basic_iosIcSt11char_traitsIcEE", vt_ios},
        {"__ZTVSt18basic_stringstreamIcSt11char_traitsIcESaIcEE", &vt_ss},
        {"__ZTVSt19basic_istringstreamIcSt11char_traitsIcESaIcEE", &vt_iss},
        {"__ZTVSt19basic_ostringstreamIcSt11char_traitsIcESaIcEE", &vt_oss},
        {"__ZTTSt18basic_stringstreamIcSt11char_traitsIcESaIcEE", vtt_ss},
        {"__ZTTSt19basic_istringstreamIcSt11char_traitsIcESaIcEE", vtt_iss},
        {"__ZTTSt19basic_ostringstreamIcSt11char_traitsIcESaIcEE", vtt_oss},
    };
    for (size_t i = 0; i < sizeof t / sizeof *t; i++)
        if (!strcmp(name, t[i].name)) {
            streams_init();
            return GA(t[i].p);
        }
    return 0;
}

u32 h_ZNSt8ios_baseC2Ev(u32 ios)
{
    streams_init();
    wr32(ios, GA(&vt_ios[3]));
    wr32(ios + IOS_CALLBACKS, 0);
    memset(GP(ios + IOS_WORD_ZERO), 0, 8);
    memset(GP(ios + IOS_LOCAL_WORD), 0, 64);
    wr32(ios + IOS_WORD_SIZE, 8);
    wr32(ios + IOS_WORD, ios + IOS_LOCAL_WORD);
    wr32(ios + IOS_LOCALE, GA(locale_impl));
    return ios;
}
u32 h_ZNSt8ios_baseD2Ev(u32 ios)
{
    ios_destroy(ios);
    return ios;
}
void h_ZNSt9basic_iosIcSt11char_traitsIcEE4initEPSt15basic_streambufIcS1_E(u32 ios, u32 sb)
{
    wr32(ios + IOS_PREC, 6);
    wr32(ios + IOS_WIDTH, 0);
    wr32(ios + IOS_FLAGS, F_SKIPWS | F_DEC);
    wr32(ios + IOS_LOCALE, GA(locale_impl));
    wr32(ios + IOS_TIE, 0);
    wr8(ios + IOS_FILL, 0);
    wr8(ios + IOS_FILL_INIT, 0);
    wr32(ios + IOS_SB, sb);
    wr32(ios + IOS_CTYPE, GA(ctype_facet));
    wr32(ios + IOS_NUMPUT, GA(num_facet));
    wr32(ios + IOS_NUMGET, GA(num_facet));
    wr32(ios + IOS_EXC, 0);
    wr32(ios + IOS_STATE, sb ? 0 : S_BAD);
}
void h_ZNSt9basic_iosIcSt11char_traitsIcEE5clearESt12_Ios_Iostate(u32 ios, u32 st) { ios_set_state(ios, st); }
u32 h_ZNKSt9basic_iosIcSt11char_traitsIcEE5widenEc(u32 ios, u32 ch)
{
    (void)ios;
    return ch & 0xff;
}
u32 h_ZNSt6localeC1Ev(u32 loc)
{
    streams_init();
    wr32(loc, GA(locale_impl));
    return loc;
}
u32 h_ZNSt6localeC1ERKS_(u32 loc, u32 other)
{
    wr32(loc, rd32(other));
    return loc;
}
u32 h_ZNSt6localeD1Ev(u32 loc) { return loc; }
u32 h_ZSt9use_facetISt5ctypeIcEERKT_RKSt6locale(u32 loc)
{
    (void)loc;
    streams_init();
    return GA(ctype_facet);
}

static char fill_char(u32 ios) { return rd8(ios + IOS_FILL_INIT) ? (char)rd8(ios + IOS_FILL) : ' '; }
static void pad(u32 sb, char f, u32 n)
{
    for (u32 i = 0; i < n; i++)
        if (sb_overflow(sb, (u8)f) == EOF_)
            return;
}
static void write_field(u32 os, const char *t, u32 n)
{
    u32 ios = ios_of(os), sb = rd32(ios + IOS_SB), w = rd32(ios + IOS_WIDTH);
    if (state(os) || !sb) {
        add_state(os, S_FAIL);
        return;
    }
    u32 left = rd32(ios + IOS_FLAGS) & F_LEFT;
    char f = fill_char(ios);
    wr32(ios + IOS_WIDTH, 0);
    if (w > n && !left)
        pad(sb, f, w - n);
    if (n && sb_xsputn(sb, GA(t), n) != n) {
        add_state(os, S_BAD);
        return;
    }
    if (w > n && left)
        pad(sb, f, w - n);
}
u32 h_ZSt16__ostream_insertIcSt11char_traitsIcEERSt13basic_ostreamIT_T0_ES6_PKS3_i(u32 os, u32 s, u32 n)
{
    write_field(os, GP(s), n);
    return os;
}
static void put_int(u32 os, s64 v, int is_signed)
{
    u32 fl = rd32(ios_of(os) + IOS_FLAGS);
    char t[48];
    if (fl & (F_HEX | F_OCT)) {
        u64 u = is_signed ? (u64)v : (u64)(u32)v;
        snprintf(t, sizeof t, fl & F_HEX ? (fl & F_UPPERCASE ? "%s%llX" : "%s%llx") : "%s%llo",
                 fl & F_SHOWBASE ? (fl & F_HEX ? (fl & F_UPPERCASE ? "0X" : "0x") : "0") : "", (unsigned long long)u);
    } else if (is_signed) {
        snprintf(t, sizeof t, fl & F_SHOWPOS ? "%+lld" : "%lld", (long long)v);
    } else {
        snprintf(t, sizeof t, "%llu", (unsigned long long)(u32)v);
    }
    write_field(os, t, (u32)strlen(t));
}
u32 h_ZNSolsEi(u32 os, u32 v) { put_int(os, (s32)v, 1); return os; }
u32 h_ZNSo9_M_insertImEERSoT_(u32 os, u32 v) { put_int(os, v, 0); return os; }
u32 h_ZNSo9_M_insertIdEERSoT_(u32 os, double v)
{
    u32 ios = ios_of(os), fl = rd32(ios + IOS_FLAGS);
    int prec = (int)rd32(ios + IOS_PREC);
    char fmt[16], t[512];
    u32 field = fl & (F_FIXED | F_SCIENTIFIC);
    char conv = field == F_FIXED ? 'f' : field == F_SCIENTIFIC ? 'e' : field ? 'a' : 'g';
    if (fl & F_UPPERCASE)
        conv = (char)(conv - 32);
    if (!field && prec == 0)
        prec = 1;
    snprintf(fmt, sizeof fmt, "%%%s%s.*%c", fl & F_SHOWPOS ? "+" : "", fl & F_SHOWPOINT ? "#" : "", conv);
    snprintf(t, sizeof t, fmt, prec, v);
    write_field(os, t, (u32)strlen(t));
    return os;
}

static int is_space(u32 ch) { return ch == ' ' || (ch >= 9 && ch <= 13); }
static int sentry_ok(u32 is, int noskip)
{
    u32 ios = ios_of(is), sb = rd32(ios + IOS_SB);
    if (state(is)) {
        add_state(is, S_FAIL);
        return 0;
    }
    if (!noskip && (rd32(ios + IOS_FLAGS) & F_SKIPWS)) {
        u32 ch;
        while ((ch = sgetc(sb)) != EOF_ && is_space(ch))
            sbumpc(sb);
        if (ch == EOF_)
            add_state(is, S_EOF | S_FAIL);
    }
    return state(is) == 0;
}
u32 h_ZNSi6sentryC1ERSib(u32 sentry, u32 is, u32 noskip)
{
    wr8(sentry, sentry_ok(is, (u8)noskip));
    return sentry;
}
static u32 token(u32 is, char *t, u32 max, const char *set)
{
    u32 n = 0;
    if (!sentry_ok(is, 0))
        return 0;
    u32 sb = sb_of(is), ch;
    while ((ch = sgetc(sb)) != EOF_ && strchr(set, (int)ch) && n < max - 1) {
        t[n++] = (char)ch;
        sbumpc(sb);
    }
    if (ch == EOF_)
        add_state(is, S_EOF);
    t[n] = 0;
    return n;
}
u32 h_ZNSirsERi(u32 is, u32 out)
{
    char t[64], *e;
    if (!token(is, t, sizeof t, "+-0123456789")) {
        add_state(is, S_FAIL);
        return is;
    }
    long v = strtol(t, &e, 10);
    if (*e)
        add_state(is, S_FAIL);
    else
        wr32(out, (u32)v);
    return is;
}
u32 h_ZNSi10_M_extractIfEERSiRT_(u32 is, u32 out)
{
    char t[96], *e;
    if (!token(is, t, sizeof t, "+-0123456789.eEinfINFaAxX")) {
        add_state(is, S_FAIL);
        return is;
    }
    float v = strtof(t, &e);
    if (*e)
        add_state(is, S_FAIL);
    else
        memcpy(GP(out), &v, 4);
    return is;
}
u32 h_ZStrsIcSt11char_traitsIcESaIcEERSt13basic_istreamIT_T0_ES7_RSbIS4_S5_T1_E(u32 is, u32 str)
{
    Buf b = {0};
    if (sentry_ok(is, 0)) {
        u32 ios = ios_of(is), sb = rd32(ios + IOS_SB), w = rd32(ios + IOS_WIDTH), ch;
        u32 max = (s32)w > 0 ? w : 0x3FFFFFFCu;
        while (b.n < max && (ch = sgetc(sb)) != EOF_ && !is_space(ch)) {
            char k = (char)ch;
            buf_put(&b, &k, 1);
            sbumpc(sb);
        }
        if (sgetc(sb) == EOF_)
            add_state(is, S_EOF);
        wr32(ios + IOS_WIDTH, 0);
    }
    if (!b.n)
        add_state(is, S_FAIL);
    h_ZNSs6assignEPKcm(str, GA(b.p ? b.p : ""), b.n);
    buf_free(&b);
    return is;
}
u32 h_ZNSi4readEPci(u32 is, u32 dst, u32 n)
{
    u32 got = 0;
    if (sentry_ok(is, 1))
        got = sb_xsgetn(sb_of(is), dst, n);
    wr32(is + 4, got);
    if (got < n)
        add_state(is, S_EOF | S_FAIL);
    return is;
}
u32 h_ZNSi5seekgExSt12_Ios_Seekdir(u32 is, u64 off, u32 dir)
{
    u32 ios = ios_of(is);
    wr32(ios + IOS_STATE, state(is) & ~(u32)S_EOF);
    if (!state(is) && sb_seekoff(rd32(ios + IOS_SB), (s64)off, dir, M_IN) == -1)
        add_state(is, S_FAIL);
    return is;
}
void h_ZNSi5tellgEv(u32 out, u32 is)
{
    s64 at = state(is) ? -1 : sb_seekoff(sb_of(is), 0, 1, M_IN);
    memset(GP(out), 0, POS_SIZE);
    memcpy(GP(out), &at, 8);
}

void I_ZNSiD1Ev(CPU *c) { ios_destroy(ios_of(c->r[0])); }
void I_ZNSiD0Ev(CPU *c)
{
    u32 self = c->r[0];
    ios_destroy(ios_of(self));
    free(GP(self));
}
void I_ZTv0_n12_NSiD1Ev(CPU *c)
{
    c->r[0] += rd32(rd32(c->r[0]) - 12);
    u32 a[1] = {c->r[0]};
    vcall(c->r[0], 0, 1, a);
}
void I_ZTv0_n12_NSiD0Ev(CPU *c)
{
    c->r[0] += rd32(rd32(c->r[0]) - 12);
    u32 a[1] = {c->r[0]};
    vcall(c->r[0], 1, 1, a);
}

static void stream_build(u32 obj, u32 vt_primary, u32 vt_second, u32 vt_iosp, u32 sb, u32 ios, const u32 *sbvt,
                         u32 mode)
{
    streams_init();
    h_ZNSt8ios_baseC2Ev(ios);
    memset(GP(sb), 0, STRINGBUF_SIZE);
    wr32(sb, GA(&sbvt[2]));
    wr32(sb + SB_LOCALE, GA(locale_impl));
    wr32(sb + SB_MODE, mode);
    wr32(obj, vt_primary);
    wr32(obj + 4, 0);
    if (vt_second)
        wr32(obj + 8, vt_second);
    wr32(ios, vt_iosp);
    h_ZNSt9basic_iosIcSt11char_traitsIcEE4initEPSt15basic_streambufIcS1_E(ios, sb);
}
u32 h_ZNSt18basic_stringstreamIcSt11char_traitsIcESaIcEEC1ESt13_Ios_Openmode(u32 self, u32 mode)
{
    streams_init();
    stream_build(self, GA(&vt_ss.w[3]), GA(&vt_ss.w[8]), GA(&vt_ss.w[13]), self + 0xc, self + 0x34, cls_vt_stringbuf,
                 mode);
    rt_string_make(self + 0xc + SB_STRING, "", 0);
    strbuf_sync(self + 0xc, GA(rt_string_cstr(self + 0xc + SB_STRING)), 0, 0);
    return self;
}
u32 h_ZNSt18basic_stringstreamIcSt11char_traitsIcESaIcEED1Ev(u32 self)
{
    stream_destroy(self);
    return self;
}

static FILE *open_file(HostFile *h, const char *guest, u32 mode)
{
    char host[1024];
    const char *m = (mode & M_APP) ? "ab" : (mode & M_IN) && (mode & M_OUT) ? ((mode & M_TRUNC) ? "w+b" : "r+b")
                  : (mode & M_OUT) ? "wb" : "rb";
    h->writes = strcmp(m, "rb") != 0;
    FILE *f = fopen(rt_host_path(guest, host, sizeof host), m);
    if (rt_trace)
        rt_log("[stream] open %s (%s): %s\n", guest, m, f ? "ok" : "failed");
    return f;
}
u32 h_ZNSt13basic_fstreamIcSt11char_traitsIcEEC1Ev(u32 self)
{
    streams_init();
    stream_build(self, GA(&vt_fs.w[3]), GA(&vt_fs.w[8]), GA(&vt_fs.w[13]), self + 0xc, self + 0x34, cls_vt_filebuf,
                 M_IN | M_OUT);
    HostFile *h = calloc(1, sizeof *h);
    if (!h)
        rt_fatal("out of memory (fstream)");
    wr32(self + 0xc + SB_FILE, GA(h));
    return self;
}
u32 h_ZNSt13basic_fstreamIcSt11char_traitsIcEED1Ev(u32 self)
{
    stream_destroy(self);
    return self;
}
void h_ZNSt13basic_fstreamIcSt11char_traitsIcEE4openEPKcSt13_Ios_Openmode(u32 self, u32 path, u32 mode)
{
    HostFile *h = hf_of(self + 0xc);
    if (!h || h->f) {
        add_state(self, S_FAIL);
        return;
    }
    wr32(self + 0xc + SB_MODE, mode);
    h->f = open_file(h, GP(path), mode);
    if (!h->f) {
        add_state(self, S_FAIL);
        return;
    }
    ios_set_state(ios_of(self), 0);
    if (mode & M_ATE)
        fseek(h->f, 0, SEEK_END);
}
void h_ZNSt13basic_fstreamIcSt11char_traitsIcEE5closeEv(u32 self)
{
    HostFile *h = hf_of(self + 0xc);
    if (!h || !h->f) {
        add_state(self, S_FAIL);
        return;
    }
    if (fclose(h->f))
        add_state(self, S_FAIL);
    h->f = NULL;
}
