#ifndef BDEC_DSD_H
#define BDEC_DSD_H
#include "bdec.h"
#include "bdec_partition.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Exact conjunctive split of F along graph components.
   On success returns k>=2, fills *parts_out with k ref'd BDDs (caller
   frees array and derefs each). Returns 0 if no exact disjoint split,
   -1 on CUDD failure. */
int BdecDisjointSplit(DdManager *dd, DdNode *F, const BdecGraph *g,
                      DdNode ***parts_out, int *nparts_out);

/* Helper used here and by bidec: cube of all graph vars where
   keep[i]==0 (i.e. the vars to abstract). Ref'd. NULL on failure. */
DdNode *BdecVarsCube(DdManager *dd, const BdecGraph *g, const int *keep);

#ifdef __cplusplus
}
#endif
#endif
