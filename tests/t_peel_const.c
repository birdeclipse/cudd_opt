#include "t_util.h"
#include "bdec_peel.h"

int main(void) {
    DdManager *dd = Cudd_Init(0, 0, CUDD_UNIQUE_SLOTS, CUDD_CACHE_SLOTS, 0);
    DdNode *a = Cudd_bddIthVar(dd, 0), *b = Cudd_bddIthVar(dd, 1),
           *c = Cudd_bddIthVar(dd, 2);
    /* F = a & !b & (b | c)  ==> forces a=1, b=0, then c=1 */
    DdNode *t1 = Cudd_bddAnd(dd, a, Cudd_Not(b)); CHECK(t1); Cudd_Ref(t1);
    DdNode *t2 = Cudd_bddOr(dd, b, c); CHECK(t2); Cudd_Ref(t2);
    DdNode *F = Cudd_bddAnd(dd, t1, t2); CHECK(F); Cudd_Ref(F);
    Cudd_RecursiveDeref(dd, t1); Cudd_RecursiveDeref(dd, t2);

    DdNode *F0 = F; Cudd_Ref(F0);   /* keep original for verify */
    BdecResult *r = Bdec_ResultNew(dd);
    int k = BdecPeelConstants(dd, &F, r);
    CHECK(k == 3);
    CHECK(F == Cudd_ReadOne(dd));            /* fully consumed */
    for (int i = 0; i < r->n; i++) CHECK(r->c[i].pattern == BDEC_PAT_CONST);
    CHECK(Bdec_Verify(r, F0) == 1);

    Bdec_ResultFree(r);
    Cudd_RecursiveDeref(dd, F); Cudd_RecursiveDeref(dd, F0);
    CHECK(Cudd_CheckZeroRef(dd) == 0);
    Cudd_Quit(dd);
    printf("ok\n");
    return 0;
}
