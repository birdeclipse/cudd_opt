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

/* Stubs: implemented in later tasks. */
int BdecPeelEquivalences(DdManager *dd, DdNode **F, BdecResult *r) {
    (void)dd; (void)F; (void)r; return 0;
}
int BdecPeelDetermined(DdManager *dd, DdNode **F, BdecResult *r) {
    (void)dd; (void)F; (void)r; return 0;
}
int BdecPeelFixpoint(DdManager *dd, DdNode **F, BdecResult *r) {
    (void)dd; (void)F; (void)r; return 0;
}
