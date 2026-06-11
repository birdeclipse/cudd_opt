#include "bdec.h"
#include <stdlib.h>

void Bdec_DefaultOptions(BdecOptions *o) {
    o->max_support = 8;
    o->max_shared = 4;
    o->max_cubes = 1024;
    o->enable_pattern = 1;
    o->timeout_ms = 0;
}

BdecResult *Bdec_ResultNew(DdManager *dd) {
    BdecResult *r = calloc(1, sizeof(*r));
    if (!r) return NULL;
    r->dd = dd;
    return r;
}

void Bdec_ResultFree(BdecResult *r) {
    if (!r) return;
    for (int i = 0; i < r->n; i++)
        Cudd_RecursiveDeref(r->dd, r->c[i].bdd);
    if (r->residual) Cudd_RecursiveDeref(r->dd, r->residual);
    free(r->c);
    free(r);
}

int Bdec_ResultAdd(BdecResult *r, DdNode *f, int phase) {
    if (r->n == r->cap) {
        int ncap = r->cap ? r->cap * 2 : 16;
        BdecConstraint *nc = realloc(r->c, ncap * sizeof(*nc));
        if (!nc) return -1;
        r->c = nc;
        r->cap = ncap;
    }
    Cudd_Ref(f);
    r->c[r->n].bdd = f;
    r->c[r->n].phase = phase;
    r->c[r->n].pattern = BDEC_PAT_NONE;
    r->n++;
    r->exact = 0;
    return 0;
}

int Bdec_ResultSetResidual(BdecResult *r, DdNode *f) {
    if (f) Cudd_Ref(f);
    if (r->residual) Cudd_RecursiveDeref(r->dd, r->residual);
    r->residual = f;
    r->exact = 0;
    return 0;
}

DdNode *Bdec_Conjoin(BdecResult *r) {
    DdManager *dd = r->dd;
    DdNode *acc = Cudd_ReadOne(dd);
    Cudd_Ref(acc);
    for (int i = 0; i < r->n; i++) {
        DdNode *t = Cudd_bddAnd(dd, acc, r->c[i].bdd);
        if (!t) { Cudd_RecursiveDeref(dd, acc); return NULL; }
        Cudd_Ref(t);
        Cudd_RecursiveDeref(dd, acc);
        acc = t;
    }
    if (r->residual) {
        DdNode *t = Cudd_bddAnd(dd, acc, r->residual);
        if (!t) { Cudd_RecursiveDeref(dd, acc); return NULL; }
        Cudd_Ref(t);
        Cudd_RecursiveDeref(dd, acc);
        acc = t;
    }
    return acc;
}

int Bdec_Verify(BdecResult *r, DdNode *F) {
    DdNode *conj = Bdec_Conjoin(r);
    if (!conj) { r->exact = 0; return 0; }
    r->exact = (conj == F);
    Cudd_RecursiveDeref(r->dd, conj);
    return r->exact;
}
