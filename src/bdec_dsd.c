#include "bdec_dsd.h"
#include <stdlib.h>

DdNode *BdecVarsCube(DdManager *dd, const BdecGraph *g, const int *keep) {
    DdNode *cube = Cudd_ReadOne(dd);
    Cudd_Ref(cube);
    for (int i = 0; i < g->n; i++) {
        if (keep[i]) continue;
        DdNode *t = Cudd_bddAnd(dd, cube, Cudd_bddIthVar(dd, g->vars[i]));
        if (!t) { Cudd_RecursiveDeref(dd, cube); return NULL; }
        Cudd_Ref(t);
        Cudd_RecursiveDeref(dd, cube);
        cube = t;
    }
    return cube;
}

int BdecDisjointSplit(DdManager *dd, DdNode *F, const BdecGraph *g,
                      DdNode ***parts_out, int *nparts_out) {
    if (g->n < 2) return 0;   /* nothing to split */
    int *active = malloc(g->n * sizeof(int));
    int *comp   = malloc(g->n * sizeof(int));
    int *keep   = malloc(g->n * sizeof(int));
    if (!active || !comp || !keep) { free(active); free(comp); free(keep); return -1; }
    for (int i = 0; i < g->n; i++) active[i] = 1;
    int k = BdecGraphComponents(g, active, comp);
    if (k < 0) { free(active); free(comp); free(keep); return -1; }
    if (k < 2) { free(active); free(comp); free(keep); return 0; }

    DdNode **parts = calloc(k, sizeof(DdNode *));
    if (!parts) { free(active); free(comp); free(keep); return -1; }
    DdNode *acc = Cudd_ReadOne(dd);
    Cudd_Ref(acc);
    for (int ci = 0; ci < k; ci++) {
        for (int i = 0; i < g->n; i++) keep[i] = (comp[i] == ci);
        DdNode *cube = BdecVarsCube(dd, g, keep);
        if (!cube) goto fail;
        DdNode *proj = Cudd_bddExistAbstract(dd, F, cube);
        Cudd_RecursiveDeref(dd, cube);
        if (!proj) goto fail;
        Cudd_Ref(proj);
        parts[ci] = proj;
        DdNode *t = Cudd_bddAnd(dd, acc, proj);
        if (!t) goto fail;
        Cudd_Ref(t);
        Cudd_RecursiveDeref(dd, acc);
        acc = t;
    }
    if (acc == F) {                 /* exact split verified */
        Cudd_RecursiveDeref(dd, acc);
        free(active); free(comp); free(keep);
        *parts_out = parts; *nparts_out = k;
        return k;
    }
    /* heuristic components were not truly independent: no split */
    Cudd_RecursiveDeref(dd, acc);
    for (int ci = 0; ci < k; ci++)
        if (parts[ci]) Cudd_RecursiveDeref(dd, parts[ci]);
    free(parts); free(active); free(comp); free(keep);
    return 0;
fail:
    Cudd_RecursiveDeref(dd, acc);
    for (int ci = 0; ci < k; ci++)
        if (parts[ci]) Cudd_RecursiveDeref(dd, parts[ci]);
    free(parts); free(active); free(comp); free(keep);
    return -1;
}
