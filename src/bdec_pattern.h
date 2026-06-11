#ifndef BDEC_PATTERN_H
#define BDEC_PATTERN_H
#include "bdec.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Recognize f against template library. BDEC_PAT_NONE if no match. */
BdecPattern BdecRecognize(DdManager *dd, DdNode *f);

/* Tag every constraint in r that still has BDEC_PAT_NONE. */
void BdecRecognizeAll(DdManager *dd, BdecResult *r);

#ifdef __cplusplus
}
#endif
#endif
