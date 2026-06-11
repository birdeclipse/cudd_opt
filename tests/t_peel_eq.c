#include "t_util.h"
#include "bdec_peel.h"
#include <stdlib.h>

int main(void) {
    DdManager *dd = Cudd_Init(0, 0, CUDD_UNIQUE_SLOTS, CUDD_CACHE_SLOTS, 0);
    DdNode *a = Cudd_bddIthVar(dd, 0), *b = Cudd_bddIthVar(dd, 1),
           *c = Cudd_bddIthVar(dd, 2), *e = Cudd_bddIthVar(dd, 3);
    /* F = (a<->b) & (c^e) & (a|c)  : forces a==b and c!=e */
    DdNode *eq = Cudd_bddXnor(dd, a, b); CHECK(eq); Cudd_Ref(eq);
    DdNode *ne = Cudd_bddXor(dd, c, e);  CHECK(ne); Cudd_Ref(ne);
    DdNode *or1 = Cudd_bddOr(dd, a, c);  CHECK(or1); Cudd_Ref(or1);
    DdNode *t = Cudd_bddAnd(dd, eq, ne); CHECK(t); Cudd_Ref(t);
    DdNode *F = Cudd_bddAnd(dd, t, or1); CHECK(F); Cudd_Ref(F);
    Cudd_RecursiveDeref(dd, eq); Cudd_RecursiveDeref(dd, ne);
    Cudd_RecursiveDeref(dd, or1); Cudd_RecursiveDeref(dd, t);

    DdNode *F0 = F; Cudd_Ref(F0);
    BdecResult *r = Bdec_ResultNew(dd);
    int k = BdecPeelEquivalences(dd, &F, r);
    CHECK(k == 2);
    int npat_eq = 0, npat_neq = 0;
    for (int i = 0; i < r->n; i++) {
        if (r->c[i].pattern == BDEC_PAT_EQ) npat_eq++;
        if (r->c[i].pattern == BDEC_PAT_NEQ) npat_neq++;
    }
    CHECK(npat_eq == 1 && npat_neq == 1);
    /* reduced F must not mention b or e anymore */
    int *sup = NULL;
    int ns = Cudd_SupportIndices(dd, F, &sup);
    for (int i = 0; i < ns; i++) CHECK(sup[i] != 1 && sup[i] != 3);
    free(sup);
    /* exactness: peeled ∧ reduced == original */
    CHECK(Bdec_ResultSetResidual(r, F) == 0);   /* park reduced F for verify */
    CHECK(Bdec_Verify(r, F0) == 1);

    Bdec_ResultFree(r);
    Cudd_RecursiveDeref(dd, F); Cudd_RecursiveDeref(dd, F0);
    CHECK(Cudd_CheckZeroRef(dd) == 0);
    Cudd_Quit(dd);
    printf("ok\n");
    return 0;
}
