#include "bdec_bidec.h"
#include "bdec_dsd.h"
#include "bdec_partition.h"
#include <stdlib.h>

#define BDEC_MAX_DEPTH 64

/* AND B into r->residual (or set it if empty). Keeps exactness: the
   residual always absorbs whatever could not be decomposed. */
static int push_residual(DdManager *dd, DdNode *B, BdecResult *r) {
    if (!r->residual) return Bdec_ResultSetResidual(r, B);
    DdNode *t = Cudd_bddAnd(dd, r->residual, B);
    if (!t) return -1;
    Cudd_Ref(t);
    int rc = Bdec_ResultSetResidual(r, t);
    Cudd_RecursiveDeref(dd, t);
    return rc;
}

/* Recurse into split parts; derefs each part and frees the array.
   Later children gated on earlier success (don't keep mutating r
   after an unrecoverable failure — caller discards r anyway). */
static int recurse_parts(DdManager *dd, DdNode **parts, int np,
                         BdecResult *r, const BdecOptions *o, int depth) {
    int err = 0;
    for (int i = 0; i < np; i++) {
        if (!err && BdecBidecompose(dd, parts[i], r, o, depth + 1) != 0)
            err = 1;
        Cudd_RecursiveDeref(dd, parts[i]);
    }
    free(parts);
    return err ? -1 : 0;
}

int BdecBidecompose(DdManager *dd, DdNode *B, BdecResult *r,
                    const BdecOptions *o, int depth) {
    if (B == Cudd_ReadOne(dd)) return 0;
    int supsz = Cudd_SupportSize(dd, B);
    if (supsz <= o->max_support) return Bdec_ResultAdd(r, B, 2);
    /* depth cap = exactness-safe quality fallback; deep unbalanced split
       chains land in residual rather than recursing unboundedly */
    if (depth > BDEC_MAX_DEPTH) return push_residual(dd, B, r);

    BdecGraph *g = BdecGraphBuild(dd, B, o->max_cubes);
    if (!g) return push_residual(dd, B, r);

    /* phase 1: free disjoint split */
    DdNode **parts = NULL; int np = 0;
    int rc = BdecDisjointSplit(dd, B, g, &parts, &np);
    if (rc < 0) { BdecGraphFree(g); return push_residual(dd, B, r); }
    if (rc >= 2) {
        BdecGraphFree(g);
        return recurse_parts(dd, parts, np, r, o, depth);
    }

    /* phase 1b: order-boundary exact split — heuristic-free. The cube
       graph is near-complete across truly independent blocks (every
       BDD path sets vars of all blocks non-dash), so the component
       split above can miss them; a cut at a BDD-order boundary still
       finds any block boundary aligned with the variable order. */
    rc = BdecOrderBoundarySplit(dd, B, &parts, &np);
    if (rc < 0) { BdecGraphFree(g); return push_residual(dd, B, r); }
    if (rc >= 2) {
        BdecGraphFree(g);
        return recurse_parts(dd, parts, np, r, o, depth);
    }

    /* phase 2: grow shared set X_C until the remaining active graph
       splits and the projection pair is exact */
    int *active = malloc(g->n * sizeof(int));
    int *comp   = malloc(g->n * sizeof(int));
    int *keep   = malloc(g->n * sizeof(int));
    if (!active || !comp || !keep) {
        free(active); free(comp); free(keep);
        BdecGraphFree(g);
        return push_residual(dd, B, r);
    }
    for (int i = 0; i < g->n; i++) active[i] = 1;
    int nshared = 0, done = 0;

    while (!done && nshared < o->max_shared) {
        int cut = BdecGraphPickCutVar(g, active);
        if (cut < 0) break;
        active[cut] = 0;            /* cut var joins shared set X_C */
        nshared++;
        int k = BdecGraphComponents(g, active, comp);
        if (k < 2) continue;        /* (also skips k==-1 alloc failure) */

        /* X_A = component 0 (+ shared), X_B = rest (+ shared).
           !active[i] is checked first, so comp[i]==-1 (inactive) is
           never consulted for shared vars. */
        for (int i = 0; i < g->n; i++)
            keep[i] = (!active[i]) || (comp[i] == 0);   /* keep X_A ∪ X_C */
        DdNode *cubeB = BdecVarsCube(dd, g, keep);      /* abstract X_B  */
        for (int i = 0; i < g->n; i++)
            keep[i] = (!active[i]) || (comp[i] != 0);   /* keep X_B ∪ X_C */
        DdNode *cubeA = BdecVarsCube(dd, g, keep);      /* abstract X_A  */
        if (!cubeA || !cubeB) {
            if (cubeA) Cudd_RecursiveDeref(dd, cubeA);
            if (cubeB) Cudd_RecursiveDeref(dd, cubeB);
            break;
        }
        DdNode *FA = Cudd_bddExistAbstract(dd, B, cubeB);
        if (FA) Cudd_Ref(FA);
        DdNode *FB = Cudd_bddExistAbstract(dd, B, cubeA);
        if (FB) Cudd_Ref(FB);
        Cudd_RecursiveDeref(dd, cubeA);
        Cudd_RecursiveDeref(dd, cubeB);
        if (!FA || !FB) {
            if (FA) Cudd_RecursiveDeref(dd, FA);
            if (FB) Cudd_RecursiveDeref(dd, FB);
            break;
        }
        DdNode *conj = Cudd_bddAnd(dd, FA, FB);
        if (!conj) {                /* memout: stop growing against a
                                       degraded CUDD, fall back to residual */
            Cudd_RecursiveDeref(dd, FA);
            Cudd_RecursiveDeref(dd, FB);
            break;
        }
        Cudd_Ref(conj);
        int exact = (conj == B);
        Cudd_RecursiveDeref(dd, conj);
        if (exact) {
            /* FA keeps X_A ∪ X_C, strictly smaller support than B
               (k>=2 means X_B nonempty), so the recursion terminates;
               BDEC_MAX_DEPTH is only a backstop. */
            int e1 = BdecBidecompose(dd, FA, r, o, depth + 1);
            int e2 = e1 == 0 ? BdecBidecompose(dd, FB, r, o, depth + 1) : 0;
            Cudd_RecursiveDeref(dd, FA);
            Cudd_RecursiveDeref(dd, FB);
            done = 1;
            if (e1 != 0 || e2 != 0) {
                free(active); free(comp); free(keep); BdecGraphFree(g);
                return -1;   /* r partial; caller falls back (see .h) */
            }
        } else {
            Cudd_RecursiveDeref(dd, FA);
            Cudd_RecursiveDeref(dd, FB);
        }
    }
    free(active); free(comp); free(keep);
    BdecGraphFree(g);
    if (done) return 0;
    return push_residual(dd, B, r);   /* stubborn */
}
