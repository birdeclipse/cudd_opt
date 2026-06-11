#include "t_util.h"
#include "bdec_sva.h"
#include "bdec_pattern.h"
#include <string.h>

int main(void) {
    DdManager *dd = Cudd_Init(0, 0, CUDD_UNIQUE_SLOTS, CUDD_CACHE_SLOTS, 0);
    DdNode *a = Cudd_bddIthVar(dd, 0), *b = Cudd_bddIthVar(dd, 1),
           *c = Cudd_bddIthVar(dd, 2);
    char *names[3] = {"req", "ack", "busy"};

    /* SOP printer direct */
    char sbuf[1024];
    FILE *so = fmemopen(sbuf, sizeof(sbuf), "w");
    CHECK(so != NULL);
    CHECK(BdecSopPrint(dd, Cudd_ReadOne(dd), names, so) == 0);
    fputc('\n', so);
    CHECK(BdecSopPrint(dd, Cudd_ReadLogicZero(dd), names, so) == 0);
    fputc('\n', so);
    DdNode *lit = Cudd_Not(b);
    CHECK(BdecSopPrint(dd, lit, names, so) == 0);
    fclose(so);
    CHECK(strstr(sbuf, "1'b1"));
    CHECK(strstr(sbuf, "1'b0"));
    CHECK(strstr(sbuf, "!ack"));

    /* over-budget SOP rejection: 12-var XOR chain has 2^11 = 2048
       disjoint path cubes > BDEC_SVA_MAX_SOP_CUBES; must refuse with an
       explanatory comment, never a truncated (weaker, unsound) sum.
       names=NULL: vars 3..11 have no entries in names[3]. */
    DdNode *big = Cudd_ReadLogicZero(dd); Cudd_Ref(big);
    for (int i = 0; i < 12; i++) {
        DdNode *t = Cudd_bddXor(dd, big, Cudd_bddIthVar(dd, i));
        CHECK(t); Cudd_Ref(t);
        Cudd_RecursiveDeref(dd, big); big = t;
    }
    char obuf[256];
    FILE *fo = fmemopen(obuf, sizeof(obuf), "w");
    CHECK(fo != NULL);
    CHECK(BdecSopPrint(dd, big, NULL, fo) == -1);
    fclose(fo);
    CHECK(strstr(obuf, "SOP omitted"));
    Cudd_RecursiveDeref(dd, big);

    /* full emit: EQ + untagged blob + PARITY both polarities + residual */
    BdecResult *r = Bdec_ResultNew(dd);
    CHECK(r != NULL);
    DdNode *eq = Cudd_bddXnor(dd, a, b); CHECK(eq); Cudd_Ref(eq);
    CHECK(Bdec_ResultAdd(r, eq, 2) == 0);
    DdNode *bc = Cudd_bddOr(dd, b, c); CHECK(bc); Cudd_Ref(bc);
    DdNode *blob = Cudd_bddAnd(dd, a, bc); CHECK(blob); Cudd_Ref(blob);
    CHECK(Bdec_ResultAdd(r, blob, 2) == 0); /* a&(b|c): no template -> SOP */
    DdNode *p2 = Cudd_bddXor(dd, a, b); CHECK(p2); Cudd_Ref(p2);
    DdNode *p3 = Cudd_bddXor(dd, p2, c); CHECK(p3); Cudd_Ref(p3);
    CHECK(Bdec_ResultAdd(r, p3, 2) == 0);           /* odd parity: ^{...} */
    CHECK(Bdec_ResultAdd(r, Cudd_Not(p3), 2) == 0); /* even: !(^{...}) */
    CHECK(Bdec_ResultAdd(r, p2, 2) == 0);           /* a^b: NEQ -> != */
    DdNode *res_blob = Cudd_bddOr(dd, a, c); CHECK(res_blob); Cudd_Ref(res_blob);
    CHECK(Bdec_ResultSetResidual(r, res_blob) == 0);
    BdecRecognizeAll(dd, r);
    CHECK(r->c[0].pattern == BDEC_PAT_EQ);
    CHECK(r->c[2].pattern == BDEC_PAT_PARITY);
    CHECK(r->c[3].pattern == BDEC_PAT_PARITY);
    CHECK(r->c[4].pattern == BDEC_PAT_NEQ);

    char buf[4096];
    FILE *out = fmemopen(buf, sizeof(buf), "w");
    CHECK(out != NULL);
    CHECK(BdecSvaEmit(dd, r, names, out) == 0);
    fclose(out);

    CHECK(strstr(buf, "assume property (req == ack);"));
    CHECK(strstr(buf, "assume property (req != ack);"));
    /* full-string forms: "^{...}" alone would also match inside
       "!(^{...})", so anchor each on "assume property (" */
    CHECK(strstr(buf, "assume property (^{req, ack, busy});"));
    CHECK(strstr(buf, "assume property (!(^{req, ack, busy}));"));
    CHECK(strstr(buf, "// residual"));
    /* SOP block contains all three names somewhere */
    CHECK(strstr(buf, "req") && strstr(buf, "ack") && strstr(buf, "busy"));

    /* NULL names fallback */
    char buf2[4096];
    FILE *out2 = fmemopen(buf2, sizeof(buf2), "w");
    CHECK(out2 != NULL);
    CHECK(BdecSvaEmit(dd, r, NULL, out2) == 0);
    fclose(out2);
    CHECK(strstr(buf2, "v0"));

    Bdec_ResultFree(r);
    Cudd_RecursiveDeref(dd, eq); Cudd_RecursiveDeref(dd, bc);
    Cudd_RecursiveDeref(dd, blob); Cudd_RecursiveDeref(dd, p2);
    Cudd_RecursiveDeref(dd, p3); Cudd_RecursiveDeref(dd, res_blob);
    CHECK(Cudd_CheckZeroRef(dd) == 0);
    Cudd_Quit(dd);
    printf("ok\n");
    return 0;
}
