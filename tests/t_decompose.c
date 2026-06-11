#include "t_util.h"
#include "bdec.h"

int main(void) {
    DdManager *dd = Cudd_Init(0, 0, CUDD_UNIQUE_SLOTS, CUDD_CACHE_SLOTS, 0);
    /* Case 1 — structured constraint mimicking real use:
       onehot(s0..s3) & (a<->b) & (c^e) & (p -> q) & forced r=1.
       Phase 0 peels: r (CONST), a<->b (EQ), c^e (NEQ), and one onehot
       var as a Skolem DEF (s0 <-> !s1!s2!s3, support 4). The remainder
       amo(s1..s3) & (p->q) has a complete cube-co-occurrence graph
       (every BDD path sets vars of both blocks non-dash), so the
       component split can't separate it — but the order-boundary
       split cuts it exactly between s3 and p into amo(s1..s3) and
       (p->q) leaves. We assert exactness + leaf bounds here; the
       boundary-split shape itself is pinned in t_bidec case 4. */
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
    o.max_support = 4; o.enable_pattern = 0;   /* pattern-off path */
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

    /* Pattern integration (Task 10): same F, enable_pattern=1.
       Observed (deterministic): 6 constraints — phase 0 tags at peel
       time rv CONST, a<->b EQ, c^e NEQ, s0 DEF; the recognizer then
       tags the two untagged phase-2 boundary-split leaves
       amo(s1..s3) -> ATMOSTONE and p->q -> IMPL. */
    BdecOptions op; Bdec_DefaultOptions(&op);
    op.max_support = 4;            /* enable_pattern defaults to 1 */
    BdecResult *rp = Bdec_Decompose(dd, F, &op);
    CHECK(rp != NULL && rp->exact == 1);
    int cnt[BDEC_PAT_IMPL + 1] = {0};
    for (int i = 0; i < rp->n; i++) cnt[rp->c[i].pattern]++;
    CHECK(cnt[BDEC_PAT_CONST] >= 1);
    CHECK(cnt[BDEC_PAT_EQ] >= 1);
    CHECK(cnt[BDEC_PAT_NEQ] >= 1);
    CHECK(cnt[BDEC_PAT_DEF] >= 1);
    CHECK(cnt[BDEC_PAT_ATMOSTONE] >= 1);   /* from recognizer */
    CHECK(cnt[BDEC_PAT_IMPL] >= 1);        /* from recognizer */
    Bdec_ResultFree(rp);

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
