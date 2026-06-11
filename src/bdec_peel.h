#ifndef BDEC_PEEL_H
#define BDEC_PEEL_H
#include "bdec.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Each function appends peeled constraints to r and replaces *F with the
   reduced BDD (old *F deref'd, new *F ref'd). Returns #peeled, -1 on CUDD
   failure (in which case *F is unchanged for the failing step). */
int BdecPeelConstants(DdManager *dd, DdNode **F, BdecResult *r);
int BdecPeelEquivalences(DdManager *dd, DdNode **F, BdecResult *r);
int BdecPeelDetermined(DdManager *dd, DdNode **F, BdecResult *r);
int BdecPeelFixpoint(DdManager *dd, DdNode **F, BdecResult *r);

#ifdef __cplusplus
}
#endif
#endif
