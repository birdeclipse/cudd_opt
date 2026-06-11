/* SMT-LIB2 equivalence-check emitter.
   Node-wise BDD encoding: one Bool constant per (regular) BDD node,
   (assert (= nX (ite xI <then> <else>))), CUDD complement edges as
   (not nY). Linear in node count — no SOP explosion. Uses only the
   public CUDD API (Cudd_T/Cudd_E/Cudd_NodeReadIndex handle regular
   pointers internally); cuddInt.h is not required. */
#include "bdec_smt2.h"
#include <stdint.h>
#include <stdlib.h>

/* ---- visited set: open-addressing hash over regular node pointers ---- */

typedef struct {
    uintptr_t *slot;            /* 0 = empty (node pointers never NULL) */
    size_t     cap;             /* power of two */
    size_t     n;
} PtrSet;

static size_t ptrset_hash(uintptr_t k, size_t mask) {
    k >>= 4;                                   /* drop alignment zeros */
    k *= (uintptr_t)0x9E3779B97F4A7C15ULL;     /* Fibonacci mix */
    return (size_t)k & mask;
}

static int ptrset_init(PtrSet *s) {
    s->cap = 256;
    s->n = 0;
    s->slot = calloc(s->cap, sizeof(*s->slot));
    return s->slot ? 0 : -1;
}

static void ptrset_free(PtrSet *s) { free(s->slot); }

static int ptrset_contains(const PtrSet *s, uintptr_t k) {
    size_t mask = s->cap - 1, i = ptrset_hash(k, mask);
    while (s->slot[i]) {
        if (s->slot[i] == k) return 1;
        i = (i + 1) & mask;
    }
    return 0;
}

static int ptrset_grow(PtrSet *s) {
    size_t ncap = s->cap * 2, mask = ncap - 1;
    uintptr_t *nslot = calloc(ncap, sizeof(*nslot));
    if (!nslot) return -1;
    for (size_t j = 0; j < s->cap; j++) {
        uintptr_t k = s->slot[j];
        if (!k) continue;
        size_t i = ptrset_hash(k, mask);
        while (nslot[i]) i = (i + 1) & mask;
        nslot[i] = k;
    }
    free(s->slot);
    s->slot = nslot;
    s->cap = ncap;
    return 0;
}

static int ptrset_add(PtrSet *s, uintptr_t k) {
    if ((s->n + 1) * 2 > s->cap && ptrset_grow(s) < 0) return -1;
    size_t mask = s->cap - 1, i = ptrset_hash(k, mask);
    while (s->slot[i]) {
        if (s->slot[i] == k) return 0;
        i = (i + 1) & mask;
    }
    s->slot[i] = k;
    s->n++;
    return 0;
}

/* ---- reference printer: constant / complement aware ---- */

static void emit_ref(DdManager *dd, DdNode *f, FILE *out) {
    DdNode *reg = Cudd_Regular(f);
    if (Cudd_IsConstant(reg))
        fputs(f == Cudd_ReadOne(dd) ? "true" : "false", out);
    else if (Cudd_IsComplement(f))
        fprintf(out, "(not n%p)", (void *)reg);
    else
        fprintf(out, "n%p", (void *)reg);
}

/* ---- iterative post-order node emitter ---- */

typedef struct {
    DdNode *reg;                /* regular pointer */
    int     expanded;           /* 0: expand children, 1: emit */
} Frame;

typedef struct {
    Frame *v;
    size_t n, cap;
} Stack;

static int stack_push(Stack *st, DdNode *reg, int expanded) {
    if (st->n == st->cap) {
        size_t ncap = st->cap ? st->cap * 2 : 64;
        Frame *nv = realloc(st->v, ncap * sizeof(*nv));
        if (!nv) return -1;
        st->v = nv;
        st->cap = ncap;
    }
    st->v[st->n].reg = reg;
    st->v[st->n].expanded = expanded;
    st->n++;
    return 0;
}

/* Declare and define every internal node reachable from f, children
   strictly before parents (declare-const must precede use), each node
   once across calls (seen is shared between roots). Explicit stack:
   no C-stack recursion, safe for multi-million-node BDDs. */
