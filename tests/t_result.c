#include "t_util.h"
#include "bdec.h"

int main(void) {
    DdManager *dd = Cudd_Init(0, 0, CUDD_UNIQUE_SLOTS, CUDD_CACHE_SLOTS, 0);
    DdNode *x = Cudd_bddIthVar(dd, 0), *y = Cudd_bddIthVar(dd, 1);
    DdNode *z = Cudd_bddIthVar(dd, 2);
    DdNode *F = Cudd_bddAnd(dd, x, y);
    CHECK(F != NULL);
    Cudd_Ref(F);

    BdecResult *r = Bdec_ResultNew(dd);
    CHECK(r && r->n == 0 && r->residual == NULL && r->exact == 0);

    /* empty result conjoins to constant true */
    DdNode *one = Bdec_Conjoin(r);
    CHECK(one == Cudd_ReadOne(dd));
    Cudd_RecursiveDeref(dd, one);

    CHECK(Bdec_ResultAdd(r, x, 0) == 0);
    CHECK(Bdec_ResultAdd(r, y, 0) == 0);
    CHECK(r->n == 2);

    DdNode *conj = Bdec_Conjoin(r);
    CHECK(conj == F);
    Cudd_RecursiveDeref(dd, conj);

    CHECK(Bdec_Verify(r, F) == 1 && r->exact == 1);

    /* wrong F -> not exact */
    CHECK(Bdec_Verify(r, x) == 0 && r->exact == 0);

    /* SetResidual clears a previously established exact flag */
    CHECK(Bdec_Verify(r, F) == 1 && r->exact == 1);
    CHECK(Bdec_ResultSetResidual(r, z) == 0);
    CHECK(r->residual == z && r->exact == 0);

    /* residual participates in conjoin and verify */
    DdNode *Fz = Cudd_bddAnd(dd, F, z);
    CHECK(Fz != NULL);
    Cudd_Ref(Fz);
    conj = Bdec_Conjoin(r);
    CHECK(conj == Fz);
    Cudd_RecursiveDeref(dd, conj);
    CHECK(Bdec_Verify(r, Fz) == 1 && r->exact == 1);
    Cudd_RecursiveDeref(dd, Fz);

    /* SetResidual(NULL) clears the residual */
    CHECK(Bdec_ResultSetResidual(r, NULL) == 0);
    CHECK(r->residual == NULL && r->exact == 0);
    CHECK(Bdec_Verify(r, F) == 1 && r->exact == 1);

    Bdec_ResultFree(r);
    Cudd_RecursiveDeref(dd, F);
    CHECK(Cudd_CheckZeroRef(dd) == 0);
    Cudd_Quit(dd);
    printf("ok\n");
    return 0;
}
