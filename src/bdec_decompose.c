#include "bdec.h"
#include "bdec_peel.h"
#include "bdec_bidec.h"
#include "bdec_pattern.h"

BdecResult *Bdec_Decompose(DdManager *dd, DdNode *F, const BdecOptions *opt) {
    BdecOptions def;
    if (!opt) { Bdec_DefaultOptions(&def); opt = &def; }
    BdecResult *r = Bdec_ResultNew(dd);
    if (!r) return NULL;

    if (opt->timeout_ms)
        Cudd_SetTimeLimit(dd, (unsigned long)opt->timeout_ms);

    DdNode *f = F;
    Cudd_Ref(f);

    int failed = 0;
    if (BdecPeelFixpoint(dd, &f, r) < 0) failed = 1;
    if (!failed && f != Cudd_ReadOne(dd)) {
        if (BdecBidecompose(dd, f, r, opt, 0) != 0) failed = 1;
    }
    Cudd_RecursiveDeref(dd, f);

    if (failed) {
        /* Unrecoverable failure (timeout/memout): fall back to whole-F
           residual to keep the exactness contract. A peel -1 actually
           leaves peels∧f == F intact (each step preserves it), but the
           full reset is trivially provable and the failure path is
           cold — keep it simple. SetResidual derefs any partial bidec
           residual for us. */
        for (int i = 0; i < r->n; i++)
            Cudd_RecursiveDeref(dd, r->c[i].bdd);
        r->n = 0;
        Bdec_ResultSetResidual(r, F);
    }

    if (opt->timeout_ms) Cudd_UnsetTimeLimit(dd);

    if (opt->enable_pattern) BdecRecognizeAll(dd, r);

    Bdec_Verify(r, F);
    return r;
}
