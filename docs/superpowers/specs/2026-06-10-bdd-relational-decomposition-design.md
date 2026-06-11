# BDD Relational Decomposition (`bdec`) — Design Spec

**Date:** 2026-06-10
**Status:** Approved design, pre-implementation

## 1. Problem

Given a BDD `F(x1..xn)` representing a constraint that must be TRUE (a
characteristic function used by a symbolic simulation engine), decompose it
exactly into a conjunction of relational sub-constraints, each over a small
subset of the support variables:

```
F  ≡  C1 ∧ C2 ∧ ... ∧ Ck ∧ R
```

- Each `Ci` has small support (target: ≤ `max_support`, default 8).
- `R` (residual) holds whatever does not factor; may be absent.
- Decomposition is **exact** — the conjunction is equivalent to `F`, verified
  mechanically. No information loss, no over-approximation.

### Motivation

A symbolic simulator accumulates architectural design constraints from
multi-cycle sequential SVA assumptions; the conjoined constraint BDD grows
each cycle and eventually blows up CUDD. The simulator hands `bdec` its
accumulated `DdNode*`; `bdec` finds the relational structure hidden in it.
How and when the simulator invokes the decomposition (and how it manages
time-stamped variables) is entirely the caller's concern — `bdec` sees only
a BDD and its support variables.

### Downstream uses

1. **Symbolic simulation:** replace one monolithic BDD constraint with a
   network of small BDDs to avoid blowup during image computation.
2. **SVA assumption extraction:** each `Ci` is implied by `F`, so each can be
   emitted as `assume property (...)` to divide and conquer design
   verification. Exactness means the assumption set is also complete.

### Scale target

Medium: 100–1k support variables, BDDs up to ~10M nodes.

## 2. Architecture: Cost-Cascaded CUDD Pipeline

Chosen over AIG-first (ABC-centric) and Z3 template-CEGAR alternatives because
input arrives as a BDD, and the key exactness test is a free pointer compare
in CUDD:

```
F_A = ∃X_B.F    F_B = ∃X_A.F        (Cudd_bddExistAbstract)
split exact  ⟺  F_A ∧ F_B == F      (pointer compare)
```

Phases ordered by cost; each phase alone delivers value; pipeline always
terminates with an exact result (worst case: everything in residual).

| Phase | Technique | Role |
|-------|-----------|------|
| 0 | Support analysis, hidden equivalence, Skolem extraction | Peel forced constants, forced equivalences, functionally determined variables |
| 1 | Disjoint support decomposition | Free exact AND-splits, variable grouping |
| 2 | Conjunctive bi-decomposition | Overlapping-support splits guided by interaction graph |
| 3 | Cut enumeration (ABC), Craig interpolation | Offline escalation on residual via file exchange |
| 4 | Pattern recognition | Named relations → readable SVA; ISOP fallback |

## 3. Components

```
cudd_opt/
├── lib/                      # core C library, CUDD only dependency
│   ├── bdec_peel.c/h         # phase 0
│   ├── bdec_dsd.c/h          # phase 1
│   ├── bdec_bidec.c/h        # phase 2
│   ├── bdec_partition.c/h    # variable interaction graph + partition heuristics
│   ├── bdec_result.c/h       # constraint list type, exactness checker
│   └── bdec.h                # public API
├── cli/
│   └── bdec_main.c           # CLI driver
├── bridge/                   # phase 3, Python, optional
│   ├── abc_cutenum.py        # AIGER → abc cut enumeration → aux-var re-encode
│   └── z3_check.py           # independent exactness cross-check (SMT)
├── emit/
│   ├── bdec_pattern.c/h      # phase 4 relation recognizer
│   └── bdec_sva.c/h          # SVA emitter, ISOP fallback
└── tests/
```

### Public API

