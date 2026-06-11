#include "bdec_sva.h"
#include <stdlib.h>

static const char *vname(char *const *names, int idx, char *tmp, size_t sz) {
    if (names && names[idx]) return names[idx];
    snprintf(tmp, sz, "v%d", idx);
    return tmp;
}

/* count path cubes of f, stopping at cap+1; -1 on generator failure */
static long sop_cube_count(DdManager *dd, DdNode *f, long cap) {
    DdGen *gen;
    int *cube;
    CUDD_VALUE_TYPE val;
    long count = 0;
    gen = Cudd_FirstCube(dd, f, &cube, &val);
    if (gen == NULL) return -1;
    if (!Cudd_IsGenEmpty(gen)) {
        do {
            if (++count > cap) break;
        } while (Cudd_NextCube(gen, &cube, &val));
    }
    Cudd_GenFree(gen);
    return count;
}

int BdecSopPrint(DdManager *dd, DdNode *f, char *const *names, FILE *out) {
    if (f == Cudd_ReadOne(dd))       { fputs("1'b1", out); return 0; }
    if (f == Cudd_ReadLogicZero(dd)) { fputs("1'b0", out); return 0; }
    long count = sop_cube_count(dd, f, BDEC_SVA_MAX_SOP_CUBES);
    if (count < 0) return -1;
    if (count > BDEC_SVA_MAX_SOP_CUBES) {
        /* NEVER emit a truncated SOP — a partial sum is a semantically
           weaker constraint, unsound as an assumption */
        fprintf(out, "/* SOP omitted: >%d cubes; decompose further or "
                     "escalate */", BDEC_SVA_MAX_SOP_CUBES);
        return -1;
    }
    DdGen *gen;
    int *cube;
    CUDD_VALUE_TYPE val;
    int first_cube = 1;
    char tmp[32];
    int nv = Cudd_ReadSize(dd);
    gen = Cudd_FirstCube(dd, f, &cube, &val);
    if (gen == NULL) return -1;
    /* On f==zero the generator is non-NULL but empty; Cudd_NextCube must
       not be called on it (cf. Cudd_ForeachCube). Unreachable here given
       the constant guards above, but kept for safety. */
    if (!Cudd_IsGenEmpty(gen)) {
        do {
            if (!first_cube) fputs(" | ", out);
            first_cube = 0;
            fputs("(", out);
            int first_lit = 1;
            for (int i = 0; i < nv; i++) {
                if (cube[i] == 2) continue;
                if (!first_lit) fputs(" && ", out);
                first_lit = 0;
                if (cube[i] == 0) fputs("!", out);
                fputs(vname(names, i, tmp, sizeof(tmp)), out);
            }
            if (first_lit) fputs("1'b1", out);
            fputs(")", out);
        } while (Cudd_NextCube(gen, &cube, &val));
    }
    Cudd_GenFree(gen);
    return 0;
}

/* comma-separated support names of f, in variable-index order */
static int emit_list(DdManager *dd, DdNode *f, char *const *names, FILE *out) {
    int *idx = NULL;
    /* Cudd_SupportIndices returns indices sorted ascending (cuddUtil.c
       indexCompare) — emission order deterministic for golden tests */
    int n = Cudd_SupportIndices(dd, f, &idx);
    if (n < 0) return -1;   /* CUDD_OUT_OF_MEM */
    char tmp[32];
    for (int i = 0; i < n; i++) {
        if (i) fputs(", ", out);
        fputs(vname(names, idx[i], tmp, sizeof(tmp)), out);
    }
    free(idx);
    return 0;
}

/* parity polarity from the BDD (tag identifies class only, cf. bdec.h):
   f(all zeros)==1 means zero ones satisfies f -> even parity -> the
   XOR-reduce must be 0 -> emit !(^{...}); otherwise odd -> ^{...} */
static int emit_parity(DdManager *dd, DdNode *f, char *const *names,
                       FILE *out) {
    int nv = Cudd_ReadSize(dd);
    int *zeros = calloc(nv > 0 ? (size_t)nv : 1, sizeof(int));
    if (!zeros) return -1;
    int even = (Cudd_Eval(dd, f, zeros) == Cudd_ReadOne(dd));
    free(zeros);
    fputs(even ? "!(^{" : "^{", out);
    if (emit_list(dd, f, names, out) != 0) return -1;
    fputs(even ? "})" : "}", out);
    return 0;
}

/* EQ/NEQ: two support names joined by op; non-binary support means a
   mis-tagged constraint -> SOP fallback (always semantically correct) */
static int emit_pair(DdManager *dd, DdNode *f, char *const *names,
                     const char *op, FILE *out) {
    int *idx = NULL;
    int n = Cudd_SupportIndices(dd, f, &idx);
    if (n < 0) return -1;
    if (n != 2) {
        free(idx);
        return BdecSopPrint(dd, f, names, out);
    }
    char t0[32], t1[32];
    fprintf(out, "%s %s %s", vname(names, idx[0], t0, sizeof(t0)), op,
            vname(names, idx[1], t1, sizeof(t1)));
    free(idx);
    return 0;
}

/* support size of f; -1 on CUDD_OUT_OF_MEM */
static int support_size(DdManager *dd, DdNode *f) {
    int *idx = NULL;
    int n = Cudd_SupportIndices(dd, f, &idx);
    if (n < 0) return -1;
    free(idx);
    return n;
}

static int emit_expr(DdManager *dd, DdNode *f, BdecPattern pat,
                     char *const *names, FILE *out) {
    int n;
    switch (pat) {
    case BDEC_PAT_EQ:
        return emit_pair(dd, f, names, "==", out);
    case BDEC_PAT_NEQ:
        return emit_pair(dd, f, names, "!=", out);
    case BDEC_PAT_ONEHOT:
    case BDEC_PAT_ATMOSTONE:
        /* empty-aggregate guard: tags make n<1 unreachable, but never
           let `$onehot({})` / `$onehot0({})` be emitted */
        n = support_size(dd, f);
        if (n < 0) return -1;
        if (n < 1) return BdecSopPrint(dd, f, names, out);
        fputs(pat == BDEC_PAT_ONEHOT ? "$onehot({" : "$onehot0({", out);
        if (emit_list(dd, f, names, out) != 0) return -1;
        fputs("})", out);
        return 0;
    case BDEC_PAT_PARITY:
        /* empty-aggregate guard: never emit a degenerate `^{...}` */
        n = support_size(dd, f);
        if (n < 0) return -1;
        if (n < 2) return BdecSopPrint(dd, f, names, out);
        return emit_parity(dd, f, names, out);
    default:    /* CONST / IMPL / DEF / NONE: orientation-safe SOP */
        return BdecSopPrint(dd, f, names, out);
    }
}

int BdecSvaEmit(DdManager *dd, const BdecResult *r, char *const *names,
                FILE *out) {
    if (!dd || !r || !out) return -1;
    for (int i = 0; i < r->n; i++) {
        fputs("assume property (", out);
        if (emit_expr(dd, r->c[i].bdd, r->c[i].pattern, names, out) != 0)
            return -1;
        fputs(");\n", out);
    }
    if (r->residual) {
        fputs("assume property (", out);
        if (BdecSopPrint(dd, r->residual, names, out) != 0) return -1;
        fputs("); // residual\n", out);
    }
    return ferror(out) ? -1 : 0;
}
