#ifndef BDEC_SVA_H
#define BDEC_SVA_H
#include "bdec.h"

#ifdef __cplusplus
extern "C" {
#endif

/* hard budget for SOP emission: a partial sum of cubes would be a
   semantically WEAKER constraint (unsound as an assumption), so
   over-budget expressions are rejected, never truncated */
#define BDEC_SVA_MAX_SOP_CUBES 1024

/* names: array indexed by CUDD var index; NULL entries (or NULL array)
   fall back to "v<idx>". Names are emitted verbatim and unescaped;
   caller must supply legal SystemVerilog identifiers or expressions
   (hierarchical names and bit-selects acceptable); no sanitization is
   performed. Emits one `assume property (...);` per constraint.
   Pattern-tagged constraints get structured expressions, untagged ones
   a sum-of-products from cube enumeration.
   Returns 0 ok, -1 on failure (also when an expression exceeds the
   cube budget; output then contains an explanatory comment in place
   of the expression). In-process integrations must treat a -1 return
   as a hard stop for the affected constraint set -- never fall back
   to emitting a subset (a partial assumption set is weaker, i.e.
   unsound). */
int BdecSvaEmit(DdManager *dd, const BdecResult *r,
                char *const *names, FILE *out);

/* Single-BDD boolean expression printer (SOP via cubes), shared with
   smt2 emitter tests. Returns 0 ok; -1 also when the expression
   exceeds the cube budget (BDEC_SVA_MAX_SOP_CUBES) — output then
   contains an explanatory comment in place of the expression. */
int BdecSopPrint(DdManager *dd, DdNode *f, char *const *names, FILE *out);

#ifdef __cplusplus
}
#endif
#endif
