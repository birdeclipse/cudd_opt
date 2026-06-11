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

/* Try exact 2-way split at each BDD-order boundary of B's support:
   vars sorted by current order position; for boundary b, G = ∃bottom.B,
   H = ∃top.B; success iff G ∧ H == B (pointer). First hit wins.
   Returns 2 with parts_out = {G,H} ref'd, 0 if no boundary splits,
   -1 on CUDD failure. */
int BdecOrderBoundarySplit(DdManager *dd, DdNode *B,
                           DdNode ***parts_out, int *nparts_out);

#ifdef __cplusplus
}
#endif
#endif
