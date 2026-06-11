#include "bdec_peel.h"
#include <stdlib.h>

int BdecPeelConstants(DdManager *dd, DdNode **F, BdecResult *r) {
    int count = 0, changed = 1;
    while (changed) {
        changed = 0;
        int *sup = NULL;
        int n = Cudd_SupportIndices(dd, *F, &sup);
        if (n < 0) return -1;
        for (int i = 0; i < n; i++) {
            DdNode *x = Cudd_bddIthVar(dd, sup[i]);
            DdNode *lit = NULL;
            if (Cudd_bddLeq(dd, *F, x))                lit = x;
            else if (Cudd_bddLeq(dd, *F, Cudd_Not(x))) lit = Cudd_Not(x);
            if (!lit) continue;
            DdNode *nf = Cudd_Cofactor(dd, *F, lit);
            if (!nf) { free(sup); return -1; }
            Cudd_Ref(nf);
            if (Bdec_ResultAdd(r, lit, 0) != 0) {
                Cudd_RecursiveDeref(dd, nf); free(sup); return -1;
            }
            r->c[r->n - 1].pattern = BDEC_PAT_CONST;
            Cudd_RecursiveDeref(dd, *F);
            *F = nf;
            count++; changed = 1;
        }
        free(sup);
    }
    return count;
}

/* Try to peel a forced relation between support vars xi and yj.
   If F => (x<->y), emit x<->y and substitute y:=x; if F => (x^y), emit
   x^y and substitute y:=!x. try_eq/try_neq gate the (expensive)
   containment tests from the caller's signature pruning. Returns 1 if
   peeled (constraint appended, *F replaced), 0 if no relation, -1 on
   CUDD failure (*F unchanged). */
static int PeelTryPair(DdManager *dd, DdNode **F, BdecResult *r,
                       int xi, int yj, int try_eq, int try_neq) {
    DdNode *x = Cudd_bddIthVar(dd, xi);
    DdNode *y = Cudd_bddIthVar(dd, yj);
    DdNode *rel = NULL;             /* peeled constraint, ref'd */
    DdNode *sub = NULL;             /* substituted for y in F */
    BdecPattern pat = BDEC_PAT_NONE;
    if (try_eq) {
        DdNode *xnor = Cudd_bddXnor(dd, x, y);
        if (!xnor) return -1;
        Cudd_Ref(xnor);
        if (Cudd_bddLeq(dd, *F, xnor)) {
            rel = xnor; pat = BDEC_PAT_EQ; sub = x;
        } else Cudd_RecursiveDeref(dd, xnor);
    }
    if (!rel && try_neq) {
        DdNode *xor_ = Cudd_bddXor(dd, x, y);
        if (!xor_) return -1;
        Cudd_Ref(xor_);
        if (Cudd_bddLeq(dd, *F, xor_)) {
            rel = xor_; pat = BDEC_PAT_NEQ; sub = Cudd_Not(x);
        } else Cudd_RecursiveDeref(dd, xor_);
    }
    if (!rel) return 0;
    DdNode *nf = Cudd_bddCompose(dd, *F, sub, yj);
    if (!nf) { Cudd_RecursiveDeref(dd, rel); return -1; }
    Cudd_Ref(nf);
    if (Bdec_ResultAdd(r, rel, 0) != 0) {
        Cudd_RecursiveDeref(dd, rel);
        Cudd_RecursiveDeref(dd, nf);
        return -1;
    }
    r->c[r->n - 1].pattern = pat;
    Cudd_RecursiveDeref(dd, rel);   /* Add took its own ref */
    Cudd_RecursiveDeref(dd, *F);
    *F = nf;
    return 1;
}

int BdecPeelEquivalences(DdManager *dd, DdNode **F, BdecResult *r) {
    int count = 0, changed = 1;
    int nv = Cudd_ReadSize(dd);
    while (changed) {
        changed = 0;
        int *sup = NULL;
        int n = Cudd_SupportIndices(dd, *F, &sup);
        if (n < 0) return -1;
        if (n < 2) { free(sup); break; }
        /* Signature pruning: sig[i] = |F & xi| (minterms over nv vars).
           F => (x<->y) forces sig[x]==sig[y]; F => (x^y) forces
           sig[x]+sig[y]==|F|. Counts are dyadic, exact in double. */
        double *sig = malloc(n * sizeof(double));
        if (!sig) { free(sup); return -1; }
        double total = Cudd_CountMinterm(dd, *F, nv);
        for (int i = 0; i < n; i++) {
            DdNode *fx = Cudd_bddAnd(dd, *F, Cudd_bddIthVar(dd, sup[i]));
            if (!fx) { free(sig); free(sup); return -1; }
            Cudd_Ref(fx);
            sig[i] = Cudd_CountMinterm(dd, fx, nv);
            Cudd_RecursiveDeref(dd, fx);
        }
        for (int i = 0; i < n && !changed; i++) {
            for (int j = i + 1; j < n && !changed; j++) {
                int hit = PeelTryPair(dd, F, r, sup[i], sup[j],
                                      sig[i] == sig[j],
                                      sig[i] + sig[j] == total);
                if (hit < 0) { free(sig); free(sup); return -1; }
                if (hit) { count++; changed = 1; }
            }
        }
        free(sig); free(sup);
    }
    return count;
}
/* Test whether support var xi is functionally determined by F, i.e.
   F|x=0 ∧ F|x=1 == 0 (no assignment of the remaining vars admits both
   x values). If so, F ≡ (∃x.F) ∧ (x <-> g) for any Skolem g in
   [F|x=1, ¬F|x=0]. On hit stores ref'd *f1p (= F|x=1) and *carep
   (= ∃x.F = F|x=1 ∨ F|x=0, the reduced F) and returns 1; returns 0 if
   not determined, -1 on CUDD failure (nothing stored). The expensive
   Skolem compaction is deferred to the caller, which runs it once for
   the winning candidate only. */
