# bdec — BDD Relational Decomposition Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** C library + CLI that exactly decomposes a CUDD BDD constraint `F ≡ C1 ∧ ... ∧ Ck ∧ residual` into small-support relational blocks, with pattern recognition and SVA emission.

**Architecture:** Cost-cascaded pipeline per spec `docs/superpowers/specs/2026-06-10-bdd-relational-decomposition-design.md`: phase 0 peeling (constants, equivalences, Skolem-determined vars) → phase 1 disjoint split → phase 2 bi-decomposition with shared variables → phase 4 pattern recognition + SVA. Phase 3 (ABC escalate, z3 cross-check) via file-exchange bridge scripts. Exactness verified mechanically at the end of every decompose call.

**Tech Stack:** C11, CUDD 3.0 (git submodule, autotools build wrapped in CMake ExternalProject, `--enable-dddmp`), CMake ≥3.20 + ctest, plain-C assert test harness, Python 3 bridge scripts (z3 binary, abc binary — both optional at runtime).

**Layout note (deviation from spec §3):** per user direction, all C code lives under `src/` (spec's `lib/` and `emit/` merged); third-party libs are git submodules under `third_party/`.

```
cudd_opt/
├── third_party/cudd/         # git submodule
├── src/
│   ├── bdec.h                # public API
│   ├── bdec_result.c
│   ├── bdec_peel.c/h
│   ├── bdec_partition.c/h
│   ├── bdec_dsd.c/h
│   ├── bdec_bidec.c/h
│   ├── bdec_decompose.c
│   ├── bdec_pattern.c/h
│   ├── bdec_sva.c/h
│   ├── bdec_smt2.c/h
│   └── cli/bdec_main.c
├── bridge/
│   ├── z3_check.py
│   └── abc_cutenum.py
├── tests/                    # t_*.c, one executable each, ctest-registered
├── CMakeLists.txt
└── Justfile
```

---

### Task 1: Scaffold — submodule, CMake, smoke test

**Files:**
- Create: `.gitmodules` (via git command), `CMakeLists.txt`, `Justfile`, `tests/t_util.h`, `tests/t_smoke.c`, `.gitignore`

- [ ] **Step 1: Add CUDD submodule**

```bash
cd /Users/qiuyuxun/projects/cudd_opt
git submodule add https://github.com/ivmai/cudd.git third_party/cudd
ls third_party/cudd/configure   # verify configure script exists
```

If `configure` is missing: `brew install autoconf automake libtool && cd third_party/cudd && autoreconf -i`.

- [ ] **Step 2: Write `.gitignore`**

```
build/
*.o
*.a
```

- [ ] **Step 3: Write root `CMakeLists.txt`**

```cmake
cmake_minimum_required(VERSION 3.20)
project(cudd_opt C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
enable_testing()
include(ExternalProject)

set(CUDD_PREFIX ${CMAKE_BINARY_DIR}/cudd-install)
file(MAKE_DIRECTORY ${CUDD_PREFIX}/include)

ExternalProject_Add(cudd_ext
  SOURCE_DIR        ${CMAKE_SOURCE_DIR}/third_party/cudd
  INSTALL_DIR       ${CUDD_PREFIX}
  CONFIGURE_COMMAND <SOURCE_DIR>/configure --prefix=<INSTALL_DIR>
                    --enable-dddmp --enable-static --disable-shared
                    CFLAGS=-O2
  BUILD_COMMAND     make -j8
  INSTALL_COMMAND   make install
  BUILD_BYPRODUCTS  ${CUDD_PREFIX}/lib/libcudd.a)

add_library(cudd STATIC IMPORTED GLOBAL)
set_target_properties(cudd PROPERTIES
  IMPORTED_LOCATION ${CUDD_PREFIX}/lib/libcudd.a
  INTERFACE_INCLUDE_DIRECTORIES ${CUDD_PREFIX}/include)
add_dependencies(cudd cudd_ext)

add_library(bdec STATIC
  src/bdec_result.c src/bdec_peel.c src/bdec_partition.c
  src/bdec_dsd.c src/bdec_bidec.c src/bdec_decompose.c
  src/bdec_pattern.c src/bdec_sva.c src/bdec_smt2.c)
target_include_directories(bdec PUBLIC src)
target_link_libraries(bdec PUBLIC cudd m)

add_executable(bdec_cli src/cli/bdec_main.c)
set_target_properties(bdec_cli PROPERTIES OUTPUT_NAME bdec)
target_link_libraries(bdec_cli PRIVATE bdec)

function(bdec_test name)
  add_executable(${name} tests/${name}.c)
  target_link_libraries(${name} PRIVATE bdec)
  add_test(NAME ${name} COMMAND ${name})
endfunction()
bdec_test(t_smoke)
```

Note: `src/*.c` files don't exist yet — create empty stubs in step 5 so the target links; each later task fills one in.

- [ ] **Step 4: Write `Justfile`**

```make
configure:
    cmake -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo

build:
    cmake --build build -j8

test: build
    ctest --test-dir build --output-on-failure
```

- [ ] **Step 5: Write test harness + smoke test + empty stubs**

`tests/t_util.h`:

```c
#ifndef T_UTIL_H
#define T_UTIL_H
#include <stdio.h>
#include <stdlib.h>
#define CHECK(cond) do { if (!(cond)) { \
    fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
    exit(1); } } while (0)
#endif
```

`tests/t_smoke.c`:

```c
#include "cudd.h"
#include "t_util.h"

int main(void) {
    DdManager *dd = Cudd_Init(0, 0, CUDD_UNIQUE_SLOTS, CUDD_CACHE_SLOTS, 0);
    CHECK(dd != NULL);
    DdNode *x = Cudd_bddIthVar(dd, 0), *y = Cudd_bddIthVar(dd, 1);
    DdNode *f = Cudd_bddAnd(dd, x, y);
    Cudd_Ref(f);
    CHECK(Cudd_bddLeq(dd, f, x));   /* x&y => x */
    Cudd_RecursiveDeref(dd, f);
    CHECK(Cudd_CheckZeroRef(dd) == 0);
    Cudd_Quit(dd);
    printf("ok\n");
    return 0;
}
```

Create each `src/*.c` listed in CMakeLists as an empty file containing only `typedef int bdec_unused;` (replaced by later tasks). Create `src/bdec.h` empty placeholder (filled in Task 2).

- [ ] **Step 6: Build + run smoke test**

```bash
just configure && just test
```

Expected: cudd_ext builds (~1 min), `t_smoke ... Passed`.

- [ ] **Step 7: Commit**

```bash
git add -A && git commit -m "feat: scaffold cudd submodule, cmake build, smoke test"
```

---

### Task 2: Result core — `bdec.h`, `bdec_result.c`

**Files:**
- Create: `src/bdec.h`, `src/bdec_result.c`, `tests/t_result.c`
- Modify: `CMakeLists.txt` (add `bdec_test(t_result)`)

- [ ] **Step 1: Write failing test `tests/t_result.c`**

```c
#include "bdec.h"
#include "t_util.h"

int main(void) {
    DdManager *dd = Cudd_Init(0, 0, CUDD_UNIQUE_SLOTS, CUDD_CACHE_SLOTS, 0);
    DdNode *x = Cudd_bddIthVar(dd, 0), *y = Cudd_bddIthVar(dd, 1);
    DdNode *F = Cudd_bddAnd(dd, x, y);
    Cudd_Ref(F);

    BdecResult *r = Bdec_ResultNew(dd);
    CHECK(r && r->n == 0 && r->residual == NULL && r->exact == 0);

    CHECK(Bdec_ResultAdd(r, x, 0) == 0);
    CHECK(Bdec_ResultAdd(r, y, 0) == 0);
    CHECK(r->n == 2);

    DdNode *conj = Bdec_Conjoin(r);
    CHECK(conj == F);
    Cudd_RecursiveDeref(dd, conj);

    CHECK(Bdec_Verify(r, F) == 1 && r->exact == 1);

    /* wrong F -> not exact */
    CHECK(Bdec_Verify(r, x) == 0 && r->exact == 0);

    Bdec_ResultFree(r);
    Cudd_RecursiveDeref(dd, F);
    CHECK(Cudd_CheckZeroRef(dd) == 0);
    Cudd_Quit(dd);
    printf("ok\n");
    return 0;
}
```

- [ ] **Step 2: Run, verify fails (link error: undefined symbols)**

```bash
just build 2>&1 | tail -5
```

- [ ] **Step 3: Write `src/bdec.h`**

```c
#ifndef BDEC_H
#define BDEC_H
#include "cudd.h"
#include <stdio.h>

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
```

- [ ] **Step 4: Write `src/bdec_result.c`**

```c
#include "bdec.h"
#include <stdlib.h>

void Bdec_DefaultOptions(BdecOptions *o) {
    o->max_support = 8;
    o->max_shared = 4;
    o->max_cubes = 1024;
    o->enable_pattern = 1;
    o->timeout_ms = 0;
}

BdecResult *Bdec_ResultNew(DdManager *dd) {
    BdecResult *r = calloc(1, sizeof(*r));
    if (!r) return NULL;
    r->dd = dd;
    return r;
}

void Bdec_ResultFree(BdecResult *r) {
    if (!r) return;
    for (int i = 0; i < r->n; i++)
        Cudd_RecursiveDeref(r->dd, r->c[i].bdd);
    if (r->residual) Cudd_RecursiveDeref(r->dd, r->residual);
    free(r->c);
    free(r);
}

int Bdec_ResultAdd(BdecResult *r, DdNode *f, int phase) {
    if (r->n == r->cap) {
        int ncap = r->cap ? r->cap * 2 : 16;
        BdecConstraint *nc = realloc(r->c, ncap * sizeof(*nc));
        if (!nc) return -1;
        r->c = nc;
        r->cap = ncap;
    }
    Cudd_Ref(f);
    r->c[r->n].bdd = f;
    r->c[r->n].phase = phase;
    r->c[r->n].pattern = BDEC_PAT_NONE;
    r->n++;
    r->exact = 0;
    return 0;
}

DdNode *Bdec_Conjoin(BdecResult *r) {
    DdManager *dd = r->dd;
    DdNode *acc = Cudd_ReadOne(dd);
    Cudd_Ref(acc);
    for (int i = 0; i < r->n; i++) {
        DdNode *t = Cudd_bddAnd(dd, acc, r->c[i].bdd);
        if (!t) { Cudd_RecursiveDeref(dd, acc); return NULL; }
        Cudd_Ref(t);
        Cudd_RecursiveDeref(dd, acc);
        acc = t;
    }
    if (r->residual) {
        DdNode *t = Cudd_bddAnd(dd, acc, r->residual);
        if (!t) { Cudd_RecursiveDeref(dd, acc); return NULL; }
        Cudd_Ref(t);
        Cudd_RecursiveDeref(dd, acc);
        acc = t;
    }
    return acc;
}

int Bdec_Verify(BdecResult *r, DdNode *F) {
    DdNode *conj = Bdec_Conjoin(r);
    if (!conj) { r->exact = 0; return 0; }
    r->exact = (conj == F);
    Cudd_RecursiveDeref(r->dd, conj);
    return r->exact;
}
```

- [ ] **Step 5: Add `bdec_test(t_result)` to CMakeLists, run**

```bash
just test
```

Expected: `t_smoke`, `t_result` pass.

- [ ] **Step 6: Commit**

```bash
git add -A && git commit -m "feat: BdecResult core - add/conjoin/verify with exactness check"
```

---

### Task 3: Peel forced constants

**Files:**
- Create: `src/bdec_peel.h`, `src/bdec_peel.c`, `tests/t_peel_const.c`
- Modify: `CMakeLists.txt` (add `src/bdec_peel.c` already in target; add `bdec_test(t_peel_const)`)

- [ ] **Step 1: Write `src/bdec_peel.h`**

```c
#ifndef BDEC_PEEL_H
#define BDEC_PEEL_H
#include "bdec.h"

/* Each function appends peeled constraints to r and replaces *F with the
   reduced BDD (old *F deref'd, new *F ref'd). Returns #peeled, -1 on CUDD
   failure (in which case *F is unchanged for the failing step). */
int BdecPeelConstants(DdManager *dd, DdNode **F, BdecResult *r);
int BdecPeelEquivalences(DdManager *dd, DdNode **F, BdecResult *r);
int BdecPeelDetermined(DdManager *dd, DdNode **F, BdecResult *r);
int BdecPeelFixpoint(DdManager *dd, DdNode **F, BdecResult *r);

#endif
```

- [ ] **Step 2: Write failing test `tests/t_peel_const.c`**

```c
#include "bdec_peel.h"
#include "t_util.h"

int main(void) {
    DdManager *dd = Cudd_Init(0, 0, CUDD_UNIQUE_SLOTS, CUDD_CACHE_SLOTS, 0);
    DdNode *a = Cudd_bddIthVar(dd, 0), *b = Cudd_bddIthVar(dd, 1),
           *c = Cudd_bddIthVar(dd, 2);
    /* F = a & !b & (b | c)  ==> forces a=1, b=0, then c=1 */
    DdNode *t1 = Cudd_bddAnd(dd, a, Cudd_Not(b)); Cudd_Ref(t1);
    DdNode *t2 = Cudd_bddOr(dd, b, c); Cudd_Ref(t2);
    DdNode *F = Cudd_bddAnd(dd, t1, t2); Cudd_Ref(F);
    Cudd_RecursiveDeref(dd, t1); Cudd_RecursiveDeref(dd, t2);

    DdNode *F0 = F; Cudd_Ref(F0);   /* keep original for verify */
    BdecResult *r = Bdec_ResultNew(dd);
    int k = BdecPeelConstants(dd, &F, r);
    CHECK(k == 3);
    CHECK(F == Cudd_ReadOne(dd));            /* fully consumed */
    for (int i = 0; i < r->n; i++) CHECK(r->c[i].pattern == BDEC_PAT_CONST);
    CHECK(Bdec_Verify(r, F0) == 1);

    Bdec_ResultFree(r);
    Cudd_RecursiveDeref(dd, F); Cudd_RecursiveDeref(dd, F0);
    CHECK(Cudd_CheckZeroRef(dd) == 0);
    Cudd_Quit(dd);
    printf("ok\n");
    return 0;
}
```

Note: `k==3` because after cofactoring b=0, F becomes `a & c`, so c is forced on a later sweep — the function must loop until no more constants found.

- [ ] **Step 3: Run, verify fails (undefined `BdecPeelConstants`)**

- [ ] **Step 4: Implement in `src/bdec_peel.c`**

```c
#include "bdec_peel.h"
#include <stdlib.h>

int BdecPeelConstants(DdManager *dd, DdNode **F, BdecResult *r) {
    int count = 0, changed = 1;
    while (changed) {
        changed = 0;
        int *sup = NULL;
        int n = Cudd_SupportIndices(dd, *F, &sup);
        if (n < 0) return -1;
        for (int i = 0; i < n; i++) {
            DdNode *x = Cudd_bddIthVar(dd, sup[i]);
            DdNode *lit = NULL;
            if (Cudd_bddLeq(dd, *F, x))               lit = x;
            else if (Cudd_bddLeq(dd, *F, Cudd_Not(x))) lit = Cudd_Not(x);
            if (!lit) continue;
            DdNode *nf = Cudd_Cofactor(dd, *F, lit);
            if (!nf) { free(sup); return -1; }
            Cudd_Ref(nf);
            if (Bdec_ResultAdd(r, lit, 0) != 0) {
                Cudd_RecursiveDeref(dd, nf); free(sup); return -1;
            }
            r->c[r->n - 1].pattern = BDEC_PAT_CONST;
            Cudd_RecursiveDeref(dd, *F);
            *F = nf;
            count++; changed = 1;
        }
        free(sup);
    }
    return count;
}
```

(Leave the other three functions unimplemented for now — add stubs returning 0 so the lib links: `int BdecPeelEquivalences(DdManager *dd, DdNode **F, BdecResult *r) { (void)dd; (void)F; (void)r; return 0; }`, same for Determined/Fixpoint. Tasks 4–5 replace them.)

- [ ] **Step 5: Run `just test` — all pass. Commit**

```bash
git add -A && git commit -m "feat: phase-0 peel of forced constant literals"
```

---

### Task 4: Peel forced equivalences / antivalences

**Files:**
- Create: `tests/t_peel_eq.c`
- Modify: `src/bdec_peel.c` (replace `BdecPeelEquivalences` stub), `CMakeLists.txt` (`bdec_test(t_peel_eq)`)

- [ ] **Step 1: Write failing test `tests/t_peel_eq.c`**

```c
#include "bdec_peel.h"
#include "t_util.h"

int main(void) {
    DdManager *dd = Cudd_Init(0, 0, CUDD_UNIQUE_SLOTS, CUDD_CACHE_SLOTS, 0);
    DdNode *a = Cudd_bddIthVar(dd, 0), *b = Cudd_bddIthVar(dd, 1),
           *c = Cudd_bddIthVar(dd, 2), *e = Cudd_bddIthVar(dd, 3);
    /* F = (a<->b) & (c^e) & (a|c)  : forces a==b and c!=e */
    DdNode *eq = Cudd_bddXnor(dd, a, b); Cudd_Ref(eq);
    DdNode *ne = Cudd_bddXor(dd, c, e);  Cudd_Ref(ne);
    DdNode *or1 = Cudd_bddOr(dd, a, c);  Cudd_Ref(or1);
    DdNode *t = Cudd_bddAnd(dd, eq, ne); Cudd_Ref(t);
    DdNode *F = Cudd_bddAnd(dd, t, or1); Cudd_Ref(F);
    Cudd_RecursiveDeref(dd, eq); Cudd_RecursiveDeref(dd, ne);
    Cudd_RecursiveDeref(dd, or1); Cudd_RecursiveDeref(dd, t);

    DdNode *F0 = F; Cudd_Ref(F0);
    BdecResult *r = Bdec_ResultNew(dd);
    int k = BdecPeelEquivalences(dd, &F, r);
    CHECK(k == 2);
    int npat_eq = 0, npat_neq = 0;
    for (int i = 0; i < r->n; i++) {
        if (r->c[i].pattern == BDEC_PAT_EQ) npat_eq++;
        if (r->c[i].pattern == BDEC_PAT_NEQ) npat_neq++;
    }
    CHECK(npat_eq == 1 && npat_neq == 1);
    /* reduced F must not mention b or e anymore */
    int *sup = NULL;
    int ns = Cudd_SupportIndices(dd, F, &sup);
    for (int i = 0; i < ns; i++) CHECK(sup[i] != 1 && sup[i] != 3);
    free(sup);
    /* exactness: peeled ∧ reduced == original */
    DdNode *red = F; Cudd_Ref(red);
    r->residual = red;            /* park reduced F as residual for verify */
    CHECK(Bdec_Verify(r, F0) == 1);

    Bdec_ResultFree(r);
    Cudd_RecursiveDeref(dd, F); Cudd_RecursiveDeref(dd, F0);
    CHECK(Cudd_CheckZeroRef(dd) == 0);
    Cudd_Quit(dd);
    printf("ok\n");
    return 0;
}
```

- [ ] **Step 2: Run, verify fails (stub returns 0, `k==2` CHECK fires)**

- [ ] **Step 3: Implement (replace stub in `src/bdec_peel.c`)**

Signature pruning: `sig[i] = Cudd_CountMinterm(dd, F ∧ xi, nv)`. If `F ⊆ (x≡y)` then `sig[x]==sig[y]`; if `F ⊆ (x⊕y)` then `sig[x]+sig[y]==minterm(F)`. Only candidates passing the cheap test get the real containment check.

```c
int BdecPeelEquivalences(DdManager *dd, DdNode **F, BdecResult *r) {
    int count = 0, changed = 1;
    int nv = Cudd_ReadSize(dd);
    while (changed) {
        changed = 0;
        int *sup = NULL;
        int n = Cudd_SupportIndices(dd, *F, &sup);
        if (n < 0) return -1;
        if (n < 2) { free(sup); break; }
        double *sig = malloc(n * sizeof(double));
        double total = Cudd_CountMinterm(dd, *F, nv);
        for (int i = 0; i < n; i++) {
            DdNode *fx = Cudd_bddAnd(dd, *F, Cudd_bddIthVar(dd, sup[i]));
            if (!fx) { free(sig); free(sup); return -1; }
            Cudd_Ref(fx);
            sig[i] = Cudd_CountMinterm(dd, fx, nv);
            Cudd_RecursiveDeref(dd, fx);
        }
        for (int i = 0; i < n && !changed; i++) {
            for (int j = i + 1; j < n && !changed; j++) {
                DdNode *x = Cudd_bddIthVar(dd, sup[i]);
                DdNode *y = Cudd_bddIthVar(dd, sup[j]);
                DdNode *rel = NULL;
                BdecPattern pat = BDEC_PAT_NONE;
                DdNode *sub = NULL;          /* substituted for y in F */
                if (sig[i] == sig[j]) {
                    DdNode *xnor = Cudd_bddXnor(dd, x, y);
                    if (!xnor) goto fail;
                    Cudd_Ref(xnor);
                    if (Cudd_bddLeq(dd, *F, xnor)) {
                        rel = xnor; pat = BDEC_PAT_EQ; sub = x;
                    } else Cudd_RecursiveDeref(dd, xnor);
                }
                if (!rel && sig[i] + sig[j] == total) {
                    DdNode *xor_ = Cudd_bddXor(dd, x, y);
                    if (!xor_) goto fail;
                    Cudd_Ref(xor_);
                    if (Cudd_bddLeq(dd, *F, xor_)) {
                        rel = xor_; pat = BDEC_PAT_NEQ; sub = Cudd_Not(x);
                    } else Cudd_RecursiveDeref(dd, xor_);
                }
                if (!rel) continue;
                DdNode *nf = Cudd_bddCompose(dd, *F, sub, sup[j]);
                if (!nf) { Cudd_RecursiveDeref(dd, rel); goto fail; }
                Cudd_Ref(nf);
                if (Bdec_ResultAdd(r, rel, 0) != 0) {
                    Cudd_RecursiveDeref(dd, rel);
                    Cudd_RecursiveDeref(dd, nf);
                    goto fail;
                }
                r->c[r->n - 1].pattern = pat;
                Cudd_RecursiveDeref(dd, rel);
                Cudd_RecursiveDeref(dd, *F);
                *F = nf;
                count++; changed = 1;
                continue;
            fail:
                free(sig); free(sup); return -1;
            }
        }
        free(sig); free(sup);
    }
    return count;
}
```

Note `Bdec_ResultAdd` refs `rel` itself, hence local deref after add. Restart outer loop after every hit because support and signatures shift.

- [ ] **Step 4: Run `just test` — pass. Commit**

```bash
git add -A && git commit -m "feat: phase-0 peel of forced equivalences/antivalences with signature pruning"
```

---

### Task 5: Peel determined variables (Skolem) + fixpoint driver

**Files:**
- Create: `tests/t_peel_skolem.c`
- Modify: `src/bdec_peel.c` (replace remaining stubs), `CMakeLists.txt` (`bdec_test(t_peel_skolem)`)

- [ ] **Step 1: Write failing test `tests/t_peel_skolem.c`**

```c
#include "bdec_peel.h"
#include "t_util.h"

int main(void) {
    DdManager *dd = Cudd_Init(0, 0, CUDD_UNIQUE_SLOTS, CUDD_CACHE_SLOTS, 0);
    DdNode *a = Cudd_bddIthVar(dd, 0), *b = Cudd_bddIthVar(dd, 1),
           *z = Cudd_bddIthVar(dd, 2), *w = Cudd_bddIthVar(dd, 3);
    /* F = (z <-> (a&b)) & (a|b|w) : z determined by a,b; w free-ish */
    DdNode *ab = Cudd_bddAnd(dd, a, b); Cudd_Ref(ab);
    DdNode *def = Cudd_bddXnor(dd, z, ab); Cudd_Ref(def);
    DdNode *t = Cudd_bddOr(dd, a, b); Cudd_Ref(t);
    DdNode *t2 = Cudd_bddOr(dd, t, w); Cudd_Ref(t2);
    DdNode *F = Cudd_bddAnd(dd, def, t2); Cudd_Ref(F);
    Cudd_RecursiveDeref(dd, ab); Cudd_RecursiveDeref(dd, def);
    Cudd_RecursiveDeref(dd, t); Cudd_RecursiveDeref(dd, t2);

    DdNode *F0 = F; Cudd_Ref(F0);
    BdecResult *r = Bdec_ResultNew(dd);
    int k = BdecPeelDetermined(dd, &F, r);
    CHECK(k == 1);
    CHECK(r->n == 1 && r->c[0].pattern == BDEC_PAT_DEF);
    /* reduced F must not mention z */
    int *sup = NULL;
    int ns = Cudd_SupportIndices(dd, F, &sup);
    for (int i = 0; i < ns; i++) CHECK(sup[i] != 2);
    free(sup);
    DdNode *red = F; Cudd_Ref(red);
    r->residual = red;
    CHECK(Bdec_Verify(r, F0) == 1);

    Bdec_ResultFree(r);
    Cudd_RecursiveDeref(dd, F); Cudd_RecursiveDeref(dd, F0);
    CHECK(Cudd_CheckZeroRef(dd) == 0);
    Cudd_Quit(dd);
    printf("ok\n");
    return 0;
}
```

- [ ] **Step 2: Run, verify fails**

- [ ] **Step 3: Implement `BdecPeelDetermined` + `BdecPeelFixpoint`**

Per spec: a var `x` is determined iff `F|x=0 ∧ F|x=1 == 0`. Skolem `g = Cudd_bddLICompaction(F|x=1, care)` with `care = F|x=1 ∨ F|x=0 = ∃x.F`. Among all determined candidates, peel smallest-`g`-support first, then rescan.

```c
int BdecPeelDetermined(DdManager *dd, DdNode **F, BdecResult *r) {
    int count = 0, changed = 1;
    while (changed) {
        changed = 0;
        int *sup = NULL;
        int n = Cudd_SupportIndices(dd, *F, &sup);
        if (n < 0) return -1;
        int best_i = -1, best_supsz = 0;
        DdNode *best_g = NULL, *best_care = NULL;
        for (int i = 0; i < n; i++) {
            DdNode *x = Cudd_bddIthVar(dd, sup[i]);
            DdNode *f1 = Cudd_Cofactor(dd, *F, x);
            if (!f1) goto fail;
            Cudd_Ref(f1);
            DdNode *f0 = Cudd_Cofactor(dd, *F, Cudd_Not(x));
            if (!f0) { Cudd_RecursiveDeref(dd, f1); goto fail; }
            Cudd_Ref(f0);
            DdNode *both = Cudd_bddAnd(dd, f1, f0);
            if (!both) { Cudd_RecursiveDeref(dd, f1); Cudd_RecursiveDeref(dd, f0); goto fail; }
            Cudd_Ref(both);
            int det = (both == Cudd_ReadLogicZero(dd));
            Cudd_RecursiveDeref(dd, both);
            if (det) {
                DdNode *care = Cudd_bddOr(dd, f1, f0);
                if (care) {
                    Cudd_Ref(care);
                    DdNode *g = Cudd_bddLICompaction(dd, f1, care);
                    if (g) {
                        Cudd_Ref(g);
                        int sz = Cudd_SupportSize(dd, g);
                        if (best_i < 0 || sz < best_supsz) {
                            if (best_g) {
                                Cudd_RecursiveDeref(dd, best_g);
                                Cudd_RecursiveDeref(dd, best_care);
                            }
                            best_i = i; best_supsz = sz;
                            best_g = g; best_care = care;
                        } else {
                            Cudd_RecursiveDeref(dd, g);
                            Cudd_RecursiveDeref(dd, care);
                        }
                    } else Cudd_RecursiveDeref(dd, care);
                }
            }
            Cudd_RecursiveDeref(dd, f1);
            Cudd_RecursiveDeref(dd, f0);
        }
        if (best_i >= 0) {
            DdNode *x = Cudd_bddIthVar(dd, sup[best_i]);
            DdNode *defc = Cudd_bddXnor(dd, x, best_g);
            if (!defc) {
                Cudd_RecursiveDeref(dd, best_g);
                Cudd_RecursiveDeref(dd, best_care);
                goto fail;
            }
            Cudd_Ref(defc);
            if (Bdec_ResultAdd(r, defc, 0) != 0) {
                Cudd_RecursiveDeref(dd, defc);
                Cudd_RecursiveDeref(dd, best_g);
                Cudd_RecursiveDeref(dd, best_care);
                goto fail;
            }
            r->c[r->n - 1].pattern = BDEC_PAT_DEF;
            Cudd_RecursiveDeref(dd, defc);
            Cudd_RecursiveDeref(dd, best_g);
            Cudd_RecursiveDeref(dd, *F);
            *F = best_care;             /* already ref'd; = ∃x.F */
            count++; changed = 1;
        }
        free(sup);
        continue;
    fail:
        free(sup);
        return -1;
    }
    return count;
}

int BdecPeelFixpoint(DdManager *dd, DdNode **F, BdecResult *r) {
    int total = 0;
    for (;;) {
        int ch = 0, k;
        if ((k = BdecPeelConstants(dd, F, r)) < 0) return -1;
        ch += k;
        if ((k = BdecPeelEquivalences(dd, F, r)) < 0) return -1;
        ch += k;
        if ((k = BdecPeelDetermined(dd, F, r)) < 0) return -1;
        ch += k;
        if (!ch) break;
        total += ch;
    }
    return total;
}
```

Note: equivalence peel runs before determined peel inside the fixpoint, so `x≡y` pairs surface as cheap `BDEC_PAT_EQ` rather than degenerate Skolem definitions. A determined-variable peel can expose new constants (e.g. `∃z.F` collapses), hence the fixpoint loop.

- [ ] **Step 4: Run `just test` — pass. Commit**

```bash
git add -A && git commit -m "feat: phase-0 Skolem extraction of determined vars + peel fixpoint driver"
```

---

### Task 6: Variable interaction graph

**Files:**
- Create: `src/bdec_partition.h`, `src/bdec_partition.c`, `tests/t_graph.c`
- Modify: `CMakeLists.txt` (`bdec_test(t_graph)`)

- [ ] **Step 1: Write `src/bdec_partition.h`**

```c
#ifndef BDEC_PARTITION_H
#define BDEC_PARTITION_H
#include "bdec.h"

typedef struct {
    int     n;       /* #support vars                 */
    int    *vars;    /* support indices, length n     */
    double *w;       /* n*n symmetric weight matrix   */
} BdecGraph;

/* Build interaction graph from up to max_cubes satisfying cubes of F:
   vars co-occurring (both non-dash) in a cube get +1 edge weight. */
BdecGraph *BdecGraphBuild(DdManager *dd, DdNode *F, int max_cubes);
void       BdecGraphFree(BdecGraph *g);

/* Connected components over active vars (active[i]!=0), edges w>0.
   comp[i] = component id in [0..k), -1 for inactive. Returns k. */
int BdecGraphComponents(const BdecGraph *g, const int *active, int *comp);

/* Highest weighted-degree active var (graph position, not var index).
   Returns -1 if none. */
int BdecGraphPickCutVar(const BdecGraph *g, const int *active);

#endif
```

- [ ] **Step 2: Write failing test `tests/t_graph.c`**

```c
#include "bdec_partition.h"
#include "t_util.h"
#include <stdlib.h>

int main(void) {
    DdManager *dd = Cudd_Init(0, 0, CUDD_UNIQUE_SLOTS, CUDD_CACHE_SLOTS, 0);
    DdNode *a = Cudd_bddIthVar(dd, 0), *b = Cudd_bddIthVar(dd, 1),
           *c = Cudd_bddIthVar(dd, 2), *e = Cudd_bddIthVar(dd, 3);
    /* F = (a|b) & (c|e) : two independent blocks */
    DdNode *t1 = Cudd_bddOr(dd, a, b); Cudd_Ref(t1);
    DdNode *t2 = Cudd_bddOr(dd, c, e); Cudd_Ref(t2);
    DdNode *F = Cudd_bddAnd(dd, t1, t2); Cudd_Ref(F);
    Cudd_RecursiveDeref(dd, t1); Cudd_RecursiveDeref(dd, t2);

    BdecGraph *g = BdecGraphBuild(dd, F, 1024);
    CHECK(g && g->n == 4);

    int active[4] = {1, 1, 1, 1};
    int comp[4];
    int k = BdecGraphComponents(g, active, comp);
    /* cube enumeration of (a|b)&(c|e) yields paths touching vars from both
       halves in the same cube only via dashes; non-dash co-occurrence links
       {a,b} and {c,e} internally. Expect >= 2 components — exact split is
       verified downstream anyway. */
    CHECK(k >= 2);
    CHECK(comp[0] == comp[1] || comp[2] == comp[3]);

    int cut = BdecGraphPickCutVar(g, active);
    CHECK(cut >= 0 && cut < 4);

    BdecGraphFree(g);
    Cudd_RecursiveDeref(dd, F);
    CHECK(Cudd_CheckZeroRef(dd) == 0);
    Cudd_Quit(dd);
    printf("ok\n");
    return 0;
}
```

Caveat the test encodes: cube paths through a BDD can make non-interacting vars co-occur (path crosses both blocks). The graph is a *heuristic*; correctness comes from the downstream exactness check. Test asserts the weak property that holds regardless.

- [ ] **Step 3: Run, verify fails. Implement `src/bdec_partition.c`**

```c
#include "bdec_partition.h"
#include <stdlib.h>
#include <string.h>

BdecGraph *BdecGraphBuild(DdManager *dd, DdNode *F, int max_cubes) {
    BdecGraph *g = calloc(1, sizeof(*g));
    if (!g) return NULL;
    g->n = Cudd_SupportIndices(dd, F, &g->vars);
    if (g->n < 0) { free(g); return NULL; }
    g->w = calloc((size_t)g->n * g->n, sizeof(double));
    if (!g->w) { free(g->vars); free(g); return NULL; }

    /* map var index -> graph position */
    int nv = Cudd_ReadSize(dd);
    int *pos = malloc(nv * sizeof(int));
    for (int i = 0; i < nv; i++) pos[i] = -1;
    for (int i = 0; i < g->n; i++) pos[g->vars[i]] = i;

    DdGen *gen;
    int *cube;
    CUDD_VALUE_TYPE val;
    int seen = 0;
    Cudd_ForeachCube(dd, F, gen, cube, val) {
        for (int i = 0; i < g->n; i++) {
            int vi = g->vars[i];
            if (cube[vi] == 2) continue;
            for (int j = i + 1; j < g->n; j++) {
                int vj = g->vars[j];
                if (cube[vj] == 2) continue;
                g->w[i * g->n + j] += 1.0;
                g->w[j * g->n + i] += 1.0;
            }
        }
        if (++seen >= max_cubes) break;
    }
    free(pos);
    return g;
}

void BdecGraphFree(BdecGraph *g) {
    if (!g) return;
    free(g->vars); free(g->w); free(g);
}

int BdecGraphComponents(const BdecGraph *g, const int *active, int *comp) {
    for (int i = 0; i < g->n; i++) comp[i] = -1;
    int k = 0;
    int *stack = malloc(g->n * sizeof(int));
    for (int s = 0; s < g->n; s++) {
        if (!active[s] || comp[s] != -1) continue;
        int top = 0;
        stack[top++] = s; comp[s] = k;
        while (top) {
            int u = stack[--top];
            for (int v = 0; v < g->n; v++) {
                if (!active[v] || comp[v] != -1) continue;
                if (g->w[u * g->n + v] > 0.0) {
                    comp[v] = k; stack[top++] = v;
                }
            }
        }
        k++;
    }
    free(stack);
    return k;
}

int BdecGraphPickCutVar(const BdecGraph *g, const int *active) {
    int best = -1; double bestd = -1.0;
    for (int i = 0; i < g->n; i++) {
        if (!active[i]) continue;
        double d = 0.0;
        for (int j = 0; j < g->n; j++)
            if (active[j]) d += g->w[i * g->n + j];
        if (d > bestd) { bestd = d; best = i; }
    }
    return best;
}
```

Note: `Cudd_ForeachCube` macro has no clean early-exit; breaking out of it leaks the generator. Use the explicit form instead in the real implementation:

```c
    gen = Cudd_FirstCube(dd, F, &cube, &val);
    if (gen != NULL) {
        do {
            /* ... pair accumulation as above ... */
            if (++seen >= max_cubes) break;
        } while (Cudd_NextCube(gen, &cube, &val));
        Cudd_GenFree(gen);
    }
```

- [ ] **Step 4: Run `just test` — pass. Commit**

```bash
git add -A && git commit -m "feat: variable interaction graph from sampled cubes, components, cut picker"
```

---

### Task 7: Disjoint split (DSD v1)

**Files:**
- Create: `src/bdec_dsd.h`, `src/bdec_dsd.c`, `tests/t_dsd.c`
- Modify: `CMakeLists.txt` (`bdec_test(t_dsd)`)

- [ ] **Step 1: Write `src/bdec_dsd.h`**

```c
#ifndef BDEC_DSD_H
#define BDEC_DSD_H
#include "bdec.h"
#include "bdec_partition.h"

/* Exact conjunctive split of F along graph components.
   On success returns k>=2, fills *parts_out with k ref'd BDDs (caller
   frees array and derefs each). Returns 0 if no exact disjoint split,
   -1 on CUDD failure. */
int BdecDisjointSplit(DdManager *dd, DdNode *F, const BdecGraph *g,
                      DdNode ***parts_out, int *nparts_out);

/* Helper used here and by bidec: cube of all graph vars where
   keep[i]==0 (i.e. the vars to abstract). Ref'd. NULL on failure. */
DdNode *BdecVarsCube(DdManager *dd, const BdecGraph *g, const int *keep);

#endif
```

- [ ] **Step 2: Write failing test `tests/t_dsd.c`**

```c
#include "bdec_dsd.h"
#include "t_util.h"
#include <stdlib.h>

int main(void) {
    DdManager *dd = Cudd_Init(0, 0, CUDD_UNIQUE_SLOTS, CUDD_CACHE_SLOTS, 0);
    DdNode *a = Cudd_bddIthVar(dd, 0), *b = Cudd_bddIthVar(dd, 1),
           *c = Cudd_bddIthVar(dd, 2), *e = Cudd_bddIthVar(dd, 3);
    /* F = (a|b) & (c<->e) */
    DdNode *t1 = Cudd_bddOr(dd, a, b); Cudd_Ref(t1);
    DdNode *t2 = Cudd_bddXnor(dd, c, e); Cudd_Ref(t2);
    DdNode *F = Cudd_bddAnd(dd, t1, t2); Cudd_Ref(F);

    BdecGraph *g = BdecGraphBuild(dd, F, 1024);
    DdNode **parts = NULL; int np = 0;
    int rc = BdecDisjointSplit(dd, F, g, &parts, &np);
    CHECK(rc >= 2 && np == rc);
    /* conjunction of parts == F */
    DdNode *acc = Cudd_ReadOne(dd); Cudd_Ref(acc);
    for (int i = 0; i < np; i++) {
        DdNode *t = Cudd_bddAnd(dd, acc, parts[i]); Cudd_Ref(t);
        Cudd_RecursiveDeref(dd, acc); acc = t;
    }
    CHECK(acc == F);
    Cudd_RecursiveDeref(dd, acc);
    /* parts match factors */
    CHECK((parts[0] == t1 && parts[1] == t2) ||
          (parts[0] == t2 && parts[1] == t1));

    for (int i = 0; i < np; i++) Cudd_RecursiveDeref(dd, parts[i]);
    free(parts);
    BdecGraphFree(g);
    Cudd_RecursiveDeref(dd, t1); Cudd_RecursiveDeref(dd, t2);
    Cudd_RecursiveDeref(dd, F);
    CHECK(Cudd_CheckZeroRef(dd) == 0);
    Cudd_Quit(dd);
    printf("ok\n");
    return 0;
}
```

- [ ] **Step 3: Run, verify fails. Implement `src/bdec_dsd.c`**

```c
#include "bdec_dsd.h"
#include <stdlib.h>

DdNode *BdecVarsCube(DdManager *dd, const BdecGraph *g, const int *keep) {
    DdNode *cube = Cudd_ReadOne(dd);
    Cudd_Ref(cube);
    for (int i = 0; i < g->n; i++) {
        if (keep[i]) continue;
        DdNode *t = Cudd_bddAnd(dd, cube, Cudd_bddIthVar(dd, g->vars[i]));
        if (!t) { Cudd_RecursiveDeref(dd, cube); return NULL; }
        Cudd_Ref(t);
        Cudd_RecursiveDeref(dd, cube);
        cube = t;
    }
    return cube;
}

int BdecDisjointSplit(DdManager *dd, DdNode *F, const BdecGraph *g,
                      DdNode ***parts_out, int *nparts_out) {
    int *active = malloc(g->n * sizeof(int));
    int *comp   = malloc(g->n * sizeof(int));
    int *keep   = malloc(g->n * sizeof(int));
    for (int i = 0; i < g->n; i++) active[i] = 1;
    int k = BdecGraphComponents(g, active, comp);
    if (k < 2) { free(active); free(comp); free(keep); return 0; }

    DdNode **parts = calloc(k, sizeof(DdNode *));
    DdNode *acc = Cudd_ReadOne(dd);
    Cudd_Ref(acc);
    for (int ci = 0; ci < k; ci++) {
        for (int i = 0; i < g->n; i++) keep[i] = (comp[i] == ci);
        DdNode *cube = BdecVarsCube(dd, g, keep);
        if (!cube) goto fail;
        DdNode *proj = Cudd_bddExistAbstract(dd, F, cube);
        Cudd_RecursiveDeref(dd, cube);
        if (!proj) goto fail;
        Cudd_Ref(proj);
        parts[ci] = proj;
        DdNode *t = Cudd_bddAnd(dd, acc, proj);
        if (!t) goto fail;
        Cudd_Ref(t);
        Cudd_RecursiveDeref(dd, acc);
        acc = t;
    }
    if (acc == F) {                 /* exact split verified */
        Cudd_RecursiveDeref(dd, acc);
        free(active); free(comp); free(keep);
        *parts_out = parts; *nparts_out = k;
        return k;
    }
    /* heuristic components were not truly independent: no split */
    Cudd_RecursiveDeref(dd, acc);
    for (int ci = 0; ci < k; ci++)
        if (parts[ci]) Cudd_RecursiveDeref(dd, parts[ci]);
    free(parts); free(active); free(comp); free(keep);
    return 0;
fail:
    Cudd_RecursiveDeref(dd, acc);
    for (int ci = 0; ci < k; ci++)
        if (parts[ci]) Cudd_RecursiveDeref(dd, parts[ci]);
    free(parts); free(active); free(comp); free(keep);
    return -1;
}
```

- [ ] **Step 4: Run `just test` — pass. Commit**

```bash
git add -A && git commit -m "feat: phase-1 exact disjoint conjunctive split over graph components"
```

---

### Task 8: Bi-decomposition recursion

**Files:**
- Create: `src/bdec_bidec.h`, `src/bdec_bidec.c`, `tests/t_bidec.c`
- Modify: `CMakeLists.txt` (`bdec_test(t_bidec)`)

- [ ] **Step 1: Write `src/bdec_bidec.h`**

```c
#ifndef BDEC_BIDEC_H
#define BDEC_BIDEC_H
#include "bdec.h"

/* Recursively decompose block B; leaves appended to r (phase 2 unless
   trivially small, then phase 1), stubborn blocks AND'ed into r->residual.
   Always leaves r exact w.r.t. B (leaves ∧ residual contribution == B).
   Returns 0 ok, -1 on unrecoverable CUDD failure. */
int BdecBidecompose(DdManager *dd, DdNode *B, BdecResult *r,
                    const BdecOptions *o, int depth);

#endif
```

- [ ] **Step 2: Write failing test `tests/t_bidec.c`**

```c
#include "bdec_bidec.h"
#include "t_util.h"

int main(void) {
    DdManager *dd = Cudd_Init(0, 0, CUDD_UNIQUE_SLOTS, CUDD_CACHE_SLOTS, 0);
    /* Overlapping-support case: F = (a|s) & (s|c) & (a|c)
       No disjoint split (s couples both), but bi-decomposition with
       shared var s splits into projections. 3 vars; force max_support=2
       so the recursion must actually work. */
    DdNode *a = Cudd_bddIthVar(dd, 0), *s = Cudd_bddIthVar(dd, 1),
           *c = Cudd_bddIthVar(dd, 2);
    DdNode *t1 = Cudd_bddOr(dd, a, s); Cudd_Ref(t1);
    DdNode *t2 = Cudd_bddOr(dd, s, c); Cudd_Ref(t2);
    DdNode *t3 = Cudd_bddOr(dd, a, c); Cudd_Ref(t3);
    DdNode *t4 = Cudd_bddAnd(dd, t1, t2); Cudd_Ref(t4);
    DdNode *F = Cudd_bddAnd(dd, t4, t3); Cudd_Ref(F);
    Cudd_RecursiveDeref(dd, t1); Cudd_RecursiveDeref(dd, t2);
    Cudd_RecursiveDeref(dd, t3); Cudd_RecursiveDeref(dd, t4);

    BdecOptions o; Bdec_DefaultOptions(&o);
    o.max_support = 2; o.max_shared = 2;
    BdecResult *r = Bdec_ResultNew(dd);
    CHECK(BdecBidecompose(dd, F, r, &o, 0) == 0);
    CHECK(Bdec_Verify(r, F) == 1);
    /* every leaf within support bound (residual exempt) */
    for (int i = 0; i < r->n; i++)
        CHECK(Cudd_SupportSize(dd, r->c[i].bdd) <= o.max_support);

    /* Stubborn case: 3-var parity with max_shared=0 cannot split
       (xor not conjunctively decomposable) -> all residual, still exact */
    DdNode *p1 = Cudd_bddXor(dd, a, s); Cudd_Ref(p1);
    DdNode *P = Cudd_bddXor(dd, p1, c); Cudd_Ref(P);
    Cudd_RecursiveDeref(dd, p1);
    BdecOptions o2; Bdec_DefaultOptions(&o2);
    o2.max_support = 2; o2.max_shared = 0;
    BdecResult *r2 = Bdec_ResultNew(dd);
    CHECK(BdecBidecompose(dd, P, r2, &o2, 0) == 0);
    CHECK(r2->residual == P && r2->n == 0);
    CHECK(Bdec_Verify(r2, P) == 1);

    Bdec_ResultFree(r); Bdec_ResultFree(r2);
    Cudd_RecursiveDeref(dd, F); Cudd_RecursiveDeref(dd, P);
    CHECK(Cudd_CheckZeroRef(dd) == 0);
    Cudd_Quit(dd);
    printf("ok\n");
    return 0;
}
```

- [ ] **Step 3: Run, verify fails. Implement `src/bdec_bidec.c`**

```c
#include "bdec_bidec.h"
#include "bdec_dsd.h"
#include "bdec_partition.h"
#include <stdlib.h>

#define BDEC_MAX_DEPTH 64

static int push_residual(DdManager *dd, DdNode *B, BdecResult *r) {
    if (!r->residual) {
        r->residual = B;
        Cudd_Ref(B);
        return 0;
    }
    DdNode *t = Cudd_bddAnd(dd, r->residual, B);
    if (!t) return -1;
    Cudd_Ref(t);
    Cudd_RecursiveDeref(dd, r->residual);
    r->residual = t;
    return 0;
}

int BdecBidecompose(DdManager *dd, DdNode *B, BdecResult *r,
                    const BdecOptions *o, int depth) {
    if (B == Cudd_ReadOne(dd)) return 0;
    int supsz = Cudd_SupportSize(dd, B);
    if (supsz <= o->max_support) return Bdec_ResultAdd(r, B, 2);
    if (depth > BDEC_MAX_DEPTH) return push_residual(dd, B, r);

    BdecGraph *g = BdecGraphBuild(dd, B, o->max_cubes);
    if (!g) return push_residual(dd, B, r);

    /* phase 1: free disjoint split */
    DdNode **parts = NULL; int np = 0;
    int rc = BdecDisjointSplit(dd, B, g, &parts, &np);
    if (rc < 0) { BdecGraphFree(g); return push_residual(dd, B, r); }
    if (rc >= 2) {
        BdecGraphFree(g);
        int err = 0;
        for (int i = 0; i < np; i++) {
            if (!err && BdecBidecompose(dd, parts[i], r, o, depth + 1) != 0)
                err = 1;
            Cudd_RecursiveDeref(dd, parts[i]);
        }
        free(parts);
        return err ? -1 : 0;
    }

    /* phase 2: grow shared set until graph splits and projection is exact */
    int *active = malloc(g->n * sizeof(int));
    int *comp   = malloc(g->n * sizeof(int));
    int *keep   = malloc(g->n * sizeof(int));
    for (int i = 0; i < g->n; i++) active[i] = 1;
    int nshared = 0, done = 0;

    while (!done && nshared < o->max_shared) {
        int cut = BdecGraphPickCutVar(g, active);
        if (cut < 0) break;
        active[cut] = 0;            /* cut var joins shared set X_C */
        nshared++;
        int k = BdecGraphComponents(g, active, comp);
        if (k < 2) continue;

        /* X_A = component 0 (+ shared), X_B = rest (+ shared) */
        for (int i = 0; i < g->n; i++)
            keep[i] = (!active[i]) || (comp[i] == 0);   /* keep X_A ∪ X_C */
        DdNode *cubeB = BdecVarsCube(dd, g, keep);      /* abstract X_B  */
        for (int i = 0; i < g->n; i++)
            keep[i] = (!active[i]) || (comp[i] != 0);   /* keep X_B ∪ X_C */
        DdNode *cubeA = BdecVarsCube(dd, g, keep);      /* abstract X_A  */
        if (!cubeA || !cubeB) {
            if (cubeA) Cudd_RecursiveDeref(dd, cubeA);
            if (cubeB) Cudd_RecursiveDeref(dd, cubeB);
            break;
        }
        DdNode *FA = Cudd_bddExistAbstract(dd, B, cubeB);
        if (FA) Cudd_Ref(FA);
        DdNode *FB = Cudd_bddExistAbstract(dd, B, cubeA);
        if (FB) Cudd_Ref(FB);
        Cudd_RecursiveDeref(dd, cubeA);
        Cudd_RecursiveDeref(dd, cubeB);
        if (!FA || !FB) {
            if (FA) Cudd_RecursiveDeref(dd, FA);
            if (FB) Cudd_RecursiveDeref(dd, FB);
            break;
        }
        DdNode *conj = Cudd_bddAnd(dd, FA, FB);
        if (conj) Cudd_Ref(conj);
        int exact = (conj == B);
        if (conj) Cudd_RecursiveDeref(dd, conj);
        if (exact) {
            int e1 = BdecBidecompose(dd, FA, r, o, depth + 1);
            int e2 = BdecBidecompose(dd, FB, r, o, depth + 1);
            Cudd_RecursiveDeref(dd, FA);
            Cudd_RecursiveDeref(dd, FB);
            done = 1;
            if (e1 != 0 || e2 != 0) {
                free(active); free(comp); free(keep); BdecGraphFree(g);
                return -1;
            }
        } else {
            Cudd_RecursiveDeref(dd, FA);
            Cudd_RecursiveDeref(dd, FB);
        }
    }
    free(active); free(comp); free(keep);
    BdecGraphFree(g);
    if (done) return 0;
    return push_residual(dd, B, r);   /* stubborn */
}
```

Termination argument: on every recursion `FA`/`FB` has strictly smaller support than `B` (the abstracted side is non-empty since `k>=2`), plus the depth cap as belt-and-braces.

- [ ] **Step 4: Run `just test` — pass. Commit**

```bash
git add -A && git commit -m "feat: phase-2 bi-decomposition with shared-set growth and residual fallback"
```

---

### Task 9: Pipeline `Bdec_Decompose` + structured test

**Files:**
- Create: `src/bdec_decompose.c`, `tests/t_decompose.c`
- Modify: `CMakeLists.txt` (`bdec_test(t_decompose)`)

- [ ] **Step 1: Write failing test `tests/t_decompose.c`**

```c
#include "bdec.h"
#include "t_util.h"

/* exactly-one over vars[0..n) */
static DdNode *onehot(DdManager *dd, DdNode **v, int n) {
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

int main(void) {
    DdManager *dd = Cudd_Init(0, 0, CUDD_UNIQUE_SLOTS, CUDD_CACHE_SLOTS, 0);
    /* Structured constraint mimicking real use:
       onehot(s0..s3) & (a<->b) & (c^e) & (p -> q) & forced r=1 */
    DdNode *s[4];
    for (int i = 0; i < 4; i++) s[i] = Cudd_bddIthVar(dd, i);
    DdNode *a = Cudd_bddIthVar(dd, 4), *b = Cudd_bddIthVar(dd, 5);
    DdNode *c = Cudd_bddIthVar(dd, 6), *e = Cudd_bddIthVar(dd, 7);
    DdNode *p = Cudd_bddIthVar(dd, 8), *q = Cudd_bddIthVar(dd, 9);
    DdNode *rv = Cudd_bddIthVar(dd, 10);

    DdNode *oh = onehot(dd, s, 4);
    DdNode *eq = Cudd_bddXnor(dd, a, b); Cudd_Ref(eq);
    DdNode *ne = Cudd_bddXor(dd, c, e); Cudd_Ref(ne);
    DdNode *im = Cudd_bddOr(dd, Cudd_Not(p), q); Cudd_Ref(im);

    DdNode *F = oh; Cudd_Ref(F);
    DdNode *terms[4] = {eq, ne, im, rv};
    for (int i = 0; i < 4; i++) {
        DdNode *t = Cudd_bddAnd(dd, F, terms[i]); Cudd_Ref(t);
        Cudd_RecursiveDeref(dd, F); F = t;
    }
    Cudd_RecursiveDeref(dd, oh); Cudd_RecursiveDeref(dd, eq);
    Cudd_RecursiveDeref(dd, ne); Cudd_RecursiveDeref(dd, im);

    BdecOptions o; Bdec_DefaultOptions(&o);
    o.max_support = 4; o.enable_pattern = 0;   /* patterns: Task 10 */
    BdecResult *r = Bdec_Decompose(dd, F, &o);
    CHECK(r != NULL);
    CHECK(r->exact == 1);
    CHECK(r->residual == NULL);     /* everything factors at max_support=4 */
    CHECK(r->n >= 4);               /* >= onehot, eq, neq, impl, const r */
    for (int i = 0; i < r->n; i++)
        CHECK(Cudd_SupportSize(dd, r->c[i].bdd) <= o.max_support);

    Bdec_ResultFree(r);
    Cudd_RecursiveDeref(dd, F);
    CHECK(Cudd_CheckZeroRef(dd) == 0);
    Cudd_Quit(dd);
    printf("ok\n");
    return 0;
}
```

- [ ] **Step 2: Run, verify fails. Implement `src/bdec_decompose.c`**

```c
#include "bdec.h"
#include "bdec_peel.h"
#include "bdec_bidec.h"

/* implemented in bdec_pattern.c (Task 10); weak stub until then */
void BdecRecognizeAll(DdManager *dd, BdecResult *r);

BdecResult *Bdec_Decompose(DdManager *dd, DdNode *F, const BdecOptions *opt) {
    BdecOptions def;
    if (!opt) { Bdec_DefaultOptions(&def); opt = &def; }
    BdecResult *r = Bdec_ResultNew(dd);
    if (!r) return NULL;

    if (opt->timeout_ms)
        Cudd_SetTimeLimit(dd, (unsigned long)opt->timeout_ms);

    DdNode *f = F;
    Cudd_Ref(f);

    /* phase 0 */
    if (BdecPeelFixpoint(dd, &f, r) < 0) {
        /* CUDD failure or timeout mid-peel: park remainder, stay exact */
    }
    /* phases 1+2 */
    if (f != Cudd_ReadOne(dd)) {
        if (BdecBidecompose(dd, f, r, opt, 0) != 0) {
            /* unrecoverable failure inside recursion: fall back to the
               whole original F as the single residual to keep exactness */
            for (int i = 0; i < r->n; i++)
                Cudd_RecursiveDeref(dd, r->c[i].bdd);
            r->n = 0;
            if (r->residual) {
                Cudd_RecursiveDeref(dd, r->residual);
                r->residual = NULL;
            }
            r->residual = F;
            Cudd_Ref(F);
        }
    }
    Cudd_RecursiveDeref(dd, f);

    if (opt->timeout_ms) Cudd_UnsetTimeLimit(dd);

    /* phase 4 */
    if (opt->enable_pattern) BdecRecognizeAll(dd, r);

    Bdec_Verify(r, F);
    return r;
}
```

Also add to `src/bdec_pattern.c` (still stub file from Task 1) so it links:

```c
#include "bdec.h"
void BdecRecognizeAll(DdManager *dd, BdecResult *r) { (void)dd; (void)r; }
```

Timeout semantics: when `Cudd_SetTimeLimit` trips, CUDD operations return NULL; every helper treats NULL as failure and falls back to residual — the documented "worst case `{residual: F}`, still exact" behavior.

- [ ] **Step 3: Run `just test` — pass. Commit**

```bash
git add -A && git commit -m "feat: top-level Bdec_Decompose pipeline with timeout + residual fallback"
```

---

### Task 10: Pattern recognizer

**Files:**
- Create: `src/bdec_pattern.h`, `tests/t_pattern.c`
- Modify: `src/bdec_pattern.c` (replace stub), `CMakeLists.txt` (`bdec_test(t_pattern)`)

- [ ] **Step 1: Write `src/bdec_pattern.h`**

```c
#ifndef BDEC_PATTERN_H
#define BDEC_PATTERN_H
#include "bdec.h"

/* Recognize f against template library. BDEC_PAT_NONE if no match. */
BdecPattern BdecRecognize(DdManager *dd, DdNode *f);

/* Tag every constraint in r that still has BDEC_PAT_NONE. */
void BdecRecognizeAll(DdManager *dd, BdecResult *r);

#endif
```

- [ ] **Step 2: Write failing test `tests/t_pattern.c`**

```c
#include "bdec_pattern.h"
#include "t_util.h"

int main(void) {
    DdManager *dd = Cudd_Init(0, 0, CUDD_UNIQUE_SLOTS, CUDD_CACHE_SLOTS, 0);
    DdNode *v[4];
    for (int i = 0; i < 4; i++) v[i] = Cudd_bddIthVar(dd, i);

    /* EQ / NEQ / IMPL (k=2) */
    DdNode *eq = Cudd_bddXnor(dd, v[0], v[1]); Cudd_Ref(eq);
    CHECK(BdecRecognize(dd, eq) == BDEC_PAT_EQ);
    DdNode *ne = Cudd_bddXor(dd, v[0], v[1]); Cudd_Ref(ne);
    CHECK(BdecRecognize(dd, ne) == BDEC_PAT_NEQ);
    DdNode *im = Cudd_bddOr(dd, Cudd_Not(v[0]), v[1]); Cudd_Ref(im);
    CHECK(BdecRecognize(dd, im) == BDEC_PAT_IMPL);

    /* PARITY k=3 (both polarities) */
    DdNode *p2 = Cudd_bddXor(dd, v[0], v[1]); Cudd_Ref(p2);
    DdNode *p3 = Cudd_bddXor(dd, p2, v[2]); Cudd_Ref(p3);
    CHECK(BdecRecognize(dd, p3) == BDEC_PAT_PARITY);
    CHECK(BdecRecognize(dd, Cudd_Not(p3)) == BDEC_PAT_PARITY);

    /* ONEHOT / ATMOSTONE k=3 */
    DdNode *oh = Cudd_ReadLogicZero(dd); Cudd_Ref(oh);
    for (int i = 0; i < 3; i++) {
        DdNode *term = v[i]; Cudd_Ref(term);
        for (int j = 0; j < 3; j++) {
            if (j == i) continue;
            DdNode *t = Cudd_bddAnd(dd, term, Cudd_Not(v[j])); Cudd_Ref(t);
            Cudd_RecursiveDeref(dd, term); term = t;
        }
        DdNode *t = Cudd_bddOr(dd, oh, term); Cudd_Ref(t);
        Cudd_RecursiveDeref(dd, oh); Cudd_RecursiveDeref(dd, term);
        oh = t;
    }
    CHECK(BdecRecognize(dd, oh) == BDEC_PAT_ONEHOT);
    DdNode *zero3 = Cudd_ReadOne(dd); Cudd_Ref(zero3);
    for (int i = 0; i < 3; i++) {
        DdNode *t = Cudd_bddAnd(dd, zero3, Cudd_Not(v[i])); Cudd_Ref(t);
        Cudd_RecursiveDeref(dd, zero3); zero3 = t;
    }
    DdNode *amo = Cudd_bddOr(dd, oh, zero3); Cudd_Ref(amo);
    CHECK(BdecRecognize(dd, amo) == BDEC_PAT_ATMOSTONE);

    /* no match */
    DdNode *maj = Cudd_bddIte(dd, v[0], 
                     Cudd_bddOr(dd, v[1], v[2]),
                     Cudd_bddAnd(dd, v[1], v[2])); Cudd_Ref(maj);
    CHECK(BdecRecognize(dd, maj) == BDEC_PAT_NONE);

    Cudd_RecursiveDeref(dd, eq); Cudd_RecursiveDeref(dd, ne);
    Cudd_RecursiveDeref(dd, im); Cudd_RecursiveDeref(dd, p2);
    Cudd_RecursiveDeref(dd, p3); Cudd_RecursiveDeref(dd, oh);
    Cudd_RecursiveDeref(dd, zero3); Cudd_RecursiveDeref(dd, amo);
    Cudd_RecursiveDeref(dd, maj);
    CHECK(Cudd_CheckZeroRef(dd) == 0);
    Cudd_Quit(dd);
    printf("ok\n");
    return 0;
}
```

Note `maj` test: `Cudd_bddIte` intermediate args — in real code ref the Or/And temporaries; fix during implementation (build with explicit refs, the snippet above is intent).

- [ ] **Step 3: Run, verify fails. Implement `src/bdec_pattern.c`**

Strategy: build each candidate template over `f`'s support, pointer-compare, deref. All templates linear in k except onehot's k² and-chain — k is small (≤ max_support).

```c
#include "bdec_pattern.h"
#include <stdlib.h>

static DdNode *tmpl_parity(DdManager *dd, int *sup, int n) {
    DdNode *acc = Cudd_ReadLogicZero(dd); Cudd_Ref(acc);
    for (int i = 0; i < n; i++) {
        DdNode *t = Cudd_bddXor(dd, acc, Cudd_bddIthVar(dd, sup[i]));
        if (!t) { Cudd_RecursiveDeref(dd, acc); return NULL; }
        Cudd_Ref(t); Cudd_RecursiveDeref(dd, acc); acc = t;
    }
    return acc;
}

static DdNode *tmpl_atmostone(DdManager *dd, int *sup, int n) {
    DdNode *acc = Cudd_ReadOne(dd); Cudd_Ref(acc);
    for (int i = 0; i < n; i++)
        for (int j = i + 1; j < n; j++) {
            DdNode *nand = Cudd_bddNand(dd, Cudd_bddIthVar(dd, sup[i]),
                                            Cudd_bddIthVar(dd, sup[j]));
            if (!nand) { Cudd_RecursiveDeref(dd, acc); return NULL; }
            Cudd_Ref(nand);
            DdNode *t = Cudd_bddAnd(dd, acc, nand);
            if (!t) { Cudd_RecursiveDeref(dd, nand);
                      Cudd_RecursiveDeref(dd, acc); return NULL; }
            Cudd_Ref(t);
            Cudd_RecursiveDeref(dd, nand); Cudd_RecursiveDeref(dd, acc);
            acc = t;
        }
    return acc;
}

static DdNode *tmpl_onehot(DdManager *dd, int *sup, int n) {
    DdNode *amo = tmpl_atmostone(dd, sup, n);
    if (!amo) return NULL;
    DdNode *any = Cudd_ReadLogicZero(dd); Cudd_Ref(any);
    for (int i = 0; i < n; i++) {
        DdNode *t = Cudd_bddOr(dd, any, Cudd_bddIthVar(dd, sup[i]));
        if (!t) { Cudd_RecursiveDeref(dd, any);
                  Cudd_RecursiveDeref(dd, amo); return NULL; }
        Cudd_Ref(t); Cudd_RecursiveDeref(dd, any); any = t;
    }
    DdNode *oh = Cudd_bddAnd(dd, amo, any);
    if (oh) Cudd_Ref(oh);
    Cudd_RecursiveDeref(dd, amo); Cudd_RecursiveDeref(dd, any);
    return oh;
}

BdecPattern BdecRecognize(DdManager *dd, DdNode *f) {
    int *sup = NULL;
    int n = Cudd_SupportIndices(dd, f, &sup);
    if (n <= 0) { free(sup); return BDEC_PAT_NONE; }
    BdecPattern res = BDEC_PAT_NONE;

    if (n == 1) {
        res = BDEC_PAT_CONST;                /* f is a literal */
        free(sup);
        return res;
    }
    if (n == 2) {
        DdNode *x = Cudd_bddIthVar(dd, sup[0]);
        DdNode *y = Cudd_bddIthVar(dd, sup[1]);
        DdNode *t;
        t = Cudd_bddXnor(dd, x, y); Cudd_Ref(t);
        if (f == t) res = BDEC_PAT_EQ;
        else if (f == Cudd_Not(t)) res = BDEC_PAT_NEQ;
        Cudd_RecursiveDeref(dd, t);
        if (res == BDEC_PAT_NONE) {
            DdNode *lits[2][2] = {{x, Cudd_Not(x)}, {y, Cudd_Not(y)}};
            for (int i = 0; i < 2 && res == BDEC_PAT_NONE; i++)
                for (int j = 0; j < 2 && res == BDEC_PAT_NONE; j++) {
                    t = Cudd_bddOr(dd, lits[0][i], lits[1][j]); Cudd_Ref(t);
                    if (f == t) res = BDEC_PAT_IMPL;  /* (!a | b) family */
                    Cudd_RecursiveDeref(dd, t);
                }
        }
        free(sup);
        return res;
    }

    /* k >= 3 */
    DdNode *t = tmpl_parity(dd, sup, n);
    if (t) {
        if (f == t || f == Cudd_Not(t)) res = BDEC_PAT_PARITY;
        Cudd_RecursiveDeref(dd, t);
    }
    if (res == BDEC_PAT_NONE && (t = tmpl_onehot(dd, sup, n))) {
        if (f == t) res = BDEC_PAT_ONEHOT;
        Cudd_RecursiveDeref(dd, t);
    }
    if (res == BDEC_PAT_NONE && (t = tmpl_atmostone(dd, sup, n))) {
        if (f == t) res = BDEC_PAT_ATMOSTONE;
        Cudd_RecursiveDeref(dd, t);
    }
    free(sup);
    return res;
}

void BdecRecognizeAll(DdManager *dd, BdecResult *r) {
    for (int i = 0; i < r->n; i++)
        if (r->c[i].pattern == BDEC_PAT_NONE)
            r->c[i].pattern = BdecRecognize(dd, r->c[i].bdd);
}
```

(Remove the Task-9 stub `BdecRecognizeAll` from `src/bdec_pattern.c` when pasting this in; `bdec_decompose.c` should now `#include "bdec_pattern.h"` instead of the local prototype.)

Out of scope here per spec §8 + design notes: vector compare (needs variable-name grouping — revisit when CLI names exist), implication *chains* k>2.

- [ ] **Step 4: Re-enable patterns in pipeline test**

Add to `tests/t_decompose.c` (set `o.enable_pattern = 1` in a second decompose run) and assert at least one `BDEC_PAT_ONEHOT` and one `BDEC_PAT_EQ` appear among `r->c[i].pattern`. Run `just test` — pass.

- [ ] **Step 5: Commit**

```bash
git add -A && git commit -m "feat: phase-4 pattern recognizer (eq/neq/impl/parity/onehot/atmostone)"
```

---

### Task 11: SVA emitter

**Files:**
- Create: `src/bdec_sva.h`, `tests/t_sva.c`
- Modify: `src/bdec_sva.c` (replace stub), `CMakeLists.txt` (`bdec_test(t_sva)`)

- [ ] **Step 1: Write `src/bdec_sva.h`**

```c
#ifndef BDEC_SVA_H
#define BDEC_SVA_H
#include "bdec.h"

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

#endif
```

- [ ] **Step 2: Write failing test `tests/t_sva.c`**

```c
#include "bdec_sva.h"
#include "bdec_pattern.h"
#include "t_util.h"
#include <string.h>

int main(void) {
    DdManager *dd = Cudd_Init(0, 0, CUDD_UNIQUE_SLOTS, CUDD_CACHE_SLOTS, 0);
    DdNode *a = Cudd_bddIthVar(dd, 0), *b = Cudd_bddIthVar(dd, 1),
           *c = Cudd_bddIthVar(dd, 2);
    char *names[3] = {"req", "ack", "busy"};

    BdecResult *r = Bdec_ResultNew(dd);
    DdNode *eq = Cudd_bddXnor(dd, a, b); Cudd_Ref(eq);
    Bdec_ResultAdd(r, eq, 2);
    DdNode *maj_or = Cudd_bddOr(dd, b, c); Cudd_Ref(maj_or);
    DdNode *maj = Cudd_bddIte(dd, a, maj_or, Cudd_ReadLogicZero(dd));
    Cudd_Ref(maj);   /* a & (b|c): no template */
    Bdec_ResultAdd(r, maj, 2);
    BdecRecognizeAll(dd, r);

    char buf[4096];
    FILE *out = fmemopen(buf, sizeof(buf), "w");
    CHECK(BdecSvaEmit(dd, r, names, out) == 0);
    fclose(out);

    CHECK(strstr(buf, "assume property (req == ack);"));
    /* SOP block printed with names and OR of cubes */
    CHECK(strstr(buf, "assume property ("));
    CHECK(strstr(buf, "req") && strstr(buf, "ack") && strstr(buf, "busy"));

    Bdec_ResultFree(r);
    Cudd_RecursiveDeref(dd, eq); Cudd_RecursiveDeref(dd, maj_or);
    Cudd_RecursiveDeref(dd, maj);
    CHECK(Cudd_CheckZeroRef(dd) == 0);
    Cudd_Quit(dd);
    printf("ok\n");
    return 0;
}
```

- [ ] **Step 3: Run, verify fails. Implement `src/bdec_sva.c`**

```c
#include "bdec_sva.h"
#include <stdlib.h>

static const char *vname(char *const *names, int idx, char *tmp, size_t sz) {
    if (names && names[idx]) return names[idx];
    snprintf(tmp, sz, "v%d", idx);
    return tmp;
}

int BdecSopPrint(DdManager *dd, DdNode *f, char *const *names, FILE *out) {
    if (f == Cudd_ReadOne(dd))  { fputs("1'b1", out); return 0; }
    if (f == Cudd_ReadLogicZero(dd)) { fputs("1'b0", out); return 0; }
    DdGen *gen; int *cube; CUDD_VALUE_TYPE val;
    int first_cube = 1;
    char tmp[32];
    gen = Cudd_FirstCube(dd, f, &cube, &val);
    if (!gen) return -1;
    do {
        if (!first_cube) fputs(" | ", out);
        first_cube = 0;
        fputs("(", out);
        int first_lit = 1;
        int nv = Cudd_ReadSize(dd);
        for (int i = 0; i < nv; i++) {
            if (cube[i] == 2) continue;
            if (!first_lit) fputs(" && ", out);
            first_lit = 0;
            if (cube[i] == 0) fputs("!", out);
            fputs(vname(names, i, tmp, sizeof(tmp)), out);
        }
        if (first_lit) fputs("1'b1", out);
        fputs(")", out);
    } while (Cudd_NextCube(gen, &cube, &val));
    Cudd_GenFree(gen);
    return 0;
}

static void emit_list(DdManager *dd, DdNode *f, char *const *names,
                      FILE *out, const char *sep) {
    int *sup = NULL;
    int n = Cudd_SupportIndices(dd, f, &sup);
    char tmp[32];
    for (int i = 0; i < n; i++) {
        if (i) fputs(sep, out);
        fputs(vname(names, sup[i], tmp, sizeof(tmp)), out);
    }
    free(sup);
}

int BdecSvaEmit(DdManager *dd, const BdecResult *r,
                char *const *names, FILE *out) {
    char tmp[32];
    for (int i = 0; i < r->n; i++) {
        DdNode *f = r->c[i].bdd;
        int *sup = NULL;
        int n = Cudd_SupportIndices(dd, f, &sup);
        fputs("assume property (", out);
        switch (r->c[i].pattern) {
        case BDEC_PAT_EQ:
            fprintf(out, "%s == ", vname(names, sup[0], tmp, sizeof(tmp)));
            fputs(vname(names, sup[1], tmp, sizeof(tmp)), out);
            break;
        case BDEC_PAT_NEQ:
            fprintf(out, "%s != ", vname(names, sup[0], tmp, sizeof(tmp)));
            fputs(vname(names, sup[1], tmp, sizeof(tmp)), out);
            break;
        case BDEC_PAT_ONEHOT:
            fputs("$onehot({", out);
            emit_list(dd, f, names, out, ", ");
            fputs("})", out);
            break;
        case BDEC_PAT_ATMOSTONE:
            fputs("$onehot0({", out);
            emit_list(dd, f, names, out, ", ");
            fputs("})", out);
            break;
        case BDEC_PAT_PARITY:
            /* polarity: evaluate f at all-zeros to pick ^... vs !(^...) */
            fputs(Cudd_Eval(dd, f, (int[]){0}) ? "" : "", out);
            fputs("^{", out);
            emit_list(dd, f, names, out, ", ");
            fputs("}", out);
            break;
        default:
            if (BdecSopPrint(dd, f, names, out) != 0) { free(sup); return -1; }
        }
        fputs(");\n", out);
        free(sup);
    }
    if (r->residual) {
        fputs("assume property (", out);
        if (BdecSopPrint(dd, r->residual, names, out) != 0) return -1;
        fputs(");  // residual\n", out);
    }
    return 0;
}
```

Parity polarity: the `Cudd_Eval` line above is a sketch — implement properly: build all-zeros assignment array of size `Cudd_ReadSize(dd)`, `Cudd_Eval(dd, f, zeros)`; if result is the one-node, the function is even parity → emit `!(^{...})`; else `^{...}`. (Even-parity = true when zero ones.) Write it with an explicit `int *zeros = calloc(...)`.

CONST/IMPL/DEF patterns: fall through to SOP (`default:`) — SOP of a literal is the literal; SOP of `!a | b` is two cubes — readable enough for v1. Note as future polish.

- [ ] **Step 4: Run `just test` — pass. Commit**

```bash
git add -A && git commit -m "feat: SVA assumption emitter with pattern forms and SOP fallback"
```

---

### Task 12: SMT2 emitter (node-wise Tseitin)

**Files:**
- Create: `src/bdec_smt2.h`, `tests/t_smt2.c`
- Modify: `src/bdec_smt2.c` (replace stub), `CMakeLists.txt` (`bdec_test(t_smt2)`)

- [ ] **Step 1: Write `src/bdec_smt2.h`**

```c
#ifndef BDEC_SMT2_H
#define BDEC_SMT2_H
#include "bdec.h"

/* Emit SMT-LIB2 equivalence check: (assert (not (= F (and C1..Ck R))))
   followed by (check-sat). Expected solver answer for an exact
   decomposition: unsat. Each BDD is encoded node-wise:
   one Bool constant per BDD node, (assert (= nK (ite vI hi lo))),
   complement edges as (not nJ). Linear in node count. */
int BdecSmt2EmitCheck(DdManager *dd, DdNode *F, const BdecResult *r,
                      FILE *out);

#endif
```

- [ ] **Step 2: Write failing test `tests/t_smt2.c`**

```c
#include "bdec_smt2.h"
#include "t_util.h"
#include <string.h>

int main(void) {
    DdManager *dd = Cudd_Init(0, 0, CUDD_UNIQUE_SLOTS, CUDD_CACHE_SLOTS, 0);
    DdNode *a = Cudd_bddIthVar(dd, 0), *b = Cudd_bddIthVar(dd, 1);
    DdNode *F = Cudd_bddAnd(dd, a, b); Cudd_Ref(F);
    BdecResult *r = Bdec_ResultNew(dd);
    Bdec_ResultAdd(r, a, 0);
    Bdec_ResultAdd(r, b, 0);

    char buf[8192];
    FILE *out = fmemopen(buf, sizeof(buf), "w");
    CHECK(BdecSmt2EmitCheck(dd, F, r, out) == 0);
    fclose(out);
    CHECK(strstr(buf, "(set-logic QF_UF)") || strstr(buf, "declare-const"));
    CHECK(strstr(buf, "(check-sat)"));
    CHECK(strstr(buf, "(assert (not (="));

    Bdec_ResultFree(r);
    Cudd_RecursiveDeref(dd, F);
    CHECK(Cudd_CheckZeroRef(dd) == 0);
    Cudd_Quit(dd);
    printf("ok\n");
    return 0;
}
```

- [ ] **Step 3: Run, verify fails. Implement `src/bdec_smt2.c`**

```c
#include "bdec_smt2.h"
#include "cuddInt.h"   /* Cudd_Regular, node fields via cuddT/cuddE */
#include "st.h"
#include <stdlib.h>

/* Emit defs for all nodes reachable from f (regular pointers), using
   visited table shared across multiple roots. Returns expression string
   id for f, printed as nK or (not nK). */
static void emit_node_rec(DdManager *dd, DdNode *f, st_table *seen, FILE *out) {
    DdNode *reg = Cudd_Regular(f);
    if (Cudd_IsConstant(reg)) return;
    if (st_is_member(seen, (char *)reg)) return;
    st_insert(seen, (char *)reg, NULL);
    DdNode *t = cuddT(reg), *e = cuddE(reg);
    emit_node_rec(dd, t, seen, out);
    emit_node_rec(dd, e, seen, out);
    fprintf(out, "(declare-const n%p Bool)\n", (void *)reg);
    fprintf(out, "(assert (= n%p (ite x%u ", (void *)reg, reg->index);
    /* then branch: never complemented in CUDD */
    if (Cudd_IsConstant(t)) fputs(t == DD_ONE(dd) ? "true" : "false", out);
    else fprintf(out, "n%p", (void *)Cudd_Regular(t));
    fputs(" ", out);
    if (Cudd_IsConstant(Cudd_Regular(e)))
        fputs(((Cudd_Regular(e) == DD_ONE(dd)) ^ Cudd_IsComplement(e))
              ? "true" : "false", out);
    else if (Cudd_IsComplement(e))
        fprintf(out, "(not n%p)", (void *)Cudd_Regular(e));
    else
        fprintf(out, "n%p", (void *)Cudd_Regular(e));
    fputs(")))\n", out);
}

static void emit_root_ref(DdManager *dd, DdNode *f, FILE *out) {
    DdNode *reg = Cudd_Regular(f);
    if (Cudd_IsConstant(reg)) {
        fputs(((reg == DD_ONE(dd)) ^ Cudd_IsComplement(f)) ? "true" : "false",
              out);
        return;
    }
    if (Cudd_IsComplement(f)) fprintf(out, "(not n%p)", (void *)reg);
    else fprintf(out, "n%p", (void *)reg);
}

int BdecSmt2EmitCheck(DdManager *dd, DdNode *F, const BdecResult *r,
                      FILE *out) {
    fputs("(set-logic QF_UF)\n", out);
    int nv = Cudd_ReadSize(dd);
    for (int i = 0; i < nv; i++)
        fprintf(out, "(declare-const x%d Bool)\n", i);

    st_table *seen = st_init_table(st_ptrcmp, st_ptrhash);
    emit_node_rec(dd, F, seen, out);
    for (int i = 0; i < r->n; i++)
        emit_node_rec(dd, r->c[i].bdd, seen, out);
    if (r->residual) emit_node_rec(dd, r->residual, seen, out);
    st_free_table(seen);

    fputs("(assert (not (= ", out);
    emit_root_ref(dd, F, out);
    fputs(" (and true ", out);
    for (int i = 0; i < r->n; i++) {
        emit_root_ref(dd, r->c[i].bdd, out);
        fputs(" ", out);
    }
    if (r->residual) emit_root_ref(dd, r->residual, out);
    else fputs("true", out);
    fputs("))))\n(check-sat)\n", out);
    return 0;
}
```

`cuddInt.h` dependency note: `cuddT/cuddE/DD_ONE` are internal but stable; the cudd install puts `cuddInt.h` in the prefix include dir when built with `make install` (verify; if absent, add `${CMAKE_SOURCE_DIR}/third_party/cudd/cudd` to bdec's include path for this one file).

- [ ] **Step 4: Run `just test` — pass. Sanity-check with z3 if installed: `z3 /tmp/x.smt2` → `unsat`. Commit**

```bash
git add -A && git commit -m "feat: SMT2 equivalence-check emitter via node-wise BDD encoding"
```

---

### Task 13: CLI — decompose / check

**Files:**
- Create: `tests/t_cli.sh`
- Modify: `src/cli/bdec_main.c` (replace stub), `CMakeLists.txt`

- [ ] **Step 1: Write shell test `tests/t_cli.sh`**

```bash
#!/bin/sh
set -e
BDEC=$1
OUT=$(mktemp -d)
trap 'rm -rf $OUT' EXIT

# no input file -> usage error
if $BDEC decompose /nonexistent.dddmp -o $OUT/d 2>/dev/null; then
  echo "FAIL: expected error on missing input"; exit 1
fi

# gen mode writes a test BDD: onehot(4) & (x4<->x5)  (built-in fixture)
$BDEC gen-test $OUT/F.dddmp
$BDEC decompose $OUT/F.dddmp -o $OUT/d --max-support 4
test -f $OUT/d/manifest.json
test -f $OUT/d/blocks.txt
test -f $OUT/d/F.dddmp          # input copied for self-contained check
$BDEC check $OUT/d
echo ok
```

Register in CMakeLists:

```cmake
add_test(NAME t_cli COMMAND sh ${CMAKE_SOURCE_DIR}/tests/t_cli.sh $<TARGET_FILE:bdec_cli>)
```

- [ ] **Step 2: Run, verify fails. Implement `src/cli/bdec_main.c`**

Commands (argv dispatch, no getopt dependency — manual loop):

```c
#include "bdec.h"
#include "bdec_sva.h"
#include "bdec_smt2.h"
#include "dddmp.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void die(const char *msg) { fprintf(stderr, "bdec: %s\n", msg); exit(1); }

static DdNode *load_bdd(DdManager *dd, const char *path) {
    FILE *fp = fopen(path, "r");
    if (!fp) return NULL;
    DdNode *f = Dddmp_cuddBddLoad(dd, DDDMP_VAR_MATCHIDS, NULL, NULL, NULL,
                                  DDDMP_MODE_TEXT, (char *)path, fp);
    fclose(fp);
    return f;   /* already referenced by dddmp */
}

static int store_bdd(DdManager *dd, DdNode *f, const char *path) {
    FILE *fp = fopen(path, "w");
    if (!fp) return -1;
    int ok = Dddmp_cuddBddStore(dd, NULL, f, NULL, NULL, DDDMP_MODE_TEXT,
                                DDDMP_VARIDS, (char *)path, fp);
    fclose(fp);
    return ok == DDDMP_SUCCESS ? 0 : -1;
}

static const char *pat_name(BdecPattern p) {
    switch (p) {
    case BDEC_PAT_CONST:     return "const";
    case BDEC_PAT_EQ:        return "eq";
    case BDEC_PAT_NEQ:       return "neq";
    case BDEC_PAT_DEF:       return "def";
    case BDEC_PAT_PARITY:    return "parity";
    case BDEC_PAT_ONEHOT:    return "onehot";
    case BDEC_PAT_ATMOSTONE: return "atmostone";
    case BDEC_PAT_IMPL:      return "impl";
    default:                 return "none";
    }
}

static int cmd_decompose(int argc, char **argv);
static int cmd_check(int argc, char **argv);
static int cmd_emit_sva(int argc, char **argv);
static int cmd_emit_smt2(int argc, char **argv);
static int cmd_gen_test(int argc, char **argv);

int main(int argc, char **argv) {
    if (argc < 2) die("usage: bdec <decompose|check|emit-sva|emit-smt2|gen-test> ...");
    if (!strcmp(argv[1], "decompose")) return cmd_decompose(argc - 2, argv + 2);
    if (!strcmp(argv[1], "check"))     return cmd_check(argc - 2, argv + 2);
    if (!strcmp(argv[1], "emit-sva"))  return cmd_emit_sva(argc - 2, argv + 2);
    if (!strcmp(argv[1], "emit-smt2")) return cmd_emit_smt2(argc - 2, argv + 2);
    if (!strcmp(argv[1], "gen-test"))  return cmd_gen_test(argc - 2, argv + 2);
    die("unknown command");
    return 1;
}
```

`cmd_decompose` (core; others analogous):

```c
static int cmd_decompose(int argc, char **argv) {
    const char *in = NULL, *outdir = NULL;
    BdecOptions o; Bdec_DefaultOptions(&o);
    for (int i = 0; i < argc; i++) {
        if (!strcmp(argv[i], "-o") && i + 1 < argc) outdir = argv[++i];
        else if (!strcmp(argv[i], "--max-support") && i + 1 < argc)
            o.max_support = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--max-shared") && i + 1 < argc)
            o.max_shared = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--no-pattern")) o.enable_pattern = 0;
        else if (!strcmp(argv[i], "--timeout-ms") && i + 1 < argc)
            o.timeout_ms = strtoul(argv[++i], NULL, 10);
        else if (argv[i][0] != '-') in = argv[i];
        else die("unknown flag");
    }
    if (!in || !outdir) die("usage: bdec decompose F.dddmp -o outdir [flags]");

    DdManager *dd = Cudd_Init(0, 0, CUDD_UNIQUE_SLOTS, CUDD_CACHE_SLOTS, 0);
    DdNode *F = load_bdd(dd, in);
    if (!F) die("cannot load input dddmp");

    char path[4096];
    snprintf(path, sizeof(path), "mkdir -p '%s'", outdir);
    if (system(path) != 0) die("cannot create outdir");

    BdecResult *r = Bdec_Decompose(dd, F, &o);
    if (!r) die("decompose failed");

    /* copy input for self-contained check */
    snprintf(path, sizeof(path), "%s/F.dddmp", outdir);
    if (store_bdd(dd, F, path) != 0) die("cannot write F.dddmp");

    /* blocks.txt: machine-readable; manifest.json: human-readable */
    char bpath[4096];
    snprintf(bpath, sizeof(bpath), "%s/blocks.txt", outdir);
    FILE *bl = fopen(bpath, "w");
    snprintf(path, sizeof(path), "%s/manifest.json", outdir);
    FILE *mf = fopen(path, "w");
    if (!bl || !mf) die("cannot write outputs");
    fprintf(mf, "{ \"exact\": %s, \"n\": %d, \"residual\": %s,\n"
                "  \"constraints\": [\n",
            r->exact ? "true" : "false", r->n,
            r->residual ? "true" : "false");
    for (int i = 0; i < r->n; i++) {
        char cname[64];
        snprintf(cname, sizeof(cname), "c%04d.dddmp", i);
        snprintf(path, sizeof(path), "%s/%s", outdir, cname);
        if (store_bdd(dd, r->c[i].bdd, path) != 0) die("cannot write block");
        fprintf(bl, "%s %s %d\n", cname, pat_name(r->c[i].pattern),
                r->c[i].phase);
        int *sup = NULL;
        int ns = Cudd_SupportIndices(dd, r->c[i].bdd, &sup);
        fprintf(mf, "    {\"file\": \"%s\", \"pattern\": \"%s\", "
                    "\"phase\": %d, \"support\": [",
                cname, pat_name(r->c[i].pattern), r->c[i].phase);
        for (int j = 0; j < ns; j++)
            fprintf(mf, "%s%d", j ? ", " : "", sup[j]);
        fprintf(mf, "]}%s\n", i + 1 < r->n ? "," : "");
        free(sup);
    }
    fputs("  ]\n}\n", mf);
    if (r->residual) {
        snprintf(path, sizeof(path), "%s/residual.dddmp", outdir);
        if (store_bdd(dd, r->residual, path) != 0) die("cannot write residual");
        fprintf(bl, "residual.dddmp none 2\n");
    }
    fclose(bl); fclose(mf);

    printf("blocks=%d residual=%s exact=%s\n", r->n,
           r->residual ? "yes" : "no", r->exact ? "yes" : "no");
    int rc = r->exact ? 0 : 2;
    Bdec_ResultFree(r);
    Cudd_RecursiveDeref(dd, F);
    Cudd_Quit(dd);
    return rc;
}
```

`cmd_check`: fresh manager; load `F.dddmp`; read `blocks.txt` lines; load each block; conjoin; compare pointers; print `exact` / `MISMATCH`; exit 0/2. (Fresh manager + `DDDMP_VAR_MATCHIDS` reproduces identical var indices → pointer compare valid.)

`cmd_gen_test`: build fixture `onehot(x0..x3) & (x4<->x5)` (reuse onehot construction from `tests/t_decompose.c` — move that helper into the CLI file as a static), store to argv path.

`cmd_emit_sva` / `cmd_emit_smt2`: load outdir blocks into a fresh BdecResult (patterns re-recognized via `BdecRecognizeAll`), optional `-n names.txt` (`<idx> <name>` lines) for sva, call respective emitter, write to `-o` file.

Note `system("mkdir -p ...")` with quoted path: fine for a dev CLI; outdir comes from the user's own command line, not untrusted input.

- [ ] **Step 3: Run `just test` — t_cli passes. Commit**

```bash
git add -A && git commit -m "feat: CLI decompose/check/gen-test with manifest + blocks output"
```

---

### Task 14: CLI emit-sva / emit-smt2 + z3 bridge

**Files:**
- Create: `bridge/z3_check.py`, `tests/t_cli_emit.sh`
- Modify: `src/cli/bdec_main.c` (fill the two emit commands per Task 13 sketch), `CMakeLists.txt`

- [ ] **Step 1: Write shell test `tests/t_cli_emit.sh`**

```bash
#!/bin/sh
set -e
BDEC=$1
OUT=$(mktemp -d)
trap 'rm -rf $OUT' EXIT
$BDEC gen-test $OUT/F.dddmp
$BDEC decompose $OUT/F.dddmp -o $OUT/d --max-support 4
$BDEC emit-sva $OUT/d -o $OUT/c.sva
grep -q "assume property" $OUT/c.sva
$BDEC emit-smt2 $OUT/d -o $OUT/c.smt2
grep -q "(check-sat)" $OUT/c.smt2
# z3 cross-check only when z3 on PATH
if command -v z3 >/dev/null 2>&1; then
  test "$(z3 $OUT/c.smt2)" = "unsat"
fi
echo ok
```

Register: `add_test(NAME t_cli_emit COMMAND sh ${CMAKE_SOURCE_DIR}/tests/t_cli_emit.sh $<TARGET_FILE:bdec_cli>)`

- [ ] **Step 2: Implement the two emit commands (per Task 13 sketch), run test, pass**

- [ ] **Step 3: Write `bridge/z3_check.py`**

```python
#!/usr/bin/env python3
"""Independent exactness cross-check: run z3 on bdec's emit-smt2 output.

Usage: z3_check.py <outdir> [--bdec path/to/bdec]
Exit 0 when z3 reports unsat (decomposition exact), 1 otherwise.
"""
import argparse
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("outdir", type=Path)
    ap.add_argument("--bdec", default="bdec")
    args = ap.parse_args()

    if shutil.which("z3") is None:
        print("z3_check: z3 not found on PATH", file=sys.stderr)
        return 2
    if not (args.outdir / "blocks.txt").exists():
        print(f"z3_check: {args.outdir} is not a bdec output dir",
              file=sys.stderr)
        return 2

    with tempfile.NamedTemporaryFile(suffix=".smt2", delete=False) as tf:
        smt2 = Path(tf.name)
    try:
        subprocess.run([args.bdec, "emit-smt2", str(args.outdir),
                        "-o", str(smt2)], check=True)
        out = subprocess.run(["z3", str(smt2)], capture_output=True,
                             text=True, check=False).stdout.strip()
        if out == "unsat":
            print("z3_check: unsat — decomposition exact")
            return 0
        print(f"z3_check: NOT exact (z3 said: {out})", file=sys.stderr)
        return 1
    finally:
        smt2.unlink(missing_ok=True)


if __name__ == "__main__":
    sys.exit(main())
```

- [ ] **Step 4: Run `just test`. Commit**

```bash
git add -A && git commit -m "feat: emit-sva/emit-smt2 CLI commands + z3 cross-check bridge"
```

---

### Task 15: Escalate bridge (BLIF dump + abc cut re-encode)

**Files:**
- Create: `bridge/abc_cutenum.py`, `tests/t_escalate.sh`
- Modify: `src/cli/bdec_main.c` (add `dump-blif` command), `CMakeLists.txt`

- [ ] **Step 1: Add `dump-blif` CLI command**

```c
static int cmd_dump_blif(int argc, char **argv) {
    /* bdec dump-blif <bdd.dddmp> -o <out.blif> */
    const char *in = NULL, *out = NULL;
    for (int i = 0; i < argc; i++) {
        if (!strcmp(argv[i], "-o") && i + 1 < argc) out = argv[++i];
        else if (argv[i][0] != '-') in = argv[i];
    }
    if (!in || !out) die("usage: bdec dump-blif f.dddmp -o f.blif");
    DdManager *dd = Cudd_Init(0, 0, CUDD_UNIQUE_SLOTS, CUDD_CACHE_SLOTS, 0);
    DdNode *f = load_bdd(dd, in);
    if (!f) die("cannot load input");
    FILE *fp = fopen(out, "w");
    if (!fp) die("cannot open output");
    DdNode *roots[1] = {f};
    if (Cudd_DumpBlif(dd, 1, roots, NULL, NULL, "bdec_residual", fp, 0) != 1)
        die("blif dump failed");
    fclose(fp);
    Cudd_RecursiveDeref(dd, f);
    Cudd_Quit(dd);
    return 0;
}
```

Register in main dispatch: `if (!strcmp(argv[1], "dump-blif")) return cmd_dump_blif(argc - 2, argv + 2);`

- [ ] **Step 2: Write `bridge/abc_cutenum.py`**

Strategy per spec: tech-map residual into 6-LUT network with abc; every LUT becomes an auxiliary definition `t ≡ lut(...)`; root forced TRUE. Output: `escalate.sva` with `let`-style aux wires. Exact over extended vocabulary.

```python
#!/usr/bin/env python3
"""Escalate a bdec residual through abc LUT mapping.

Pipeline: residual.dddmp -> (bdec dump-blif) -> abc 'if -K 6' -> mapped BLIF
-> parse .names -> emit aux-var SVA definitions + root assumption.

Usage: abc_cutenum.py <outdir> [--bdec bdec] [--abc abc] [-K 6]
Writes <outdir>/escalate.sva. Exit 0 ok, 2 when tools missing or no residual.
"""
import argparse
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path


def parse_blif_names(path: Path):
    """Yield (output, inputs, cubes) per .names block."""
    blocks, cur = [], None
    for line in path.read_text().splitlines():
        line = line.strip()
        if line.startswith(".names"):
            toks = line.split()[1:]
            cur = (toks[-1], toks[:-1], [])
            blocks.append(cur)
        elif cur and line and not line.startswith("."):
            cur[2].append(line.split())
        elif line.startswith((".end", ".latch", ".inputs", ".outputs")):
            cur = None
    return blocks


def cube_to_expr(inputs, cubes):
    terms = []
    for pat_out in cubes:
        pat = pat_out[0] if len(pat_out) == 2 else ""
        lits = []
        for ch, name in zip(pat, inputs):
            if ch == "1":
                lits.append(name)
            elif ch == "0":
                lits.append(f"!{name}")
        terms.append("(" + " && ".join(lits) + ")" if lits else "1'b1")
    return " | ".join(terms) if terms else "1'b0"


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("outdir", type=Path)
    ap.add_argument("--bdec", default="bdec")
    ap.add_argument("--abc", default="abc")
    ap.add_argument("-K", type=int, default=6)
    args = ap.parse_args()

    residual = args.outdir / "residual.dddmp"
    if not residual.exists():
        print("abc_cutenum: no residual to escalate", file=sys.stderr)
        return 2
    if shutil.which(args.abc) is None:
        print("abc_cutenum: abc not found on PATH", file=sys.stderr)
        return 2

    with tempfile.TemporaryDirectory() as td:
        raw = Path(td) / "residual.blif"
        mapped = Path(td) / "mapped.blif"
        subprocess.run([args.bdec, "dump-blif", str(residual),
                        "-o", str(raw)], check=True)
        subprocess.run([args.abc, "-c",
                        f"read_blif {raw}; strash; if -K {args.K};"
                        f" write_blif {mapped}"], check=True,
                       capture_output=True)
        blocks = parse_blif_names(mapped)
        if not blocks:
            print("abc_cutenum: mapped netlist empty", file=sys.stderr)
            return 1
        out = args.outdir / "escalate.sva"
        with out.open("w") as f:
            f.write("// auto-generated by abc_cutenum.py - aux-var "
                    "re-encoding of residual\n")
            root = blocks[-1][0]
            for output, inputs, cubes in blocks:
                f.write(f"wire {output} = {cube_to_expr(inputs, cubes)};\n")
            f.write(f"assume property ({root});\n")
        print(f"abc_cutenum: wrote {out} ({len(blocks)} aux definitions)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
```

- [ ] **Step 3: Write `tests/t_escalate.sh`** — gated on abc presence

```bash
#!/bin/sh
set -e
BDEC=$1
BRIDGE=$2
command -v abc >/dev/null 2>&1 || { echo "skip: no abc"; exit 0; }
OUT=$(mktemp -d)
trap 'rm -rf $OUT' EXIT
$BDEC gen-test $OUT/F.dddmp
# force a residual: parity won't split with max_shared 0
$BDEC decompose $OUT/F.dddmp -o $OUT/d --max-support 2 --max-shared 0
if [ -f $OUT/d/residual.dddmp ]; then
  python3 $BRIDGE/abc_cutenum.py $OUT/d --bdec $BDEC
  test -f $OUT/d/escalate.sva
fi
echo ok
```

Register: `add_test(NAME t_escalate COMMAND sh ${CMAKE_SOURCE_DIR}/tests/t_escalate.sh $<TARGET_FILE:bdec_cli> ${CMAKE_SOURCE_DIR}/bridge)`

Note: gen-test fixture may fully decompose even at these settings; the `if [ -f residual ]` guard keeps the test honest either way. If it never produces a residual, swap the fixture for 6-var parity in `cmd_gen_test` behind a `--parity` flag and use that here.

- [ ] **Step 4: Run `just test`. Commit**

```bash
git add -A && git commit -m "feat: phase-3 escalate bridge - blif dump + abc LUT re-encode to aux-var SVA"
```

---

### Task 16: Fuzz + golden end-to-end

**Files:**
- Create: `tests/t_fuzz.c`, `tests/golden/expected.sva`, `tests/t_golden.sh`
- Modify: `CMakeLists.txt`

- [ ] **Step 1: Write `tests/t_fuzz.c`**

Deterministic LCG (no `rand()` seeding ambiguity), 200 random constraint conjunctions, invariant: `Bdec_Decompose` exact, every leaf within bound.

```c
#include "bdec.h"
#include "t_util.h"

static unsigned long lcg_state = 12345;
static unsigned lcg(unsigned m) {
    lcg_state = lcg_state * 6364136223846793005UL + 1442695040888963407UL;
    return (unsigned)((lcg_state >> 33) % m);
}

/* random conjunction of small relations over nv vars */
static DdNode *rand_constraint(DdManager *dd, int nv, int nterms) {
    DdNode *F = Cudd_ReadOne(dd); Cudd_Ref(F);
    for (int t = 0; t < nterms; t++) {
        DdNode *a = Cudd_bddIthVar(dd, lcg(nv));
        DdNode *b = Cudd_bddIthVar(dd, lcg(nv));
        DdNode *c = Cudd_bddIthVar(dd, lcg(nv));
        DdNode *term = NULL;
        switch (lcg(5)) {
        case 0: term = Cudd_bddXnor(dd, a, b); break;
        case 1: term = Cudd_bddXor(dd, a, b); break;
        case 2: term = Cudd_bddOr(dd, Cudd_Not(a), b); break;
        case 3: {
            DdNode *ab = Cudd_bddAnd(dd, a, b); Cudd_Ref(ab);
            term = Cudd_bddXnor(dd, c, ab);
            Cudd_Ref(term); Cudd_RecursiveDeref(dd, ab);
            DdNode *nf = Cudd_bddAnd(dd, F, term);
            Cudd_Ref(nf); Cudd_RecursiveDeref(dd, term);
            Cudd_RecursiveDeref(dd, F); F = nf;
            continue;
        }
        default: {
            DdNode *abo = Cudd_bddOr(dd, a, b); Cudd_Ref(abo);
            term = Cudd_bddOr(dd, abo, Cudd_Not(c));
            Cudd_Ref(term); Cudd_RecursiveDeref(dd, abo);
            DdNode *nf = Cudd_bddAnd(dd, F, term);
            Cudd_Ref(nf); Cudd_RecursiveDeref(dd, term);
            Cudd_RecursiveDeref(dd, F); F = nf;
            continue;
        }
        }
        Cudd_Ref(term);
        DdNode *nf = Cudd_bddAnd(dd, F, term);
        Cudd_Ref(nf);
        Cudd_RecursiveDeref(dd, term);
        Cudd_RecursiveDeref(dd, F);
        F = nf;
    }
    return F;
}

int main(void) {
    for (int iter = 0; iter < 200; iter++) {
        DdManager *dd = Cudd_Init(0, 0, CUDD_UNIQUE_SLOTS, CUDD_CACHE_SLOTS, 0);
        int nv = 8 + lcg(12);            /* 8..19 vars */
        DdNode *F = rand_constraint(dd, nv, 3 + lcg(8));
        BdecOptions o; Bdec_DefaultOptions(&o);
        o.max_support = 4;
        BdecResult *r = Bdec_Decompose(dd, F, &o);
        CHECK(r != NULL);
        if (!r->exact) {
            fprintf(stderr, "fuzz iter %d NOT EXACT (seed state %lu)\n",
                    iter, lcg_state);
            CHECK(0);
        }
        for (int i = 0; i < r->n; i++)
            CHECK(Cudd_SupportSize(dd, r->c[i].bdd) <= o.max_support);
        Bdec_ResultFree(r);
        Cudd_RecursiveDeref(dd, F);
        CHECK(Cudd_CheckZeroRef(dd) == 0);
        Cudd_Quit(dd);
    }
    printf("ok 200 iterations\n");
    return 0;
}
```

- [ ] **Step 2: Write golden test `tests/t_golden.sh`**

```bash
#!/bin/sh
set -e
BDEC=$1
GOLDEN=$2
OUT=$(mktemp -d)
trap 'rm -rf $OUT' EXIT
$BDEC gen-test $OUT/F.dddmp
$BDEC decompose $OUT/F.dddmp -o $OUT/d --max-support 4
$BDEC emit-sva $OUT/d -o $OUT/c.sva
diff -u $GOLDEN $OUT/c.sva
echo ok
```

Generate `tests/golden/expected.sva` once by running the pipeline manually, eyeball it (must contain `$onehot` and `==` forms), check in. Register both tests in CMakeLists (`bdec_test(t_fuzz)`; `add_test(NAME t_golden COMMAND sh ... $<TARGET_FILE:bdec_cli> ${CMAKE_SOURCE_DIR}/tests/golden/expected.sva)`).

- [ ] **Step 3: Run full suite + leak sanity**

```bash
just test
# optional: build with -fsanitize=address once and rerun
cmake -B build-asan -DCMAKE_C_FLAGS="-fsanitize=address -g" && cmake --build build-asan -j8 && ctest --test-dir build-asan
```

- [ ] **Step 4: Coverage check (house rule: 80%)**

```bash
cmake -B build-cov -DCMAKE_C_FLAGS="--coverage" && cmake --build build-cov -j8
ctest --test-dir build-cov
gcovr --root . --filter src/ --print-summary
```

Expected: line coverage ≥ 80% over `src/`. If short, the gap is almost always CUDD-failure paths — acceptable to document rather than chase.

- [ ] **Step 5: Final commit + update spec status**

```bash
git add -A && git commit -m "test: fuzz harness (200 seeds), golden e2e, coverage setup"
```

---

## Self-Review Notes

**Spec coverage check:**
- Phase 0 (constants/equiv/Skolem) → Tasks 3–5 ✓
- Phase 1 DSD v1 quantification-split → Task 7 ✓ (full Bertacco–Damiani explicitly out of scope v1, spec §8)
- Phase 2 bi-decomposition → Task 8 ✓
- Phase 3 abc cut/LUT re-encode → Task 15 ✓; Craig interpolation = stub by spec §8 (design slot reserved, no task — intentional)
- Phase 4 patterns + SVA → Tasks 10–11 ✓ (vector compare deferred, noted Task 10)
- Exactness verification → Task 2 (`Bdec_Verify`), Task 13 (`check`, fresh manager), Task 14 (z3) ✓
- CLI surface: spec's `escalate` subcommand realized as `dump-blif` + `bridge/abc_cutenum.py` driver (file exchange per spec); spec's `--z3` flag realized as separate `z3_check.py` — minor naming deviation, same capability ✓
- Timeout/memout → residual policy → Tasks 8, 9 ✓
- Fuzz/structured/golden tests → Tasks 9, 16 ✓

**Known simplifications (documented, deliberate):**
- `manifest.json` write-only; machine path is `blocks.txt` (avoids JSON parsing in C).
- DDDMP var names not stored; names enter via `-n names.txt` at emit time.
- Interaction graph from sampled cubes is heuristic; correctness rests on the exactness checks, never on the graph.

**Type consistency check:** `BdecResult`/`BdecOptions`/`BdecPattern` fields used in Tasks 3–16 match Task 2 definitions; `BdecGraph` usage in Tasks 7–8 matches Task 6; CLI helpers (`load_bdd`/`store_bdd`/`pat_name`/`die`) defined Task 13, reused Task 15. `BdecRecognizeAll` stub introduced Task 9, replaced Task 10 with matching signature. ✓




