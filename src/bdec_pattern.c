#include "bdec_pattern.h"
#include <stdlib.h>

/* Template library: build the candidate BDD over f's support and compare
   pointers (canonical BDDs => pointer equality is functional equality;
   Cudd_Not(t) covers the complement-edge polarity). Support is small
   (<= max_support, default 8), so template construction is cheap. */

static DdNode *tmpl_parity(DdManager *dd, int *sup, int n) {
    DdNode *acc = Cudd_ReadLogicZero(dd); Cudd_Ref(acc);
    for (int i = 0; i < n; i++) {
        DdNode *t = Cudd_bddXor(dd, acc, Cudd_bddIthVar(dd, sup[i]));
        if (!t) { Cudd_RecursiveDeref(dd, acc); return NULL; }
        Cudd_Ref(t); Cudd_RecursiveDeref(dd, acc); acc = t;
    }
    return acc;
}

static DdNode *tmpl_atmostone(DdManager *dd, int *sup, int n) {
    DdNode *acc = Cudd_ReadOne(dd); Cudd_Ref(acc);
    for (int i = 0; i < n; i++)
        for (int j = i + 1; j < n; j++) {
            DdNode *nand = Cudd_bddNand(dd, Cudd_bddIthVar(dd, sup[i]),
                                            Cudd_bddIthVar(dd, sup[j]));
            if (!nand) { Cudd_RecursiveDeref(dd, acc); return NULL; }
            Cudd_Ref(nand);
            DdNode *t = Cudd_bddAnd(dd, acc, nand);
            if (!t) { Cudd_RecursiveDeref(dd, nand);
                      Cudd_RecursiveDeref(dd, acc); return NULL; }
            Cudd_Ref(t);
            Cudd_RecursiveDeref(dd, nand); Cudd_RecursiveDeref(dd, acc);
            acc = t;
        }
    return acc;
}

static DdNode *tmpl_onehot(DdManager *dd, int *sup, int n) {
    DdNode *amo = tmpl_atmostone(dd, sup, n);
    if (!amo) return NULL;
    DdNode *any = Cudd_ReadLogicZero(dd); Cudd_Ref(any);
    for (int i = 0; i < n; i++) {
        DdNode *t = Cudd_bddOr(dd, any, Cudd_bddIthVar(dd, sup[i]));
        if (!t) { Cudd_RecursiveDeref(dd, any);
                  Cudd_RecursiveDeref(dd, amo); return NULL; }
        Cudd_Ref(t); Cudd_RecursiveDeref(dd, any); any = t;
    }
    DdNode *oh = Cudd_bddAnd(dd, amo, any);
    if (oh) Cudd_Ref(oh);
    Cudd_RecursiveDeref(dd, amo); Cudd_RecursiveDeref(dd, any);
    return oh;
}

BdecPattern BdecRecognize(DdManager *dd, DdNode *f) {
    int *sup = NULL;
    int n = Cudd_SupportIndices(dd, f, &sup);
    if (n <= 0) { free(sup); return BDEC_PAT_NONE; }

    /* k=1: a non-constant BDD over one var is x or !x */
    if (n == 1) { free(sup); return BDEC_PAT_CONST; }

    if (n == 2) {
        BdecPattern res = BDEC_PAT_NONE;
        DdNode *x = Cudd_bddIthVar(dd, sup[0]);
        DdNode *y = Cudd_bddIthVar(dd, sup[1]);
        DdNode *t = Cudd_bddXnor(dd, x, y);
        if (t) {
            Cudd_Ref(t);
            if (f == t) res = BDEC_PAT_EQ;
            else if (f == Cudd_Not(t)) res = BDEC_PAT_NEQ;
            Cudd_RecursiveDeref(dd, t);
        }
        if (res == BDEC_PAT_NONE) {
            /* the four OR-of-two-literals forms (!x|y etc.) */
            DdNode *lits0[2] = {x, Cudd_Not(x)};
            DdNode *lits1[2] = {y, Cudd_Not(y)};
            for (int i = 0; i < 2 && res == BDEC_PAT_NONE; i++)
                for (int j = 0; j < 2 && res == BDEC_PAT_NONE; j++) {
                    t = Cudd_bddOr(dd, lits0[i], lits1[j]);
                    if (!t) continue;
                    Cudd_Ref(t);
                    /* all 4 OR-of-literal orientations collapse to
                       IMPL; emitter re-derives signs from the BDD */
                    if (f == t) res = BDEC_PAT_IMPL;
                    Cudd_RecursiveDeref(dd, t);
                }
        }
        free(sup);
        return res;
    }

    /* k >= 3 */
    BdecPattern res = BDEC_PAT_NONE;
    DdNode *t = tmpl_parity(dd, sup, n);
    if (t) {
        if (f == t || f == Cudd_Not(t)) res = BDEC_PAT_PARITY;
        Cudd_RecursiveDeref(dd, t);
    }
    if (res == BDEC_PAT_NONE && (t = tmpl_onehot(dd, sup, n)) != NULL) {
        if (f == t) res = BDEC_PAT_ONEHOT;
        Cudd_RecursiveDeref(dd, t);
    }
    if (res == BDEC_PAT_NONE && (t = tmpl_atmostone(dd, sup, n)) != NULL) {
        if (f == t) res = BDEC_PAT_ATMOSTONE;
        Cudd_RecursiveDeref(dd, t);
    }
    free(sup);
    return res;
}

void BdecRecognizeAll(DdManager *dd, BdecResult *r) {
    for (int i = 0; i < r->n; i++) {
        if (r->c[i].pattern != BDEC_PAT_NONE) continue;
        r->c[i].pattern = BdecRecognize(dd, r->c[i].bdd);
    }
}
