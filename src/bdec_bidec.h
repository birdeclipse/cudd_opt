#ifndef BDEC_BIDEC_H
#define BDEC_BIDEC_H
#include "bdec.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Recursively decompose block B; leaves appended to r (phase 2),
   stubborn blocks AND'ed into r->residual.
   On return 0, r is exact w.r.t. B (leaves added here ∧ residual
   contribution == B).
   Returns -1 on unrecoverable CUDD failure; r may then hold partial
   leaves without the matching residual — the caller must discard r or
   fall back to a whole-F residual to restore exactness. */
int BdecBidecompose(DdManager *dd, DdNode *B, BdecResult *r,
                    const BdecOptions *o, int depth);

#ifdef __cplusplus
}
#endif
#endif
