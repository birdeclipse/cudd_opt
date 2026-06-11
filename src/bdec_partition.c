#include "bdec_partition.h"
#include <stdlib.h>

BdecGraph *BdecGraphBuild(DdManager *dd, DdNode *F, int max_cubes) {
    BdecGraph *g = calloc(1, sizeof(*g));
    if (!g) return NULL;
    g->n = Cudd_SupportIndices(dd, F, &g->vars);
    if (g->n < 0) { free(g); return NULL; }   /* CUDD_OUT_OF_MEM */
    size_t nn = (size_t)g->n * (size_t)g->n;
    g->w = calloc(nn ? nn : 1, sizeof(double));
    if (!g->w) { free(g->vars); free(g); return NULL; }
    if (g->n == 0) return g;   /* constant F: no edges possible */

    int *nd = malloc((size_t)g->n * sizeof(int));   /* non-dash positions */
    if (!nd) { BdecGraphFree(g); return NULL; }

    DdGen *gen;
    int *cube;
    CUDD_VALUE_TYPE val;
    int seen = 0;
    gen = Cudd_FirstCube(dd, F, &cube, &val);
    if (gen != NULL) {
        /* On F==zero the generator is non-NULL but empty; Cudd_NextCube
           must not be called on it (cf. Cudd_ForeachCube). */
        if (!Cudd_IsGenEmpty(gen)) {
            do {
                int ndn = 0;
                for (int i = 0; i < g->n; i++)
                    if (cube[g->vars[i]] != 2) nd[ndn++] = i;
                for (int a = 0; a < ndn; a++) {
                    for (int b = a + 1; b < ndn; b++) {
                        g->w[(size_t)nd[a] * (size_t)g->n + nd[b]] += 1.0;
                        g->w[(size_t)nd[b] * (size_t)g->n + nd[a]] += 1.0;
                    }
                }
                if (++seen >= max_cubes) break;
            } while (Cudd_NextCube(gen, &cube, &val));
        }
        Cudd_GenFree(gen);
    }
    free(nd);
    return g;
}

void BdecGraphFree(BdecGraph *g) {
    if (!g) return;
    free(g->vars); free(g->w); free(g);
}

int BdecGraphComponents(const BdecGraph *g, const int *active, int *comp) {
    if (g->n == 0) return 0;
    for (int i = 0; i < g->n; i++) comp[i] = -1;
    int k = 0;
    int *stack = malloc(g->n * sizeof(int));
    if (!stack) return -1;
    for (int s = 0; s < g->n; s++) {
        if (!active[s] || comp[s] != -1) continue;
        int top = 0;
        stack[top++] = s; comp[s] = k;
        while (top) {
            int u = stack[--top];
            for (int v = 0; v < g->n; v++) {
                if (!active[v] || comp[v] != -1) continue;
                if (g->w[(size_t)u * (size_t)g->n + v] > 0.0) {
                    comp[v] = k; stack[top++] = v;
                }
            }
        }
        k++;
    }
    free(stack);
    return k;
}

int BdecGraphPickCutVar(const BdecGraph *g, const int *active) {
    int best = -1; double bestd = -1.0;
    for (int i = 0; i < g->n; i++) {
        if (!active[i]) continue;
        double d = 0.0;
        for (int j = 0; j < g->n; j++)
            if (active[j]) d += g->w[(size_t)i * (size_t)g->n + j];
        if (d > bestd) { bestd = d; best = i; }
    }
    return best;
}
