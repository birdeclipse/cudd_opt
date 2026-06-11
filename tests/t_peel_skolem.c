#include "t_util.h"
#include "bdec_peel.h"
#include <stdlib.h>

int main(void) {
    DdManager *dd = Cudd_Init(0, 0, CUDD_UNIQUE_SLOTS, CUDD_CACHE_SLOTS, 0);
    DdNode *a = Cudd_bddIthVar(dd, 0), *b = Cudd_bddIthVar(dd, 1),
           *z = Cudd_bddIthVar(dd, 2), *w = Cudd_bddIthVar(dd, 3);
    /* F = (z <-> (a&b)) & (a|b|w) : z determined by a,b; w not determined */
    DdNode *ab = Cudd_bddAnd(dd, a, b); CHECK(ab); Cudd_Ref(ab);
    DdNode *def = Cudd_bddXnor(dd, z, ab); CHECK(def); Cudd_Ref(def);
    DdNode *t = Cudd_bddOr(dd, a, b); CHECK(t); Cudd_Ref(t);
    DdNode *t2 = Cudd_bddOr(dd, t, w); CHECK(t2); Cudd_Ref(t2);
    DdNode *F = Cudd_bddAnd(dd, def, t2); CHECK(F); Cudd_Ref(F);
    Cudd_RecursiveDeref(dd, ab); Cudd_RecursiveDeref(dd, def);
    Cudd_RecursiveDeref(dd, t); Cudd_RecursiveDeref(dd, t2);

    DdNode *F0 = F; Cudd_Ref(F0);
    BdecResult *r = Bdec_ResultNew(dd);
    int k = BdecPeelDetermined(dd, &F, r);
    CHECK(k == 1);
    CHECK(r->n == 1 && r->c[0].pattern == BDEC_PAT_DEF);
    /* reduced F must not mention z */
    int *sup = NULL;
    int ns = Cudd_SupportIndices(dd, F, &sup);
    for (int i = 0; i < ns; i++) CHECK(sup[i] != 2);
    free(sup);
    CHECK(Bdec_ResultSetResidual(r, F) == 0);
    CHECK(Bdec_Verify(r, F0) == 1);

    Bdec_ResultFree(r);
    Cudd_RecursiveDeref(dd, F); Cudd_RecursiveDeref(dd, F0);

    /* fixpoint driver: F2 = a & (b<->a) & (z<->b) — a forced, then the
       chain collapses; the driver must peel everything down to one */
    DdNode *eq1 = Cudd_bddXnor(dd, b, a); CHECK(eq1); Cudd_Ref(eq1);
    DdNode *eq2 = Cudd_bddXnor(dd, z, b); CHECK(eq2); Cudd_Ref(eq2);
    DdNode *t3 = Cudd_bddAnd(dd, a, eq1); CHECK(t3); Cudd_Ref(t3);
    DdNode *F2 = Cudd_bddAnd(dd, t3, eq2); CHECK(F2); Cudd_Ref(F2);
    Cudd_RecursiveDeref(dd, eq1); Cudd_RecursiveDeref(dd, eq2);
    Cudd_RecursiveDeref(dd, t3);

    DdNode *F2_0 = F2; Cudd_Ref(F2_0);
    BdecResult *r2 = Bdec_ResultNew(dd);
    int k2 = BdecPeelFixpoint(dd, &F2, r2);
    CHECK(k2 == 3);
    CHECK(r2->n == 3);
    CHECK(F2 == Cudd_ReadOne(dd));
    CHECK(Bdec_ResultSetResidual(r2, F2) == 0);
    CHECK(Bdec_Verify(r2, F2_0) == 1);

    Bdec_ResultFree(r2);
    Cudd_RecursiveDeref(dd, F2); Cudd_RecursiveDeref(dd, F2_0);
    CHECK(Cudd_CheckZeroRef(dd) == 0);
    Cudd_Quit(dd);
    printf("ok\n");
    return 0;
}
