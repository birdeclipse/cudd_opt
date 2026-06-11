#include "t_util.h"
#include "bdec.h"

/* exactly-one over v[0..n) */
static DdNode *onehot(DdManager *dd, DdNode **v, int n) {
    DdNode *any = Cudd_ReadLogicZero(dd); Cudd_Ref(any);
    DdNode *amo = Cudd_ReadOne(dd); Cudd_Ref(amo);
    for (int i = 0; i < n; i++) {
        DdNode *t = Cudd_bddOr(dd, any, v[i]); Cudd_Ref(t);
        Cudd_RecursiveDeref(dd, any); any = t;
        for (int j = i + 1; j < n; j++) {
            DdNode *nand = Cudd_bddNand(dd, v[i], v[j]); Cudd_Ref(nand);
            DdNode *t2 = Cudd_bddAnd(dd, amo, nand); Cudd_Ref(t2);
            Cudd_RecursiveDeref(dd, amo); Cudd_RecursiveDeref(dd, nand);
            amo = t2;
        }
    }
    DdNode *res = Cudd_bddAnd(dd, any, amo); Cudd_Ref(res);
    Cudd_RecursiveDeref(dd, any); Cudd_RecursiveDeref(dd, amo);
    return res;
}

int main(void) {
    DdManager *dd = Cudd_Init(0, 0, CUDD_UNIQUE_SLOTS, CUDD_CACHE_SLOTS, 0);
    /* Case 1 — structured constraint mimicking real use:
       onehot(s0..s3) & (a<->b) & (c^e) & (p -> q) & forced r=1.
       Phase 0 peels: r (CONST), a<->b (EQ), c^e (NEQ), and one onehot
       var as a Skolem DEF (s0 <-> !s1!s2!s3, support 4). The remainder
       amo(s1..s3) & (p->q) has a complete cube-co-occurrence graph
       (every BDD path sets vars of both blocks non-dash), so neither
       phase-1 split nor phase-2 cut growth can separate it: it lands
       in the residual BY DESIGN (heuristic graph density, cf. t_dsd
       part 2). We therefore assert exactness + leaf bounds, not
       residual==NULL. */
    DdNode *s[4];
    for (int i = 0; i < 4; i++) s[i] = Cudd_bddIthVar(dd, i);
    DdNode *a = Cudd_bddIthVar(dd, 4), *b = Cudd_bddIthVar(dd, 5);
    DdNode *c = Cudd_bddIthVar(dd, 6), *e = Cudd_bddIthVar(dd, 7);
    DdNode *p = Cudd_bddIthVar(dd, 8), *q = Cudd_bddIthVar(dd, 9);
    DdNode *rv = Cudd_bddIthVar(dd, 10);

    DdNode *oh = onehot(dd, s, 4);
    DdNode *eq = Cudd_bddXnor(dd, a, b); CHECK(eq); Cudd_Ref(eq);
    DdNode *ne = Cudd_bddXor(dd, c, e); CHECK(ne); Cudd_Ref(ne);
    DdNode *im = Cudd_bddOr(dd, Cudd_Not(p), q); CHECK(im); Cudd_Ref(im);

    DdNode *F = oh; Cudd_Ref(F);
    DdNode *terms[4] = {eq, ne, im, rv};
    for (int i = 0; i < 4; i++) {
        DdNode *t = Cudd_bddAnd(dd, F, terms[i]); CHECK(t); Cudd_Ref(t);
        Cudd_RecursiveDeref(dd, F); F = t;
    }
    Cudd_RecursiveDeref(dd, oh); Cudd_RecursiveDeref(dd, eq);
    Cudd_RecursiveDeref(dd, ne); Cudd_RecursiveDeref(dd, im);

    BdecOptions o; Bdec_DefaultOptions(&o);
    o.max_support = 4; o.enable_pattern = 0;   /* patterns: Task 10 */
    BdecResult *r = Bdec_Decompose(dd, F, &o);
    CHECK(r != NULL);
    CHECK(r->exact == 1);
    CHECK(r->n >= 4);               /* const r, eq, neq, onehot DEF */
    for (int i = 0; i < r->n; i++)
        CHECK(Cudd_SupportSize(dd, r->c[i].bdd) <= o.max_support);

    /* NULL options -> defaults path (max_support=8: remainder becomes
       a leaf, no residual) */
    BdecResult *r2 = Bdec_Decompose(dd, F, NULL);
    CHECK(r2 != NULL && r2->exact == 1);
    CHECK(r2->residual == NULL);

    /* Case 2 — full pipeline with residual==NULL through phase 2:
       F2 = ite(A,S,C) & (K<->M) & W. Peel takes W (CONST) and K<->M
       (EQ); the ite remainder's sampled graph has edges A-S and A-C
       only (the A=0 path skips S), so cutting A splits {S}|{C} and the
       projections !A|S, A|C are exact (cf. t_bidec case 3): exactly
       2+2 constraints, nothing left over. */
    DdNode *A = Cudd_bddIthVar(dd, 11), *S = Cudd_bddIthVar(dd, 12),
           *C = Cudd_bddIthVar(dd, 13), *K = Cudd_bddIthVar(dd, 14),
           *M = Cudd_bddIthVar(dd, 15), *W = Cudd_bddIthVar(dd, 16);
    DdNode *ite = Cudd_bddIte(dd, A, S, C); CHECK(ite); Cudd_Ref(ite);
    DdNode *km = Cudd_bddXnor(dd, K, M); CHECK(km); Cudd_Ref(km);
    DdNode *F2 = ite; Cudd_Ref(F2);
    DdNode *terms2[2] = {km, W};
    for (int i = 0; i < 2; i++) {
        DdNode *t = Cudd_bddAnd(dd, F2, terms2[i]); CHECK(t); Cudd_Ref(t);
        Cudd_RecursiveDeref(dd, F2); F2 = t;
    }
    Cudd_RecursiveDeref(dd, ite); Cudd_RecursiveDeref(dd, km);

    BdecOptions o3; Bdec_DefaultOptions(&o3);
    o3.max_support = 2; o3.enable_pattern = 0;
    BdecResult *r3 = Bdec_Decompose(dd, F2, &o3);
    CHECK(r3 != NULL);
    CHECK(r3->exact == 1);
    CHECK(r3->residual == NULL);
    CHECK(r3->n == 4);              /* W, K<->M, !A|S, A|C */
    for (int i = 0; i < r3->n; i++)
        CHECK(Cudd_SupportSize(dd, r3->c[i].bdd) <= o3.max_support);

    Bdec_ResultFree(r); Bdec_ResultFree(r2); Bdec_ResultFree(r3);
    Cudd_RecursiveDeref(dd, F); Cudd_RecursiveDeref(dd, F2);
    CHECK(Cudd_CheckZeroRef(dd) == 0);
    Cudd_Quit(dd);
    printf("ok\n");
    return 0;
}
