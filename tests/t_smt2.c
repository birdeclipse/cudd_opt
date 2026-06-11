#include "t_util.h"
#include "bdec_smt2.h"
#include <string.h>

int main(void) {
    DdManager *dd = Cudd_Init(0, 0, CUDD_UNIQUE_SLOTS, CUDD_CACHE_SLOTS, 0);
    DdNode *a = Cudd_bddIthVar(dd, 0), *b = Cudd_bddIthVar(dd, 1);
    DdNode *F = Cudd_bddAnd(dd, a, b); CHECK(F); Cudd_Ref(F);
    BdecResult *r = Bdec_ResultNew(dd);
    Bdec_ResultAdd(r, a, 0);
    Bdec_ResultAdd(r, b, 0);

    char buf[8192];
    FILE *out = fmemopen(buf, sizeof(buf), "w");
    CHECK(out != NULL);
    CHECK(BdecSmt2EmitCheck(dd, F, r, out) == 0);
    fclose(out);
    CHECK(strstr(buf, "(set-logic QF_UF)"));
    CHECK(strstr(buf, "declare-const"));
    CHECK(strstr(buf, "(check-sat)"));
    CHECK(strstr(buf, "(assert (not (="));

    /* complement-edge coverage: F2 = !(a&b) as a constraint */
    BdecResult *r2 = Bdec_ResultNew(dd);
    DdNode *nf = Cudd_Not(F);
    Bdec_ResultAdd(r2, nf, 0);
    char buf2[8192];
    FILE *out2 = fmemopen(buf2, sizeof(buf2), "w");
    CHECK(out2 != NULL);
    CHECK(BdecSmt2EmitCheck(dd, nf, r2, out2) == 0);
    fclose(out2);
    CHECK(strstr(buf2, "(not n"));   /* complemented root reference */

    /* residual included */
    BdecResult *r3 = Bdec_ResultNew(dd);
    Bdec_ResultAdd(r3, a, 0);
    CHECK(Bdec_ResultSetResidual(r3, b) == 0);
    char buf3[8192];
    FILE *out3 = fmemopen(buf3, sizeof(buf3), "w");
    CHECK(out3 != NULL);
    CHECK(BdecSmt2EmitCheck(dd, F, r3, out3) == 0);
    fclose(out3);
    CHECK(strstr(buf3, "(check-sat)"));

    /* large BDD: union of 40 hash-spread minterms over 12 vars. Forces
       the emitter's visited-set past its initial capacity (grow at >128
       entries); the DagSize CHECK keeps the case honest if the BDD ever
       collapses below the threshold. */
    DdNode *big = Cudd_ReadLogicZero(dd); Cudd_Ref(big);
    for (unsigned j = 0; j < 40; j++) {
        unsigned bits = (j * 2654435761u) >> 20;    /* top 12 bits */
        DdNode *m = Cudd_ReadOne(dd); Cudd_Ref(m);
        for (int i = 0; i < 12; i++) {
            DdNode *v = Cudd_bddIthVar(dd, i);
            DdNode *t = Cudd_bddAnd(dd, m, (bits >> i) & 1 ? v : Cudd_Not(v));
            CHECK(t); Cudd_Ref(t);
            Cudd_RecursiveDeref(dd, m); m = t;
        }
        DdNode *t = Cudd_bddOr(dd, big, m); CHECK(t); Cudd_Ref(t);
        Cudd_RecursiveDeref(dd, big); Cudd_RecursiveDeref(dd, m);
        big = t;
    }
    CHECK(Cudd_DagSize(big) > 128);
    BdecResult *r4 = Bdec_ResultNew(dd);
    CHECK(r4 != NULL);
    CHECK(Bdec_ResultAdd(r4, big, 2) == 0);
    size_t bigsz = 1 << 18;
    char *bigbuf = malloc(bigsz);
    CHECK(bigbuf != NULL);
    FILE *out4 = fmemopen(bigbuf, bigsz, "w");
    CHECK(out4 != NULL);
    CHECK(BdecSmt2EmitCheck(dd, big, r4, out4) == 0);
    fclose(out4);
    CHECK(strstr(bigbuf, "(check-sat)"));
    free(bigbuf);
    Bdec_ResultFree(r4);
    Cudd_RecursiveDeref(dd, big);

    /* end-to-end z3 run intentionally left to Task 14's gated shell
       test; this unit test must not depend on a solver being on PATH */

    Bdec_ResultFree(r); Bdec_ResultFree(r2); Bdec_ResultFree(r3);
    Cudd_RecursiveDeref(dd, F);
    CHECK(Cudd_CheckZeroRef(dd) == 0);
    Cudd_Quit(dd);
    printf("ok\n");
    return 0;
}
