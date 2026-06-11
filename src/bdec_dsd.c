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

#define BDEC_BOUNDARY_MAX_SUPPORT 256

typedef struct { int perm, idx; } BdecOrdVar;

static int bdec_ordvar_cmp(const void *a, const void *b) {
    const BdecOrdVar *x = a, *y = b;
    return (x->perm > y->perm) - (x->perm < y->perm);
}

int BdecOrderBoundarySplit(DdManager *dd, DdNode *B,
                           DdNode ***parts_out, int *nparts_out) {
    int *vars = NULL;
    int n = Cudd_SupportIndices(dd, B, &vars);
    if (n < 0) return -1;   /* CUDD_OUT_OF_MEM */
    if (n < 2) { free(vars); return 0; }
    /* cost guard: boundary probing is O(n) quantification pairs; huge
       blocks rely on phase-2 + timeout instead */
    if (n > BDEC_BOUNDARY_MAX_SUPPORT) { free(vars); return 0; }

    BdecOrdVar *ov = malloc((size_t)n * sizeof(BdecOrdVar));
    if (!ov) { free(vars); return -1; }
    for (int i = 0; i < n; i++) {
        ov[i].idx = vars[i];
        ov[i].perm = Cudd_ReadPerm(dd, vars[i]);
    }
    free(vars);
    qsort(ov, (size_t)n, sizeof(BdecOrdVar), bdec_ordvar_cmp);

    /* suffix[i] = cube of ov[i..n-1] (suffix[n] = ONE), all ref'd;
       built once so each boundary costs O(1) cube work */
    DdNode **suffix = malloc(((size_t)n + 1) * sizeof(DdNode *));
    if (!suffix) { free(ov); return -1; }
    suffix[n] = Cudd_ReadOne(dd);
    Cudd_Ref(suffix[n]);
    for (int i = n - 1; i >= 0; i--) {
        DdNode *t = Cudd_bddAnd(dd, Cudd_bddIthVar(dd, ov[i].idx),
                                suffix[i + 1]);
        if (!t) {
            for (int j = i + 1; j <= n; j++)
                Cudd_RecursiveDeref(dd, suffix[j]);
            free(suffix); free(ov);
            return -1;
        }
        Cudd_Ref(t);
        suffix[i] = t;
    }

    int ret = 0;
    DdNode *top = Cudd_ReadOne(dd);   /* prefix cube, grows by one var */
    Cudd_Ref(top);
    for (int b = 1; b < n && ret == 0; b++) {
        DdNode *t = Cudd_bddAnd(dd, top, Cudd_bddIthVar(dd, ov[b - 1].idx));
        if (!t) { ret = -1; break; }
        Cudd_Ref(t);
        Cudd_RecursiveDeref(dd, top);
        top = t;

        DdNode *G = Cudd_bddExistAbstract(dd, B, suffix[b]); /* keep top  */
        if (!G) { ret = -1; break; }
        Cudd_Ref(G);
        DdNode *H = Cudd_bddExistAbstract(dd, B, top);       /* keep bot  */
        if (!H) { Cudd_RecursiveDeref(dd, G); ret = -1; break; }
        Cudd_Ref(H);
        DdNode *conj = Cudd_bddAnd(dd, G, H);
        if (!conj) {
            Cudd_RecursiveDeref(dd, G);
            Cudd_RecursiveDeref(dd, H);
            ret = -1;
            break;
        }
        Cudd_Ref(conj);
        int exact = (conj == B);
        Cudd_RecursiveDeref(dd, conj);
        if (exact) {
            DdNode **parts = malloc(2 * sizeof(DdNode *));
            if (!parts) {
                Cudd_RecursiveDeref(dd, G);
                Cudd_RecursiveDeref(dd, H);
                ret = -1;
                break;
            }
            parts[0] = G; parts[1] = H;
            *parts_out = parts; *nparts_out = 2;
            ret = 2;
        } else {
            Cudd_RecursiveDeref(dd, G);
            Cudd_RecursiveDeref(dd, H);
        }
    }
    Cudd_RecursiveDeref(dd, top);
    for (int j = 0; j <= n; j++)
        Cudd_RecursiveDeref(dd, suffix[j]);
    free(suffix); free(ov);
    return ret;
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
