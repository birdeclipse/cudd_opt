#include "t_util.h"
#include "bdec.h"

int main(void) {
    DdManager *dd = Cudd_Init(0, 0, CUDD_UNIQUE_SLOTS, CUDD_CACHE_SLOTS, 0);
    DdNode *x = Cudd_bddIthVar(dd, 0), *y = Cudd_bddIthVar(dd, 1);
    DdNode *F = Cudd_bddAnd(dd, x, y);
    CHECK(F != NULL);
    Cudd_Ref(F);

    BdecResult *r = Bdec_ResultNew(dd);
    CHECK(r && r->n == 0 && r->residual == NULL && r->exact == 0);

    CHECK(Bdec_ResultAdd(r, x, 0) == 0);
    CHECK(Bdec_ResultAdd(r, y, 0) == 0);
    CHECK(r->n == 2);

    DdNode *conj = Bdec_Conjoin(r);
    CHECK(conj == F);
    Cudd_RecursiveDeref(dd, conj);

    CHECK(Bdec_Verify(r, F) == 1 && r->exact == 1);

    /* wrong F -> not exact */
    CHECK(Bdec_Verify(r, x) == 0 && r->exact == 0);

    Bdec_ResultFree(r);
    Cudd_RecursiveDeref(dd, F);
    CHECK(Cudd_CheckZeroRef(dd) == 0);
    Cudd_Quit(dd);
    printf("ok\n");
    return 0;
}
