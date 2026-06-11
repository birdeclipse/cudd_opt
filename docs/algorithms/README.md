# `bdec` Algorithm Documentation

This directory documents every pass of the `bdec` decomposition pipeline:
given a constraint BDD `F`, produce an exact conjunction of small-support
relational sub-constraints

```
F  ≡  C₁ ∧ C₂ ∧ … ∧ Cₙ ∧ R
```

and render it as SystemVerilog `assume property (...)` lines. Each document
below covers one pass: code pointers, the underlying theory with proofs, a
worked example, complexity and cost guards, failure handling, and known
limitations. The design spec lives at
[`../superpowers/specs/2026-06-10-bdd-relational-decomposition-design.md`](../superpowers/specs/2026-06-10-bdd-relational-decomposition-design.md).

## Pipeline overview

```
        F  (input constraint BDD, F.dddmp)
        │
        ▼
┌──────────────────────────────┐
│ Phase 0 — peel fixpoint      │   01  forced constants      F ⇒ ℓ
│ cheap exact per-variable     │   02  forced equivalences   F ⇒ (x ≡ y) / (x ⊕ y)
│ peels, iterated to fixpoint  │   03  determined vars       x ≡ g(Y)  (Skolem)
└──────────────────────────────┘
        │  reduced F
        ▼
┌──────────────────────────────┐
│ Phase 1 — disjoint splits    │   04  interaction-graph components
│ exact AND-splits, disjoint   │       + order-boundary 2-way probe
│ supports, verified by        │
│ pointer compare              │
└──────────────────────────────┘
        │  blocks
        ▼
┌──────────────────────────────┐
│ Phase 2 — bi-decomposition   │   05  shared-variable factoring
│ overlapping-support factors  │       B ≡ (∃X_B.B) ∧ (∃X_A.B)
│ (re-runs phase-1 splits at   │
│ every recursion level)       │
└──────────────────────────────┘
   │                  │
   │ small-support    │ unsplittable block
   │ leaves C₁ … Cₙ   ▼
   │             residual R ────────────────►  side rail: Phase 3 escalate
   │                  │                        09  ABC LUT re-encoding of R
   ▼                  ▼                            over aux variables
┌──────────────────────────────┐                   (escalate.sva, offline,
│ Phase 4 — patterns + SVA     │                   needs abc)
│ 06  pattern recognition      │
│ 07  assumption emission      │
└──────────────────────────────┘
        │
        ▼
  assume property (...);  × n  (+ residual)

  side rail: SMT2 cross-check
  08  assert F ≢ ⋀Cᵢ ∧ R, hand to Z3, expect unsat
      (independent third opinion, needs z3)
```

## The passes

### [01 — Phase 0a: Forced-Constant Peeling](01-peel-constants.md)

The first and cheapest stage of the phase-0 peel fixpoint. It finds every
support variable whose value is implied by `F` — every literal `ℓ` with
`F ⇒ ℓ`, detected by `Cudd_bddLeq` — emits each as a standalone
single-variable constraint tagged `BDEC_PAT_CONST`, and replaces `F` by the
cofactor `F|ℓ`. Each peel removes one variable exactly, shrinks the BDD that
every later (more expensive) phase must process, and produces the most
readable possible SVA output: `assume property (x);` or
`assume property (!x);`.

### [02 — Phase 0b: Forced Equivalence / Antivalence Peeling](02-peel-equivalences.md)

The second phase-0 pass detects variable pairs whose relation is forced by
`F` — `F ⇒ (x ≡ y)` or `F ⇒ (x ⊕ y)` — emits the two-variable relation as a
peeled constraint (`BDEC_PAT_EQ` / `BDEC_PAT_NEQ`), and eliminates one
variable of the pair by substitution (`Cudd_bddCompose`). Minterm-count
signatures prune the O(n²) pair space so only signature-compatible pairs pay
for the real implication test. Each hit shrinks the support at zero
information loss, and the pass deliberately runs before Skolem extraction so
`x ≡ y` surfaces as a cheap EQ constraint rather than a degenerate Skolem
definition.

### [03 — Phase 0c: Determined-Variable Peeling (Skolem Extraction)](03-peel-skolem.md)

The third and most powerful peel rule finds variables that are functionally
determined by `F`: `x` such that `F|x=0 ∧ F|x=1 = 0`, so every satisfying
assignment of the remaining variables forces a unique value of `x`. The
variable is peeled off as a definitional constraint `x ≡ g(Y)` — a Skolem
function chosen inside the interval `[F|x=1, ¬F|x=0]` and minimized with
`Cudd_bddLICompaction` — and `F` is replaced by the projection `∃x.F`. The
transformation is exact (the conjunction of the emitted constraint and the
reduced `F` is pointer-identical to the original), so it never costs
precision, only time.

### [04 — Phase 1: Exact Disjoint Splitting](04-disjoint-split.md)

Phase 1 looks for the cheapest decomposition: an exact conjunctive split
`F ≡ P₁ ∧ … ∧ Pₖ` whose factors have pairwise-disjoint support, so the
pipeline can recurse on strictly smaller independent blocks before the
expensive shared-variable phase runs. Two strategies are tried in order: a
multi-way split along connected components of a sampled variable-interaction
graph, then a heuristic-free 2-way probe at every boundary of the current
BDD variable order. Both share the same exactness gate — a CUDD pointer
compare — so a successful split is verified, never assumed, and a failed
split costs nothing but time.

