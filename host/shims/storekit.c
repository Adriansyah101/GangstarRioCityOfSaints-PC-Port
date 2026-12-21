#include <string.h>
#include "compat.h"

#include "ns.h"
#include "ns_internal.h"

#define SK_OBSERVERS 8

typedef struct { u32 isa; u32 n; u32 obs[SK_OBSERVERS]; } Queue;
#define QU(o) ((Queue *)GP(o))
static id queue_obj;

static void sk_default(CPU *c) { ret_i(c, ns_singleton(&queue_obj, "SKPaymentQueue", sizeof(Queue))); }
static void sk_addObserver(CPU *c)
{
    Queue *q = QU(SELF);
    for (u32 i = 0; i < q->n; i++)
        if (q->obs[i] == ARG(0))
            return;
    if (q->n == SK_OBSERVERS) {
        rt_unimpl("SKPaymentQueue: more than 8 transaction observers", c->r[14]);
        return;
    }
    q->obs[q->n++] = ARG(0);
}
static void sk_removeObserver(CPU *c)
{
    Queue *q = QU(SELF);
    for (u32 i = 0; i < q->n; i++)
        if (q->obs[i] == ARG(0)) {
            memmove(&q->obs[i], &q->obs[i + 1], (q->n - i - 1) * sizeof *q->obs);
            q->n--;
            return;
        }
}

static void sk_restore(CPU *c)
{
    rt_log("[storekit] restoreCompletedTransactions: offline, fails with SKErrorDomain 0\n");
    ns_perform_here(SELF, "rtRestoreFailed", 0, 0);
}
static void sk_restoreFailed(CPU *c)
{
    Queue *q = QU(SELF);
    id err = ns_error("SKErrorDomain", 0);
    for (u32 i = 0; i < q->n; i++)
        if (objc_responds(q->obs[i], "paymentQueue:restoreCompletedTransactionsFailedWithError:"))
            msg2(q->obs[i], "paymentQueue:restoreCompletedTransactionsFailedWithError:", SELF, err);
}

void sk_init(void)
{
    static const NsMethod queue[] = {
        {"defaultQueue", sk_default, 1}, {"canMakePayments", ret_zero, 1},
        {"addTransactionObserver:", sk_addObserver, 0}, {"removeTransactionObserver:", sk_removeObserver, 0},
        {"restoreCompletedTransactions", sk_restore, 0},
        {"rtRestoreFailed", sk_restoreFailed, 0}, {NULL, NULL, 0}};
    ns_methods("SKPaymentQueue", queue);
}
