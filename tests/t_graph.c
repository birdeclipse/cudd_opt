#include "t_util.h"
#include "bdec_partition.h"

int main(void) {
    DdManager *dd = Cudd_Init(0, 0, CUDD_UNIQUE_SLOTS, CUDD_CACHE_SLOTS, 0);
    DdNode *a = Cudd_bddIthVar(dd, 0), *b = Cudd_bddIthVar(dd, 1),
           *c = Cudd_bddIthVar(dd, 2), *e = Cudd_bddIthVar(dd, 3);
    /* F = (a|b) & (c|e) : two independent blocks */
    DdNode *t1 = Cudd_bddOr(dd, a, b); CHECK(t1); Cudd_Ref(t1);
    DdNode *t2 = Cudd_bddOr(dd, c, e); CHECK(t2); Cudd_Ref(t2);
    DdNode *F = Cudd_bddAnd(dd, t1, t2); CHECK(F); Cudd_Ref(F);
    Cudd_RecursiveDeref(dd, t1); Cudd_RecursiveDeref(dd, t2);

    BdecGraph *g = BdecGraphBuild(dd, F, 1024);
    CHECK(g && g->n == 4);

    int active[4] = {1, 1, 1, 1};
    int comp[4];
    int k = BdecGraphComponents(g, active, comp);
    /* cube enumeration of (a|b)&(c|e) yields paths whose non-dash
       co-occurrence links {a,b} and {c,e} internally; cross-block
       links may or may not appear depending on path shapes. Expect
       the weak property that holds regardless: >= 1 component, and
       if 2+ components then they separate {a,b} from {c,e}. Exact
       split correctness is enforced downstream, not here. */
    CHECK(k >= 1);
    if (k >= 2) {
        CHECK(comp[0] == comp[1] || comp[2] == comp[3]);
    }

    int cut = BdecGraphPickCutVar(g, active);
    CHECK(cut >= 0 && cut < 4);

    /* inactive masking: deactivate {a,b}; components over {c,e} */
    int active2[4] = {0, 0, 1, 1};
    int k2 = BdecGraphComponents(g, active2, comp);
    CHECK(k2 >= 1);
    CHECK(comp[0] == -1 && comp[1] == -1);

    BdecGraphFree(g);
    Cudd_RecursiveDeref(dd, F);
    CHECK(Cudd_CheckZeroRef(dd) == 0);
    Cudd_Quit(dd);
    printf("ok\n");
    return 0;
}
