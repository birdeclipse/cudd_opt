#include "t_util.h"
#include "bdec_bidec.h"

int main(void) {
    DdManager *dd = Cudd_Init(0, 0, CUDD_UNIQUE_SLOTS, CUDD_CACHE_SLOTS, 0);
    /* Case 1 — overlapping support, no exact cut reachable:
       F = (a|s) & (s|c) & (a|c). The single-cut projections over-
       approximate F (e.g. a=0,s=1,c=0), and once 2 of 3 vars are shared
       the remaining graph is one component, so the growth loop gives up:
       F must land in residual, still exact. */
    DdNode *a = Cudd_bddIthVar(dd, 0), *s = Cudd_bddIthVar(dd, 1),
           *c = Cudd_bddIthVar(dd, 2);
    DdNode *t1 = Cudd_bddOr(dd, a, s); CHECK(t1); Cudd_Ref(t1);
    DdNode *t2 = Cudd_bddOr(dd, s, c); CHECK(t2); Cudd_Ref(t2);
    DdNode *t3 = Cudd_bddOr(dd, a, c); CHECK(t3); Cudd_Ref(t3);
    DdNode *t4 = Cudd_bddAnd(dd, t1, t2); CHECK(t4); Cudd_Ref(t4);
    DdNode *F = Cudd_bddAnd(dd, t4, t3); CHECK(F); Cudd_Ref(F);
    Cudd_RecursiveDeref(dd, t1); Cudd_RecursiveDeref(dd, t2);
    Cudd_RecursiveDeref(dd, t3); Cudd_RecursiveDeref(dd, t4);

    BdecOptions o; Bdec_DefaultOptions(&o);
    o.max_support = 2; o.max_shared = 2;
    BdecResult *r = Bdec_ResultNew(dd);
    CHECK(BdecBidecompose(dd, F, r, &o, 0) == 0);
    CHECK(Bdec_Verify(r, F) == 1);
    /* every leaf within support bound (residual exempt) */
    for (int i = 0; i < r->n; i++)
        CHECK(Cudd_SupportSize(dd, r->c[i].bdd) <= o.max_support);

    /* Case 2 — stubborn: 3-var parity with max_shared=0 cannot split
       (xor not conjunctively decomposable) -> all residual, still exact */
    DdNode *p1 = Cudd_bddXor(dd, a, s); CHECK(p1); Cudd_Ref(p1);
    DdNode *P = Cudd_bddXor(dd, p1, c); CHECK(P); Cudd_Ref(P);
    Cudd_RecursiveDeref(dd, p1);
    BdecOptions o2; Bdec_DefaultOptions(&o2);
    o2.max_support = 2; o2.max_shared = 0;
    BdecResult *r2 = Bdec_ResultNew(dd);
    CHECK(BdecBidecompose(dd, P, r2, &o2, 0) == 0);
    CHECK(r2->residual == P && r2->n == 0);
    CHECK(Bdec_Verify(r2, P) == 1);

    /* Case 3 — genuine phase-2 split: M = ite(a,s,c). BDD paths are
       (a=1,s=1) and (a=0,c=1), so the sampled graph has edges a-s and
       a-c only; cutting highest-degree a disconnects {s},{c}, and
       FA = ∃c.M = !a|s, FB = ∃s.M = a|c satisfy FA & FB == M exactly.
       Two leaves of support 2, no residual. */
    DdNode *M = Cudd_bddIte(dd, a, s, c); CHECK(M); Cudd_Ref(M);
    BdecOptions o3; Bdec_DefaultOptions(&o3);
    o3.max_support = 2; o3.max_shared = 1;
    BdecResult *r3 = Bdec_ResultNew(dd);
    CHECK(BdecBidecompose(dd, M, r3, &o3, 0) == 0);
    CHECK(r3->n == 2 && r3->residual == NULL);
    CHECK(Bdec_Verify(r3, M) == 1);
    for (int i = 0; i < r3->n; i++)
        CHECK(Cudd_SupportSize(dd, r3->c[i].bdd) <= o3.max_support);

    Bdec_ResultFree(r); Bdec_ResultFree(r2); Bdec_ResultFree(r3);
    Cudd_RecursiveDeref(dd, F); Cudd_RecursiveDeref(dd, P);
    Cudd_RecursiveDeref(dd, M);
    CHECK(Cudd_CheckZeroRef(dd) == 0);
    Cudd_Quit(dd);
    printf("ok\n");
    return 0;
}
