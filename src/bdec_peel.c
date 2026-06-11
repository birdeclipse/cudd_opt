#include "bdec_peel.h"
#include <stdlib.h>

int BdecPeelConstants(DdManager *dd, DdNode **F, BdecResult *r) {
    int count = 0, changed = 1;
    while (changed) {
        changed = 0;
        int *sup = NULL;
        int n = Cudd_SupportIndices(dd, *F, &sup);
        if (n < 0) return -1;
        for (int i = 0; i < n; i++) {
            DdNode *x = Cudd_bddIthVar(dd, sup[i]);
            DdNode *lit = NULL;
            if (Cudd_bddLeq(dd, *F, x))                lit = x;
            else if (Cudd_bddLeq(dd, *F, Cudd_Not(x))) lit = Cudd_Not(x);
            if (!lit) continue;
            DdNode *nf = Cudd_Cofactor(dd, *F, lit);
            if (!nf) { free(sup); return -1; }
            Cudd_Ref(nf);
            if (Bdec_ResultAdd(r, lit, 0) != 0) {
                Cudd_RecursiveDeref(dd, nf); free(sup); return -1;
            }
            r->c[r->n - 1].pattern = BDEC_PAT_CONST;
            Cudd_RecursiveDeref(dd, *F);
            *F = nf;
            count++; changed = 1;
        }
        free(sup);
    }
    return count;
}

/* Try to peel a forced relation between support vars xi and yj.
   If F => (x<->y), emit x<->y and substitute y:=x; if F => (x^y), emit
   x^y and substitute y:=!x. try_eq/try_neq gate the (expensive)
   containment tests from the caller's signature pruning. Returns 1 if
   peeled (constraint appended, *F replaced), 0 if no relation, -1 on
   CUDD failure (*F unchanged). */
static int PeelTryPair(DdManager *dd, DdNode **F, BdecResult *r,
                       int xi, int yj, int try_eq, int try_neq) {
    DdNode *x = Cudd_bddIthVar(dd, xi);
    DdNode *y = Cudd_bddIthVar(dd, yj);
    DdNode *rel = NULL;             /* peeled constraint, ref'd */
    DdNode *sub = NULL;             /* substituted for y in F */
    BdecPattern pat = BDEC_PAT_NONE;
    if (try_eq) {
        DdNode *xnor = Cudd_bddXnor(dd, x, y);
        if (!xnor) return -1;
        Cudd_Ref(xnor);
        if (Cudd_bddLeq(dd, *F, xnor)) {
            rel = xnor; pat = BDEC_PAT_EQ; sub = x;
        } else Cudd_RecursiveDeref(dd, xnor);
    }
    if (!rel && try_neq) {
        DdNode *xor_ = Cudd_bddXor(dd, x, y);
        if (!xor_) return -1;
        Cudd_Ref(xor_);
        if (Cudd_bddLeq(dd, *F, xor_)) {
            rel = xor_; pat = BDEC_PAT_NEQ; sub = Cudd_Not(x);
        } else Cudd_RecursiveDeref(dd, xor_);
    }
    if (!rel) return 0;
    DdNode *nf = Cudd_bddCompose(dd, *F, sub, yj);
    if (!nf) { Cudd_RecursiveDeref(dd, rel); return -1; }
    Cudd_Ref(nf);
    if (Bdec_ResultAdd(r, rel, 0) != 0) {
        Cudd_RecursiveDeref(dd, rel);
        Cudd_RecursiveDeref(dd, nf);
        return -1;
    }
    r->c[r->n - 1].pattern = pat;
    Cudd_RecursiveDeref(dd, rel);   /* Add took its own ref */
    Cudd_RecursiveDeref(dd, *F);
    *F = nf;
    return 1;
}

int BdecPeelEquivalences(DdManager *dd, DdNode **F, BdecResult *r) {
    int count = 0, changed = 1;
    int nv = Cudd_ReadSize(dd);
    while (changed) {
        changed = 0;
        int *sup = NULL;
        int n = Cudd_SupportIndices(dd, *F, &sup);
        if (n < 0) return -1;
        if (n < 2) { free(sup); break; }
        /* Signature pruning: sig[i] = |F & xi| (minterms over nv vars).
           F => (x<->y) forces sig[x]==sig[y]; F => (x^y) forces
           sig[x]+sig[y]==|F|. Counts are dyadic, exact in double. */
        double *sig = malloc(n * sizeof(double));
        if (!sig) { free(sup); return -1; }
        double total = Cudd_CountMinterm(dd, *F, nv);
        for (int i = 0; i < n; i++) {
            DdNode *fx = Cudd_bddAnd(dd, *F, Cudd_bddIthVar(dd, sup[i]));
            if (!fx) { free(sig); free(sup); return -1; }
            Cudd_Ref(fx);
            sig[i] = Cudd_CountMinterm(dd, fx, nv);
            Cudd_RecursiveDeref(dd, fx);
        }
        for (int i = 0; i < n && !changed; i++) {
            for (int j = i + 1; j < n && !changed; j++) {
                int hit = PeelTryPair(dd, F, r, sup[i], sup[j],
                                      sig[i] == sig[j],
                                      sig[i] + sig[j] == total);
                if (hit < 0) { free(sig); free(sup); return -1; }
                if (hit) { count++; changed = 1; }
            }
        }
        free(sig); free(sup);
    }
    return count;
}
int BdecPeelDetermined(DdManager *dd, DdNode **F, BdecResult *r) {
    (void)dd; (void)F; (void)r; return 0;
}
int BdecPeelFixpoint(DdManager *dd, DdNode **F, BdecResult *r) {
    (void)dd; (void)F; (void)r; return 0;
}