```c
typedef struct {
    DdNode  **constraints;   // each Ci, referenced
    int      n;
    DdNode  *residual;       // NULL if fully decomposed
    int      exact;          // set only after mechanical verification
} BdecResult;

BdecResult *Bdec_Decompose(DdManager *dd, DdNode *F, BdecOptions *opt);
```

`BdecOptions` carries: `max_support` (leaf acceptance, default 8),
`max_shared` (bi-decomposition shared-set cap, default 4),
`phase_timeout_ms`, debug-verify flag, pattern-recognition toggle.

The residual field is always part of the type: if a phase stalls, the
unfactored block lands in `residual` and the result remains exact by
construction.

## 4. Algorithms

### Phase 0 — Peeling (`bdec_peel.c`), iterate to fixpoint

1. **Forced constants:** `F ∧ ¬xi == 0` → emit `Ci = xi`, set `F := F|xi=1`.
   (Symmetric for forced-0.)
2. **Forced equivalence/antivalence:** pairwise test `F ∧ (x ⊕ y) == 0`
   (resp. `x ≡ y`). Prune the O(n²) pair space with cofactor minterm-count
   signatures (`Cudd_CountMinterm` per cofactor, cached); only
   signature-equal pairs get the real test. On hit: emit `x ≡ y`, substitute
   `y := x` via `Cudd_bddCompose`, drop the variable.
3. **Determined variables (Skolem extraction):** `x` is functionally
   determined iff `F|x=0 ∧ F|x=1 == 0`. Skolem function `g` is chosen inside
   the interval `[F|x=1, ¬F|x=0]`, minimized with `Cudd_bddLICompaction`
   using don't-care `¬∃x.F` — the objective is minimizing g's **support**,
   not just node count. Emit `Ci = (x ≡ g)`, set `F := ∃x.F`. Peel the
   variable with the smallest interval support first and re-check the others
   after each peel (peeling changes determinedness).

### Phase 1 — Disjoint support decomposition (`bdec_dsd.c`)

Bertacco–Damiani style decomposition tree on the reduced `F`. Only AND nodes
on the root spine are consumed: `F = G1 ∧ G2 ∧ ...` with disjoint supports →
independent blocks, recurse pipeline per block. OR/XOR/PRIME roots do not
split conjunctively but their sub-function grouping seeds phase-2 partitions.

**v1 fallback:** full B–D is nontrivial; initial implementation uses top-down
quantification splitting over connected components of the variable
interaction graph, which finds the same AND-splits. Real DSD is a later
upgrade.

### Phase 2 — Conjunctive bi-decomposition (`bdec_bidec.c`), per block B

1. Build a **variable interaction graph** (heuristic, pluggable; v1 weight =
   co-occurrence in a sampled ISOP cube cover of B).
2. Candidate partition `(X_A, X_C, X_B)` from min-cut / greedy modularity;
   `X_C` = cut variables (shared support).
3. Exactness test: `(∃X_B.B) ∧ (∃X_A.B) == B` (pointer compare). Pass →
   recurse on both projections. Fail → move the highest-interaction variable
   into `X_C` and retry. Give up when `|X_C| > max_shared` → block goes to
   residual.
4. Leaf acceptance: `|support| ≤ max_support`.

### Phase 3 — Bridge escalation (residual only, offline, optional)

- Dump residual → BLIF (`Cudd_DumpBlif`) → `abc -c "read; strash"` → AIGER.
- **Cut enumeration:** abc enumerates k-cuts; the Python driver picks
  high-reuse cut functions `h` and introduces auxiliary variables
  `t ≡ h(...)`. The constraint set becomes `{t ≡ h} ∪ decompose(F[t/h])` —
  exact over the extended vocabulary; on the SVA side aux vars become
  intermediate wires / `let` bindings.
- **Craig interpolation (later, optional):** glue-constraint synthesis in CNF
  when the residual is too big to re-import as a BDD. Note: while blocks fit
  in BDD form, plain quantification already yields the strongest bounds, so
  interpolation is deliberately last.

### Phase 4 — Recognition and emission (`bdec_pattern.c`, `bdec_sva.c`)

