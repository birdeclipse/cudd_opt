#ifndef BDEC_H
#define BDEC_H
#include <stdio.h>
#include <stdlib.h>
#include "cudd.h"

typedef enum {
    BDEC_PAT_NONE = 0,
    BDEC_PAT_CONST,      /* forced literal            */
    BDEC_PAT_EQ,         /* x <-> y                   */
    BDEC_PAT_NEQ,        /* x ^ y                     */
    BDEC_PAT_DEF,        /* x <-> g(Y)  (Skolem)      */
    BDEC_PAT_PARITY,     /* xor over k vars (or neg)  */
    BDEC_PAT_ONEHOT,     /* exactly-one over k vars   */
    BDEC_PAT_ATMOSTONE,  /* <=1 over k vars           */
    BDEC_PAT_IMPL        /* literal implication (k=2) */
} BdecPattern;

typedef struct {
    int max_support;        /* leaf acceptance, default 8        */
    int max_shared;         /* bi-decomp shared-set cap, def 4   */
    int max_cubes;          /* cube sample cap for graph, 1024   */
    int enable_pattern;     /* default 1                         */
    unsigned long timeout_ms; /* whole-pipeline CUDD time limit, 0=off */
} BdecOptions;

void Bdec_DefaultOptions(BdecOptions *o);

typedef struct {
    DdNode     *bdd;        /* referenced */
    int         phase;      /* 0..3 source phase */
    BdecPattern pattern;
} BdecConstraint;

typedef struct {
    DdManager      *dd;
    BdecConstraint *c;
    int             n, cap;
    DdNode         *residual;   /* referenced, NULL if none */
    int             exact;      /* set by Bdec_Verify */
} BdecResult;

BdecResult *Bdec_ResultNew(DdManager *dd);
void        Bdec_ResultFree(BdecResult *r);
int         Bdec_ResultAdd(BdecResult *r, DdNode *f, int phase); /* refs f; 0 ok */
DdNode     *Bdec_Conjoin(BdecResult *r);   /* ref'd AND of all c[] and residual */
int         Bdec_Verify(BdecResult *r, DdNode *F); /* sets+returns r->exact */

BdecResult *Bdec_Decompose(DdManager *dd, DdNode *F, const BdecOptions *o);

#endif
