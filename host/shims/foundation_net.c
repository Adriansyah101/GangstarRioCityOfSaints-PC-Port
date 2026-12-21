#include <stdio.h>
#include <string.h>
#include "compat.h"

#include "ns.h"
#include "ns_internal.h"

#define URL_ERR_OFFLINE (-1009)

typedef struct { u32 isa; u32 url, method, body, headers; } Req;
#define RQ(o) ((Req *)GP(o))

static void rq_alloc(CPU *c) { ret_i(c, ns_alloc(SELF, sizeof(Req))); }
static void rq_initWithURL(CPU *c)
{
    set_obj(SELF, 1, ARG(0));
    set_obj(SELF, 2, ns_string("GET"));
}
static void rq_withURL(CPU *c)
{
    id r = ns_alloc(SELF, sizeof(Req));
    W(r, 1) = objc_retain(ARG(0));
    W(r, 2) = objc_retain(ns_string("GET"));
    ret_i(c, objc_autorelease(r));
}
static void rq_URL(CPU *c) { ret_i(c, RQ(SELF)->url); }
static void rq_method(CPU *c) { ret_i(c, RQ(SELF)->method); }
static void rq_body(CPU *c) { ret_i(c, RQ(SELF)->body); }
static void rq_headers(CPU *c) { ret_i(c, RQ(SELF)->headers); }
static void rq_setMethod(CPU *c) { set_copy(SELF, 2, ARG(0)); }
static void rq_setBody(CPU *c) { set_copy(SELF, 3, ARG(0)); }
static void rq_setHeader(CPU *c)
{
    if (!ARG(1))
        return;
    if (!RQ(SELF)->headers)
        RQ(SELF)->headers = ns_dict_new();
    ns_dict_set(RQ(SELF)->headers, ARG(1), ARG(0));
}
static void rq_dealloc(CPU *c)
{
    for (int i = 1; i <= 4; i++)
        objc_release(W(SELF, i));
    objc_free_instance(SELF);
}

typedef struct { u32 isa; u32 request, delegate, done; } Conn;
#define CN(o) ((Conn *)GP(o))

static void cn_alloc(CPU *c) { ret_i(c, ns_alloc(SELF, sizeof(Conn))); }

static void cn_initWithRequest(CPU *c)
{
    set_obj(SELF, 1, ARG(0));
    set_obj(SELF, 2, ARG(1));
    id url = ARG(0) ? RQ(ARG(0))->url : 0;
    id method = ARG(0) ? RQ(ARG(0))->method : 0;
    rt_log("[net] %s %s: offline, fails with NSURLErrorDomain %d\n", method ? ns_utf8(method) : "GET",
           url ? ns_utf8(msg0(url, "absoluteString")) : "(no URL)", URL_ERR_OFFLINE);
    ns_perform_here(SELF, "rtFailOffline", 0, 0);
}
static void cn_failOffline(CPU *c)
{
    Conn *k = CN(SELF);
    if (k->done)
        return;
    k->done = 1;
    id d = k->delegate;
    if (d && objc_responds(d, "connection:didFailWithError:"))
        msg2(d, "connection:didFailWithError:", SELF, ns_error("NSURLErrorDomain", URL_ERR_OFFLINE));
    k->delegate = 0;
    objc_release(d);
}
static void cn_cancel(CPU *c)
{
    Conn *k = CN(SELF);
    k->done = 1;
    id d = k->delegate;
    k->delegate = 0;
    objc_release(d);
}
static void cn_dealloc(CPU *c)
{
    objc_release(CN(SELF)->request);
    objc_release(CN(SELF)->delegate);
    objc_free_instance(SELF);
}

void ns_init_net(void)
{
    static const NsMethod req[] = {
        {"alloc", rq_alloc, 1}, {"allocWithZone:", rq_alloc, 1}, {"requestWithURL:", rq_withURL, 1},
        {"requestWithURL:cachePolicy:timeoutInterval:", rq_withURL, 1}, {"initWithURL:", rq_initWithURL, 0},
        {"initWithURL:cachePolicy:timeoutInterval:", rq_initWithURL, 0}, {"URL", rq_URL, 0},
        {"HTTPMethod", rq_method, 0}, {"HTTPBody", rq_body, 0}, {"allHTTPHeaderFields", rq_headers, 0},
        {"setHTTPMethod:", rq_setMethod, 0}, {"setHTTPBody:", rq_setBody, 0},
        {"setValue:forHTTPHeaderField:", rq_setHeader, 0}, {"dealloc", rq_dealloc, 0}, {NULL, NULL, 0}};
    ns_methods("NSURLRequest", req);

    static const NsMethod conn[] = {
        {"alloc", cn_alloc, 1}, {"allocWithZone:", cn_alloc, 1}, {"initWithRequest:delegate:", cn_initWithRequest, 0},
        {"rtFailOffline", cn_failOffline, 0}, {"cancel", cn_cancel, 0}, {"dealloc", cn_dealloc, 0},
        {NULL, NULL, 0}};
    ns_methods("NSURLConnection", conn);
}
