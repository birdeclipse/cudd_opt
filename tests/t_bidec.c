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

    /* Case 4 — two independent onehot blocks: every BDD path of F4
       sets all 8 vars non-dash, so the cube graph is complete and
       neither the component split nor cut growth can separate the
       blocks. The order-boundary split must find the exact cut
       between s3 and u4: leaves are exactly the two onehots.
       Tested via BdecBidecompose directly — the Bdec_Decompose
       pipeline would first peel a Skolem DEF per onehot, making the
       shape depend on phase 0. */
    DdNode *sv[4], *uv[4];
    for (int i = 0; i < 4; i++) {
        sv[i] = Cudd_bddIthVar(dd, i);
        uv[i] = Cudd_bddIthVar(dd, 4 + i);
    }
    DdNode *oh1 = onehot(dd, sv, 4); CHECK(oh1);
    DdNode *oh2 = onehot(dd, uv, 4); CHECK(oh2);
    DdNode *F4 = Cudd_bddAnd(dd, oh1, oh2); CHECK(F4); Cudd_Ref(F4);
    BdecOptions o4; Bdec_DefaultOptions(&o4);
    o4.max_support = 4;            /* default max_shared */
    BdecResult *r4 = Bdec_ResultNew(dd);
    CHECK(BdecBidecompose(dd, F4, r4, &o4, 0) == 0);
    CHECK(r4->n == 2 && r4->residual == NULL);
    CHECK((r4->c[0].bdd == oh1 && r4->c[1].bdd == oh2) ||
          (r4->c[0].bdd == oh2 && r4->c[1].bdd == oh1));
    CHECK(Bdec_Verify(r4, F4) == 1);
    for (int i = 0; i < r4->n; i++)
        CHECK(Cudd_SupportSize(dd, r4->c[i].bdd) <= o4.max_support);
    Cudd_RecursiveDeref(dd, oh1); Cudd_RecursiveDeref(dd, oh2);

    /* Case 5 — phase-2 inexact-cut rejection: F5 = (a&s)|(c^e), sampled
       with max_cubes=1. Whichever cube comes first leaves >=1 var
       dashed (no single BDD path of a disjunction sets all 4 vars
       first), so cutting the top-degree var disconnects the active
       graph (k>=2) — but the ∃-projections of a disjunction over-
       approximate, so the grow loop must REJECT each inexact cut and
       keep growing until max_shared, landing all of F5 in residual,
       still exact. */
    DdNode *e5 = Cudd_bddIthVar(dd, 3);
    DdNode *as5 = Cudd_bddAnd(dd, a, s); CHECK(as5); Cudd_Ref(as5);
    DdNode *ce5 = Cudd_bddXor(dd, c, e5); CHECK(ce5); Cudd_Ref(ce5);
    DdNode *F5 = Cudd_bddOr(dd, as5, ce5); CHECK(F5); Cudd_Ref(F5);
    Cudd_RecursiveDeref(dd, as5); Cudd_RecursiveDeref(dd, ce5);
    BdecOptions o5; Bdec_DefaultOptions(&o5);
    o5.max_support = 2; o5.max_cubes = 1;   /* default max_shared */
    BdecResult *r5 = Bdec_ResultNew(dd);
    CHECK(BdecBidecompose(dd, F5, r5, &o5, 0) == 0);
    CHECK(r5->n == 0 && r5->residual == F5);
    CHECK(Bdec_Verify(r5, F5) == 1);

    Bdec_ResultFree(r); Bdec_ResultFree(r2); Bdec_ResultFree(r3);
    Bdec_ResultFree(r4); Bdec_ResultFree(r5);
    Cudd_RecursiveDeref(dd, F); Cudd_RecursiveDeref(dd, P);
    Cudd_RecursiveDeref(dd, M); Cudd_RecursiveDeref(dd, F4);
    Cudd_RecursiveDeref(dd, F5);
    CHECK(Cudd_CheckZeroRef(dd) == 0);
    Cudd_Quit(dd);
    printf("ok\n");
    return 0;
}