static int PeelTryDetermined(DdManager *dd, DdNode *F, int xi,
                             DdNode **f1p, DdNode **carep) {
    DdNode *x = Cudd_bddIthVar(dd, xi);
    DdNode *f1 = Cudd_Cofactor(dd, F, x);
    if (!f1) return -1;
    Cudd_Ref(f1);
    DdNode *f0 = Cudd_Cofactor(dd, F, Cudd_Not(x));
    if (!f0) { Cudd_RecursiveDeref(dd, f1); return -1; }
    Cudd_Ref(f0);
    DdNode *both = Cudd_bddAnd(dd, f1, f0);
    if (!both) {
        Cudd_RecursiveDeref(dd, f1); Cudd_RecursiveDeref(dd, f0);
        return -1;
    }
    Cudd_Ref(both);
    int det = (both == Cudd_ReadLogicZero(dd));
    Cudd_RecursiveDeref(dd, both);
    if (!det) {
        Cudd_RecursiveDeref(dd, f1); Cudd_RecursiveDeref(dd, f0);
        return 0;
    }
    DdNode *care = Cudd_bddOr(dd, f1, f0);
    if (!care) {
        Cudd_RecursiveDeref(dd, f1); Cudd_RecursiveDeref(dd, f0);
        return -1;
    }
    Cudd_Ref(care);
    Cudd_RecursiveDeref(dd, f0);
    *f1p = f1; *carep = care;
    return 1;
}

int BdecPeelDetermined(DdManager *dd, DdNode **F, BdecResult *r) {
    int count = 0, changed = 1;
    while (changed) {
        changed = 0;
        int *sup = NULL;
        int n = Cudd_SupportIndices(dd, *F, &sup);
        if (n < 0) return -1;
        /* Scan all determined candidates; keep the one with the
           smallest care-set support as a cheap PROXY for the Skolem's
           support (smallest-support-first intent), then rescan
           (peeling changes determinedness of the remaining vars).
           The expensive LICompaction runs exactly once per peel
           round, on the winner only — not once per candidate. */
        int best_xi = -1, best_sz = 0;
        DdNode *best_f1 = NULL, *best_care = NULL;
        for (int i = 0; i < n; i++) {
            DdNode *f1, *care;
            int hit = PeelTryDetermined(dd, *F, sup[i], &f1, &care);
            if (hit < 0) {
                if (best_f1) {
                    Cudd_RecursiveDeref(dd, best_f1);
                    Cudd_RecursiveDeref(dd, best_care);
                }
                free(sup);
                return -1;
            }
            if (!hit) continue;
            int sz = Cudd_SupportSize(dd, care);
            if (best_xi < 0 || sz < best_sz) {
                if (best_f1) {
                    Cudd_RecursiveDeref(dd, best_f1);
                    Cudd_RecursiveDeref(dd, best_care);
                }
                best_xi = sup[i]; best_sz = sz;
                best_f1 = f1; best_care = care;
            } else {
                Cudd_RecursiveDeref(dd, f1);
                Cudd_RecursiveDeref(dd, care);
            }
        }
        free(sup);
        if (best_xi < 0) continue;          /* no candidate: fixpoint */
        DdNode *g = Cudd_bddLICompaction(dd, best_f1, best_care);
        if (!g) {
            Cudd_RecursiveDeref(dd, best_f1);
            Cudd_RecursiveDeref(dd, best_care);
            return -1;
        }
        Cudd_Ref(g);
        Cudd_RecursiveDeref(dd, best_f1);
        DdNode *x = Cudd_bddIthVar(dd, best_xi);
        DdNode *defc = Cudd_bddXnor(dd, x, g);
        if (!defc) {
            Cudd_RecursiveDeref(dd, g);
            Cudd_RecursiveDeref(dd, best_care);
            return -1;
        }
        Cudd_Ref(defc);
        Cudd_RecursiveDeref(dd, g);
        /* phase-0 DEF constraints are exempt from max_support leaf
           bound by design (exact cheap win; support = {x} ∪ support(g)) */
        if (Bdec_ResultAdd(r, defc, 0) != 0) {
            Cudd_RecursiveDeref(dd, defc);
            Cudd_RecursiveDeref(dd, best_care);
            return -1;
        }
        r->c[r->n - 1].pattern = BDEC_PAT_DEF;
        Cudd_RecursiveDeref(dd, defc);      /* Add took its own ref */
        Cudd_RecursiveDeref(dd, *F);
        *F = best_care;                     /* already ref'd; = ∃x.F */
        count++; changed = 1;
    }
    return count;
}

int BdecPeelFixpoint(DdManager *dd, DdNode **F, BdecResult *r) {
    /* Equivalences before determined: x<->y pairs surface as cheap EQ
       constraints, not degenerate Skolem defs. A determined peel can
       expose new constants, hence the outer loop. */
    int total = 0;
    for (;;) {
        int ch = 0, k;
        if ((k = BdecPeelConstants(dd, F, r)) < 0) return -1;
        ch += k;
        if ((k = BdecPeelEquivalences(dd, F, r)) < 0) return -1;
        ch += k;
        if ((k = BdecPeelDetermined(dd, F, r)) < 0) return -1;
        ch += k;
        if (!ch) break;
        total += ch;
    }
    return total;
}