Per final `Ci` (small support k):

- Try templates: equality, xor/parity, mutex, one-hot, ≤1-hot, implication
  chain, vector comparison (when variable naming reveals bit-vector
  grouping). A template match = build the candidate relation BDD over the
  block's support and pointer-compare. Cheap because k is small.
- No match → `Cudd_zddIsop` sum-of-products → generic SVA boolean expression.
- Emit `assume property (...)` list plus a manifest entry (vars, pattern tag,
  source phase, exact flag).

## 5. CLI, Formats, Data Flow

**Input:** DDDMP primary (native, lossless; variable names via DDDMP varname
header or sidecar `.vars` file). BLIF secondary (tests, ABC round-trips).

```
bdec decompose F.dddmp -o out/           # phases 0–2 + 4
     --max-support 8 --max-shared 4
     --no-pattern                        # raw blocks only
bdec escalate out/residual.dddmp -o out/ # phase 3, drives abc via files
bdec check out/                          # re-conjoin blocks, compare vs F.dddmp
     [--z3]                              # optional SMT cross-check
bdec emit-sva out/ -o constraints.sva
```

**Output directory:**

```
out/
├── manifest.json     # per-constraint: id, support vars, pattern tag, phase, exact flag
├── c0001.dddmp ...   # each block as a re-importable BDD
├── residual.dddmp    # if any
└── constraints.sva   # after emit-sva
```

`manifest.json` is the single source of truth; `check` and `emit-sva` operate
from it. In-process integration (e.g. symbolic simulator) links the library
and calls `Bdec_Decompose` directly — the CLI is the same library wrapped in
file IO.

**Bridge flow:** `bdec escalate` shells out to abc; the Python driver decides
aux vars, writes new blocks plus a shrunk residual back into `out/`, and
updates the manifest. `z3_check.py` translates blocks to SMT-LIB2, asserts
`F ≠ ∧Ci`, expects unsat.

## 6. Correctness and Error Handling

**Exactness is enforced, not hoped:**

- Debug builds: every transform step re-conjoins and pointer-compares against
  the pre-step BDD.
- Release builds: one full verification at the end; `result->exact` is set
  only after it passes.
- `bdec check`: independent re-verification from files in a fresh DdManager
  with a fresh variable order — catches manager-state bugs.
- Z3 cross-check: a third opinion from a different engine — catches DDDMP IO
  bugs.

**Failure policy:**

- Any CUDD operation returning NULL (memout) → abandon that split attempt,
  send the block to residual. Never crash, never emit an unverified
  constraint.
- Per-phase timeouts (`phase_timeout_ms`, via CUDD time-limit hooks); timeout
  → residual. The pipeline always terminates with an exact result; worst
  case is `{residual: F}` — zero decomposition, still correct.
- Bridge tools missing or failing → `escalate` reports and leaves `out/`
  untouched. Re-imported files are validated against the manifest (support
  check).

## 7. Testing

1. **Unit:** each peel rule on handcrafted 3–6 variable BDDs with known
   answers (forced constant, forced x≡y, determined variable with known
   Skolem function).
2. **Property/fuzz:** random BDD generators (8–20 vars); invariants: pipeline
   output always passes `bdec check`; pattern recognizer round-trips
   (template → BDD → recognize → same tag). Fuzz seeds checked in.
3. **Structured:** synthetic constraints mimicking real use (one-hot state ∧
   counter range ∧ handshake implication ∧ coupled junk); assert expected
   block count and max support bound.
4. **Golden end-to-end:** DDDMP in → SVA out, diffed against checked-in
   golden files.
5. Coverage target: 80%.

## 8. Out of Scope (v1)

- Full Bertacco–Damiani DSD (v1 uses quantification splitting).
- Craig interpolation bridge (stub; design slot reserved).
- Disjunctive (OR) decomposition output — conjunctive only.
- BDD construction from RTL; input is always an existing BDD.
