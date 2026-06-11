#ifndef BDEC_SVA_H
#define BDEC_SVA_H
#include "bdec.h"

#ifdef __cplusplus
extern "C" {
#endif

/* names: array indexed by CUDD var index; NULL entries (or NULL array)
   fall back to "v<idx>". Emits one `assume property (...);` per
   constraint. Pattern-tagged constraints get structured expressions,
   untagged ones a sum-of-products from cube enumeration.
   Returns 0 ok, -1 on failure. */
int BdecSvaEmit(DdManager *dd, const BdecResult *r,
                char *const *names, FILE *out);

/* Single-BDD boolean expression printer (SOP via cubes), shared with
   smt2 emitter tests. Returns 0 ok. */
int BdecSopPrint(DdManager *dd, DdNode *f, char *const *names, FILE *out);

#ifdef __cplusplus
}
#endif
#endif
