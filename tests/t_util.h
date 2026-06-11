#ifndef T_UTIL_H
#define T_UTIL_H
#include <stdio.h>
#include <stdlib.h>
#include "bdec.h"
#define CHECK(cond) do { if (!(cond)) { \
    fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
    exit(1); } } while (0)

/* exactly-one over v[0..n); ref'd */
static inline DdNode *onehot(DdManager *dd, DdNode **v, int n) {
    DdNode *any = Cudd_ReadLogicZero(dd); Cudd_Ref(any);
    DdNode *amo = Cudd_ReadOne(dd); Cudd_Ref(amo);
    for (int i = 0; i < n; i++) {
        DdNode *t = Cudd_bddOr(dd, any, v[i]); Cudd_Ref(t);
        Cudd_RecursiveDeref(dd, any); any = t;
        for (int j = i + 1; j < n; j++) {
            DdNode *nand = Cudd_bddNand(dd, v[i], v[j]); Cudd_Ref(nand);
            DdNode *t2 = Cudd_bddAnd(dd, amo, nand); Cudd_Ref(t2);
            Cudd_RecursiveDeref(dd, amo); Cudd_RecursiveDeref(dd, nand);
            amo = t2;
        }
    }
    DdNode *res = Cudd_bddAnd(dd, any, amo); Cudd_Ref(res);
    Cudd_RecursiveDeref(dd, any); Cudd_RecursiveDeref(dd, amo);
    return res;
}
#endif
