#include "t_util.h"   /* stdio.h/stdlib.h first: cudd.h needs FILE and size_t */
#include "cudd.h"

int main(void) {
    DdManager *dd = Cudd_Init(0, 0, CUDD_UNIQUE_SLOTS, CUDD_CACHE_SLOTS, 0);
    CHECK(dd != NULL);
    DdNode *x = Cudd_bddIthVar(dd, 0), *y = Cudd_bddIthVar(dd, 1);
    DdNode *f = Cudd_bddAnd(dd, x, y);
    CHECK(f != NULL);
    Cudd_Ref(f);
    CHECK(Cudd_bddLeq(dd, f, x));   /* x&y => x */
    Cudd_RecursiveDeref(dd, f);
    CHECK(Cudd_CheckZeroRef(dd) == 0);
    Cudd_Quit(dd);
    printf("ok\n");
    return 0;
}