### [05 — Phase 2: Conjunctive Bi-Decomposition](05-bidecomposition.md)

The workhorse of the pipeline. `BdecBidecompose` recursively factors the
reduced BDD into a conjunction of constraints with small support; unlike
phase 1, its factors may overlap on a shared variable set `X_C`
(`B ≡ (∃X_B.B) ∧ (∃X_A.B)`), so it can break blocks that no variable
partition separates cleanly. Candidate partitions come from the interaction
graph; failed cuts grow `X_C` one variable at a time up to `max_shared`. The
phase-1 splits are re-invoked inside the recursion at every level, so cheap
exact splits are retried on every sub-block. Whatever cannot be split lands
in the residual, keeping the result exact by construction.

### [06 — Phase 4a: Relational Pattern Recognition](06-pattern-recognition.md)

After decomposition, each block gets a class tag (`BdecPattern`): forced
literal, equality, disequality, parity, one-hot, at-most-one, or literal
implication. The tag exists purely so the SVA emitter can print a named,
human-readable relation (`x == y`, `$onehot({a, b, c})`, `^{p, q, r}`)
instead of a raw sum-of-products, and so `manifest.json` / `blocks.txt` can
report what structure was found. Matching is a pointer compare against a
template BDD built over the block's support, so a wrong tag is impossible;
recognition never modifies any BDD — it is metadata-only and cannot affect
exactness. Unmatched blocks keep `BDEC_PAT_NONE` and fall back to the
path-cube sum-of-products printer.

### [07 — Phase 4b: SVA Assumption Emission](07-sva-emission.md)

The last stage turns a finished decomposition into a list of SystemVerilog
`assume property (...);` lines. Its sole job is rendering exactness: every
emitted expression must denote exactly the same Boolean function as its
constraint BDD (equivalence, not implication), so the printed assumption set
remains an exact replacement for `F` — no over-constraint that masks bugs,
no under-constraint that admits spurious counterexamples. Tagged constraints
get readable structured forms; everything else gets a sum-of-products
derived from BDD path cubes (a disjoint exact cover). When an exact
rendering would exceed the cube budget, the emitter refuses and returns an
error rather than approximate.

### [08 — Cross-Check: Node-Wise SMT2 Encoding](08-smt2-encoding.md)

`BdecSmt2EmitCheck` translates a decomposition result into a single SMT-LIB2
script asserting `F ≢ C₁ ∧ … ∧ Cₖ ∧ R` and ending in `(check-sat)`; a solver
answer of `unsat` certifies the decomposition exact. It is the third and
most independent leg of the exactness cascade: opinion 1 is the in-manager
conjoin-and-pointer-compare, opinion 2 is `bdec check` re-verifying from
DDDMP files in a fresh manager, opinion 3 is Z3 — a different engine
consuming a different (Tseitin-style node-definition) encoding, so a bug in
CUDD, in the pipeline, or in the encoding itself cannot silently agree with
itself. Driven end-to-end by `bridge/z3_check.py`.

### [09 — Phase 3: ABC Escalate Bridge](09-escalate-bridge.md)

The offline recovery path for the residual. `bridge/abc_cutenum.py` dumps
`R` to BLIF (`bdec dump-blif`), has ABC re-synthesize it as a network of
K-input LUTs (`strash; if -K 6`), proves the mapping equivalent to the dump
with ABC's `cec`, and re-emits the network as SystemVerilog — one `wire`
definition per LUT plus a single root assumption. The result is a
conjunction of small definitional constraints over an extended vocabulary
(original inputs plus one auxiliary variable per LUT), exact by
construction: existentially projecting the auxiliary variables out of the
emitted constraint set gives back exactly `R`.

## The unifying invariant: exactness

Every pass preserves one invariant, and it is checked, never assumed:

> At every point in the pipeline, the conjunction of all emitted constraints
> and the current residual is **equivalent** to the original input:
> `C₁ ∧ … ∧ Cₙ ∧ R ≡ F`. Equivalence — both directions — not implication.

The mechanism differs per pass but the discipline is uniform:

- **Phases 0–2** transform only through operations that are exact by theorem
  (cofactor + forced literal, substitution of a forced equivalence, Skolem
  definition + projection) or that are gated by a verified test: projections
  only ever over-approximate (`F ⇒ ∃X.F`), so a candidate split is accepted
  only when the re-conjoined factors are **pointer-equal** to the block in
  CUDD — and by ROBDD canonicity, pointer equality is semantic equality. A
  failed split goes to the residual; the worst case is zero decomposition
  (`R = F`), which is still exact.
- **Phase 4** never touches a BDD: recognition is metadata-only, and
  emission renders each conjunct as an expression equivalent to it, refusing
  (rather than approximating) when it cannot.
- **Phase 3** preserves exactness over an extended vocabulary: the LUT
  definitions are pure definitional extension, certified by ABC `cec`.
- **Three independent verifications** re-check the invariant after the fact:
  `Bdec_Verify` (pointer compare in the producing manager), `bdec check`
  (re-verification from disk artifacts in a fresh manager with a fresh
  variable order), and the Z3 cross-check of doc 08 (different engine,
  different encoding).

No pass loses information and no pass adds models. Every `assume property`
line `bdec` prints is implied by `F` (safe to assume), and the set as a
whole is complete (assumes nothing beyond `F`).
