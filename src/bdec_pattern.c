#include "bdec_pattern.h"

/* Weak stubs: the template library lands in Task 10. */

BdecPattern BdecRecognize(DdManager *dd, DdNode *f) {
    (void)dd; (void)f;
    return BDEC_PAT_NONE;
}

void BdecRecognizeAll(DdManager *dd, BdecResult *r) {
    for (int i = 0; i < r->n; i++) {
        if (r->c[i].pattern != BDEC_PAT_NONE) continue;
        r->c[i].pattern = BdecRecognize(dd, r->c[i].bdd);
    }
}
