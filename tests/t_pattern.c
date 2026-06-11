#include "t_util.h"
#include "bdec_pattern.h"

int main(void) {
    DdManager *dd = Cudd_Init(0, 0, CUDD_UNIQUE_SLOTS, CUDD_CACHE_SLOTS, 0);
    DdNode *v[4];
    for (int i = 0; i < 4; i++) v[i] = Cudd_bddIthVar(dd, i);

    /* CONST k=1 */
    CHECK(BdecRecognize(dd, v[0]) == BDEC_PAT_CONST);
    CHECK(BdecRecognize(dd, Cudd_Not(v[0])) == BDEC_PAT_CONST);

    /* EQ / NEQ / IMPL (k=2) */
    DdNode *eq = Cudd_bddXnor(dd, v[0], v[1]); CHECK(eq); Cudd_Ref(eq);
    CHECK(BdecRecognize(dd, eq) == BDEC_PAT_EQ);
    DdNode *ne = Cudd_bddXor(dd, v[0], v[1]); CHECK(ne); Cudd_Ref(ne);
    CHECK(BdecRecognize(dd, ne) == BDEC_PAT_NEQ);
    DdNode *im = Cudd_bddOr(dd, Cudd_Not(v[0]), v[1]); CHECK(im); Cudd_Ref(im);
    CHECK(BdecRecognize(dd, im) == BDEC_PAT_IMPL);
    /* all four IMPL orientations */
    DdNode *im2 = Cudd_bddOr(dd, v[0], v[1]); CHECK(im2); Cudd_Ref(im2);
    CHECK(BdecRecognize(dd, im2) == BDEC_PAT_IMPL);
    DdNode *im3 = Cudd_bddOr(dd, Cudd_Not(v[0]), Cudd_Not(v[1])); CHECK(im3); Cudd_Ref(im3);
    CHECK(BdecRecognize(dd, im3) == BDEC_PAT_IMPL);

    /* AND of two literals (x&y == !(!x|!y)) is none of the templates at
       k=2: not xnor, not xor, not an OR of two literals -> NONE */
    DdNode *and2 = Cudd_bddAnd(dd, v[0], v[1]); CHECK(and2); Cudd_Ref(and2);
    CHECK(BdecRecognize(dd, and2) == BDEC_PAT_NONE);

    /* PARITY k=3 (both polarities) */
    DdNode *p2 = Cudd_bddXor(dd, v[0], v[1]); CHECK(p2); Cudd_Ref(p2);
    DdNode *p3 = Cudd_bddXor(dd, p2, v[2]); CHECK(p3); Cudd_Ref(p3);
    CHECK(BdecRecognize(dd, p3) == BDEC_PAT_PARITY);
    CHECK(BdecRecognize(dd, Cudd_Not(p3)) == BDEC_PAT_PARITY);

    /* ONEHOT / ATMOSTONE k=3 — exactly-one via onehot() helper; build
       at-most-one as onehot | all-zeros */
    DdNode *vs3[3] = {v[0], v[1], v[2]};
    DdNode *oh = onehot(dd, vs3, 3);
    CHECK(BdecRecognize(dd, oh) == BDEC_PAT_ONEHOT);
    DdNode *zero3 = Cudd_ReadOne(dd); Cudd_Ref(zero3);
    for (int i = 0; i < 3; i++) {
        DdNode *t = Cudd_bddAnd(dd, zero3, Cudd_Not(v[i])); CHECK(t); Cudd_Ref(t);
        Cudd_RecursiveDeref(dd, zero3); zero3 = t;
    }
    DdNode *amo = Cudd_bddOr(dd, oh, zero3); CHECK(amo); Cudd_Ref(amo);
    CHECK(BdecRecognize(dd, amo) == BDEC_PAT_ATMOSTONE);

    /* no match: 3-var majority */
    DdNode *bc_or = Cudd_bddOr(dd, v[1], v[2]); CHECK(bc_or); Cudd_Ref(bc_or);
    DdNode *bc_and = Cudd_bddAnd(dd, v[1], v[2]); CHECK(bc_and); Cudd_Ref(bc_and);
    DdNode *maj = Cudd_bddIte(dd, v[0], bc_or, bc_and); CHECK(maj); Cudd_Ref(maj);
    CHECK(BdecRecognize(dd, maj) == BDEC_PAT_NONE);

    /* RecognizeAll integration: tags NONE constraints, preserves existing tags */
    BdecResult *r = Bdec_ResultNew(dd);
    CHECK(r != NULL);
    CHECK(Bdec_ResultAdd(r, eq, 2) == 0);
    CHECK(Bdec_ResultAdd(r, maj, 2) == 0);
    r->c[0].pattern = BDEC_PAT_DEF;          /* pre-tagged: must be preserved */
    BdecRecognizeAll(dd, r);
    CHECK(r->c[0].pattern == BDEC_PAT_DEF);
    CHECK(r->c[1].pattern == BDEC_PAT_NONE); /* maj stays NONE */
    Bdec_ResultFree(r);

    Cudd_RecursiveDeref(dd, eq); Cudd_RecursiveDeref(dd, ne);
    Cudd_RecursiveDeref(dd, im); Cudd_RecursiveDeref(dd, im2);
    Cudd_RecursiveDeref(dd, im3); Cudd_RecursiveDeref(dd, and2);
    Cudd_RecursiveDeref(dd, p2); Cudd_RecursiveDeref(dd, p3);
    Cudd_RecursiveDeref(dd, oh); Cudd_RecursiveDeref(dd, zero3);
    Cudd_RecursiveDeref(dd, amo); Cudd_RecursiveDeref(dd, bc_or);
    Cudd_RecursiveDeref(dd, bc_and); Cudd_RecursiveDeref(dd, maj);
    CHECK(Cudd_CheckZeroRef(dd) == 0);
    Cudd_Quit(dd);
    printf("ok\n");
    return 0;
}
