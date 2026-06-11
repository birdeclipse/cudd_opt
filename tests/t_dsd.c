#include "t_util.h"
#include "bdec_dsd.h"

int main(void) {
    DdManager *dd = Cudd_Init(0, 0, CUDD_UNIQUE_SLOTS, CUDD_CACHE_SLOTS, 0);
    DdNode *a = Cudd_bddIthVar(dd, 0), *b = Cudd_bddIthVar(dd, 1),
           *c = Cudd_bddIthVar(dd, 2), *e = Cudd_bddIthVar(dd, 3);
    /* F = (a|b) & (c<->e) : two independent blocks */
    DdNode *f1 = Cudd_bddOr(dd, a, b);    CHECK(f1); Cudd_Ref(f1);
    DdNode *f2 = Cudd_bddXnor(dd, c, e);  CHECK(f2); Cudd_Ref(f2);
    DdNode *F  = Cudd_bddAnd(dd, f1, f2); CHECK(F);  Cudd_Ref(F);

    /* --- BdecVarsCube: keep={1,0,0,1} over vars {0,1,2,3} abstracts
       positions 1,2 -> cube must be x1 & x2 (canonical pointer). --- */
    int hvars[4] = {0, 1, 2, 3};
    double hw[16] = {0};
    BdecGraph hg = {4, hvars, hw};
    int keep[4] = {1, 0, 0, 1};
    DdNode *cube = BdecVarsCube(dd, &hg, keep);
    CHECK(cube);
    DdNode *want = Cudd_bddAnd(dd, b, c); CHECK(want); Cudd_Ref(want);
    CHECK(cube == want);
    Cudd_RecursiveDeref(dd, cube);
    Cudd_RecursiveDeref(dd, want);

    /* --- Part 1: hand-crafted graph isolates the splitter logic from
       graph quality: components {a,b} and {c,e} by construction. --- */
    hw[0 * 4 + 1] = hw[1 * 4 + 0] = 1.0;
    hw[2 * 4 + 3] = hw[3 * 4 + 2] = 1.0;
    DdNode **parts = NULL;
    int nparts = 0;
    int rc = BdecDisjointSplit(dd, F, &hg, &parts, &nparts);
    CHECK(rc == 2 && nparts == 2 && parts);
    /* {parts[0],parts[1]} == {a|b, c<->e} as a set (pointer compares) */
    CHECK((parts[0] == f1 && parts[1] == f2) ||
          (parts[0] == f2 && parts[1] == f1));
    DdNode *conj = Cudd_bddAnd(dd, parts[0], parts[1]);
    CHECK(conj); Cudd_Ref(conj);
    CHECK(conj == F);
    Cudd_RecursiveDeref(dd, conj);
    Cudd_RecursiveDeref(dd, parts[0]);
    Cudd_RecursiveDeref(dd, parts[1]);
    free(parts);

    /* --- Negative path: F = a|b is NOT conjunctively splittable, but a
       zero-weight graph yields k=2 ({a},{b}); both projections are ONE,
       so acc==ONE != F and the exactness gate must reject: rc==0 and
       parts_out untouched. --- */
    int nvars[2] = {0, 1};
    double nw[4] = {0};
    BdecGraph ng = {2, nvars, nw};
    parts = NULL; nparts = 0;
    rc = BdecDisjointSplit(dd, f1, &ng, &parts, &nparts);
    CHECK(rc == 0 && parts == NULL);

    /* --- Part 2: real sampled graph. The cube-sampled heuristic may
       merge truly independent blocks (paths traverse both), so either
       no-split (0) or an exact 2-way split is legal; it must never be
       a wrong split. --- */
    BdecGraph *g = BdecGraphBuild(dd, F, 1024);
    CHECK(g && g->n == 4);
    parts = NULL; nparts = 0;
    rc = BdecDisjointSplit(dd, F, g, &parts, &nparts);
    CHECK(rc == 0 || rc == 2);
    if (rc == 2) {
        DdNode *conj2 = Cudd_bddAnd(dd, parts[0], parts[1]);
        CHECK(conj2); Cudd_Ref(conj2);
        CHECK(conj2 == F);
        Cudd_RecursiveDeref(dd, conj2);
        for (int i = 0; i < nparts; i++)
            Cudd_RecursiveDeref(dd, parts[i]);
        free(parts);
    }
    BdecGraphFree(g);

    Cudd_RecursiveDeref(dd, f1);
    Cudd_RecursiveDeref(dd, f2);
    Cudd_RecursiveDeref(dd, F);
    CHECK(Cudd_CheckZeroRef(dd) == 0);
    Cudd_Quit(dd);
    printf("ok\n");
    return 0;
}
