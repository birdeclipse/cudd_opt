#ifndef BDEC_PARTITION_H
#define BDEC_PARTITION_H
#include "bdec.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int     n;       /* #support vars                 */
    int    *vars;    /* support indices, length n     */
    double *w;       /* n*n symmetric weight matrix   */
} BdecGraph;

/* Build interaction graph from up to max_cubes satisfying cubes of F:
   vars co-occurring (both non-dash) in a cube get +1 edge weight. */
BdecGraph *BdecGraphBuild(DdManager *dd, DdNode *F, int max_cubes);
void       BdecGraphFree(BdecGraph *g);

/* Connected components over active vars (active[i]!=0), edges w>0.
   comp[i] = component id in [0..k), -1 for inactive. Returns k. */
int BdecGraphComponents(const BdecGraph *g, const int *active, int *comp);

/* Highest weighted-degree active var (graph position, not var index).
   Returns -1 if none. */
int BdecGraphPickCutVar(const BdecGraph *g, const int *active);

#ifdef __cplusplus
}
#endif
#endif
