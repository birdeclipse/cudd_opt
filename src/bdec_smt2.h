#ifndef BDEC_SMT2_H
#define BDEC_SMT2_H
#include "bdec.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Emit SMT-LIB2 equivalence check: (assert (not (= F (and C1..Ck R))))
   followed by (check-sat). Expected solver answer for an exact
   decomposition: unsat. Each BDD is encoded node-wise:
   one Bool constant per BDD node, (assert (= nK (ite vI hi lo))),
   complement edges as (not nJ). Linear in node count.
   Intended as an optional debug/cross-check emitter; very large BDDs
   produce proportionally large SMT2 and solver runtimes.
   The emitter does not require or trust r->exact; solver unsat is the
   equivalence result. */
int BdecSmt2EmitCheck(DdManager *dd, DdNode *F, const BdecResult *r,
                      FILE *out);

#ifdef __cplusplus
}
#endif
#endif