static int emit_nodes(DdManager *dd, DdNode *f, PtrSet *seen, FILE *out) {
    DdNode *root = Cudd_Regular(f);
    Stack st = {0, 0, 0};
    int rc = 0;
    if (Cudd_IsConstant(root) || ptrset_contains(seen, (uintptr_t)root))
        return 0;
    if (stack_push(&st, root, 0) < 0) return -1;
    while (st.n > 0 && rc == 0) {
        Frame fr = st.v[--st.n];
        if (fr.expanded) {
            fprintf(out, "(declare-const n%p Bool)\n", (void *)fr.reg);
            fprintf(out, "(assert (= n%p (ite x%u ", (void *)fr.reg,
                    Cudd_NodeReadIndex(fr.reg));
            emit_ref(dd, Cudd_T(fr.reg), out);
            fputc(' ', out);
            emit_ref(dd, Cudd_E(fr.reg), out);
            fputs(")))\n", out);
            continue;
        }
        if (ptrset_contains(seen, (uintptr_t)fr.reg)) continue;
        if (ptrset_add(seen, (uintptr_t)fr.reg) < 0 ||
            stack_push(&st, fr.reg, 1) < 0) {
            rc = -1;
            break;
        }
        DdNode *kids[2] = {Cudd_T(fr.reg), Cudd_E(fr.reg)};
        for (int i = 0; i < 2 && rc == 0; i++) {
            DdNode *kreg = Cudd_Regular(kids[i]);
            if (Cudd_IsConstant(kreg)) continue;
            if (ptrset_contains(seen, (uintptr_t)kreg)) continue;
            if (stack_push(&st, kreg, 0) < 0) rc = -1;
        }
    }
    free(st.v);
    return rc;
}

/* ---- input variable declarations: union of supports ---- */

static int mark_support(DdManager *dd, DdNode *f, char *used, int size) {
    int *idx = NULL;
    int n = Cudd_SupportIndices(dd, f, &idx);
    if (n < 0) return -1;       /* CUDD_OUT_OF_MEM */
    for (int i = 0; i < n; i++)
        if (idx[i] >= 0 && idx[i] < size) used[idx[i]] = 1;
    free(idx);
    return 0;
}

int BdecSmt2EmitCheck(DdManager *dd, DdNode *F, const BdecResult *r,
                      FILE *out) {
    if (!dd || !F || !r || !out) return -1;

    int size = Cudd_ReadSize(dd);
    char *used = calloc(size > 0 ? (size_t)size : 1, 1);
    if (!used) return -1;
    int rc = mark_support(dd, F, used, size);
    for (int i = 0; rc == 0 && i < r->n; i++)
        rc = mark_support(dd, r->c[i].bdd, used, size);
    if (rc == 0 && r->residual)
        rc = mark_support(dd, r->residual, used, size);
    if (rc < 0) {
        free(used);
        return -1;
    }

    fputs("(set-logic QF_UF)\n", out);
    for (int i = 0; i < size; i++)
        if (used[i]) fprintf(out, "(declare-const x%u Bool)\n", (unsigned)i);
    free(used);

    PtrSet seen;
    if (ptrset_init(&seen) < 0) return -1;
    rc = emit_nodes(dd, F, &seen, out);
    for (int i = 0; rc == 0 && i < r->n; i++)
        rc = emit_nodes(dd, r->c[i].bdd, &seen, out);
    if (rc == 0 && r->residual)
        rc = emit_nodes(dd, r->residual, &seen, out);
    ptrset_free(&seen);
    if (rc < 0) return -1;

    /* (and true ...) keeps the conjunction well-formed for n == 0 */
    fputs("(assert (not (= ", out);
    emit_ref(dd, F, out);
    fputs(" (and true", out);
    for (int i = 0; i < r->n; i++) {
        fputc(' ', out);
        emit_ref(dd, r->c[i].bdd, out);
    }
    if (r->residual) {
        fputc(' ', out);
        emit_ref(dd, r->residual, out);
    }
    fputs("))))\n", out);
    fputs("(check-sat)\n", out);
    return ferror(out) ? -1 : 0;
}
