# Phase 0b: Forced Equivalence / Antivalence Peeling

**Source:** `src/bdec_peel.c` — `BdecPeelEquivalences` (lines 78–112), `PeelTryPair` (lines 39–76)
**Contract:** `src/bdec_peel.h:9–11`
**Test:** `tests/t_peel_eq.c`
**Design spec:** `docs/superpowers/specs/2026-06-10-bdd-relational-decomposition-design.md` §4, Phase 0 item 2

## 1. Purpose

`BdecPeelEquivalences` is the second of the three phase-0 peeling passes
(constants → **equivalences** → determined variables) composed by
`BdecPeelFixpoint` (`src/bdec_peel.c:228–245`) and run by `Bdec_Decompose`
before any structural decomposition (`src/bdec_decompose.c:19`). It detects
support-variable pairs whose relation is *forced* by the constraint BDD —
F ⇒ (x ≡ y) or F ⇒ (x ⊕ y) — emits that two-variable relation as a peeled
constraint (`BDEC_PAT_EQ` / `BDEC_PAT_NEQ`), and eliminates one variable of
the pair from F by substitution. Each hit shrinks the support by at least one
variable at zero information loss — `Cudd_bddCompose` removes y, and the
substitution can incidentally drop other variables too (e.g.
F = (x ≡ y) ∧ ((x ⊕ y) ∨ z) forces x ≡ y, and F[y:=x] = z, shrinking the
support from 3 to 1) — which is the cheapest possible win for the
downstream phases: smaller support means smaller interaction graphs, smaller
quantifications, and fewer ways for bi-decomposition to fail. It runs before
the determined-variable (Skolem) pass deliberately, so that x ≡ y pairs
surface as cheap, readable EQ constraints instead of degenerate Skolem
definitions x ≡ g with g = y (comment at `src/bdec_peel.c:229–231`).

## 2. Theory

Notation. Fix the manager size n_v = `Cudd_ReadSize(dd)`. For a BDD G let
|G| denote its minterm count over all n_v variables
(`Cudd_CountMinterm(dd, G, n_v)`). x, y range over support variables of F.
F ⇒ G means the implication holds for every assignment, equivalently
F ⊆ G as sets of minterms; CUDD decides it exactly with `Cudd_bddLeq(dd, F, G)`.

The pass detects two relation kinds:

- **Equivalence:** F ⇒ (x ≡ y), i.e. F ∧ (x ⊕ y) = 0.
- **Antivalence:** F ⇒ (x ⊕ y), i.e. F ∧ (x ≡ y) = 0.

(The spec phrases the test as the conjunction-with-complement form; the
implementation uses the equivalent `Cudd_bddLeq` containment, which recurses
with early exit and never constructs the conjunction BDD.)

### 2.1 Exactness of the peel

**Theorem (substitution identity).** If F ⇒ (x ≡ y), then
F = (x ≡ y) ∧ F[y:=x]. Dually, if F ⇒ (x ⊕ y), then
F = (x ⊕ y) ∧ F[y:=¬x].

*Proof (equivalence case; the antivalence case is identical with ¬x).*
(⊆) Let assignment a ⊨ F. Since F ⇒ (x ≡ y), a(x) = a(y). Hence
a ⊨ (x ≡ y), and F[y:=x](a) = F(a[y ↦ a(x)]) = F(a) = 1 because
a[y ↦ a(x)] = a.
(⊇) Let a ⊨ (x ≡ y) ∧ F[y:=x]. The first conjunct gives a(y) = a(x), so
again a[y ↦ a(x)] = a, and 1 = F[y:=x](a) = F(a). ∎

**Corollary (progress).** y ∉ supp(F[y:=x]) — substitution removes y — so
every successful peel strictly decreases |supp(F)|, and the pass terminates
after at most |supp(F)| − 1 peels.

Soundness of detection is inherited from CUDD: a peel is committed only
after `Cudd_bddLeq` confirms the implication exactly
(`src/bdec_peel.c:50,58`). The signature filter described next can never
cause an unsound peel; it only decides which pairs *receive* the exact test.

### 2.2 The minterm-count signature filter

Testing all pairs is O(n²) containment tests. The pass first computes one
signature per support variable (`src/bdec_peel.c:87–99`):

    σᵢ = |F ∧ xᵢ|        and        T = |F|

**Lemma 1 (equivalence forces equal signatures).** F ⇒ (x ≡ y) implies
|F ∧ x| = |F ∧ y|.

*Proof.* Split F's minterms by the four (x, y) quadrants:
|F| = |F∧x∧y| + |F∧x∧¬y| + |F∧¬x∧y| + |F∧¬x∧¬y|.
F ⇒ (x ≡ y) means F ∧ (x ⊕ y) = 0, i.e. |F∧x∧¬y| = |F∧¬x∧y| = 0. Then
|F∧x| = |F∧x∧y| + |F∧x∧¬y| = |F∧x∧y| and likewise |F∧y| = |F∧x∧y|. ∎

**Lemma 2 (antivalence forces complementary signatures).** F ⇒ (x ⊕ y)
implies |F ∧ x| + |F ∧ y| = |F|.

*Proof.* F ∧ (x ≡ y) = 0 gives |F∧x∧y| = |F∧¬x∧¬y| = 0. Then
|F∧x| + |F∧y| = |F∧x∧¬y| + |F∧¬x∧y| = |F|, since the two remaining
quadrants are exactly the whole of F. ∎

**The converses are false** — the filter is necessary, not sufficient:

- F = x ∨ y over {x, y}: σₓ = σ_y = 2, but F ∧ x ∧ ¬y ≠ 0, so F ⇏ (x ≡ y).
- F = (x ≡ y) itself: σₓ + σ_y = 1 + 1 = 2 = |F|, passing the *antivalence*
  filter even though F forces equivalence, not antivalence. (It passes both
  filters; the exact tests disambiguate.)

**Why filter errors are asymmetric in cost:**

- *False positive* (filter passes, relation does not hold): the pair merely
  pays one `Cudd_bddLeq` call, which returns false. Correctness untouched.
- *False negative* (relation holds, filter fails): by Lemmas 1–2 this is
  **impossible in exact arithmetic** — the filter is a proven necessary
  condition. It can only occur through floating-point rounding (§2.3), and
  then the cost is a *missed peel*: the pair is never exact-tested, the
  relation stays folded inside F, and F flows un-shrunk to later phases or
  the residual. The global contract F = C₁ ∧ … ∧ Cₖ ∧ R remains exact
  because nothing was emitted.

### 2.3 Double-precision caveat past 2⁵³

`Cudd_CountMinterm` returns counts as IEEE-754 doubles, computed by the
recursion count(f) = ½·(count(f_then) + count(f_else)) scaled to n_v
variables. All values are dyadic rationals, and the in-code comment
(`src/bdec_peel.c:89`) — "Counts are dyadic, exact in double" — holds
exactly while every count fits in the 53-bit mantissa. Counting over n_v
(all manager variables) rather than the support size only multiplies counts
by a power of two, which touches the exponent, not the mantissa; the real
precision boundary is the number of *significant bits* of the
support-projected count. Once true counts exceed 2⁵³, rounding inside
CUDD's per-node accumulation can make:

- two unequal counts collapse to the same double → spurious filter pass
  (harmless, caught by `Cudd_bddLeq`), or
- two equal-in-ℤ counts, computed over structurally different BDDs
  (F ∧ xᵢ vs F ∧ x_j), round differently → spurious filter failure
  (missed peel — completeness loss only, never unsoundness).

The comparisons `sig[i] == sig[j]` and `sig[i] + sig[j] == total`
(`src/bdec_peel.c:103–104`) are exact `==` on doubles, by design — no
epsilon, because below 2⁵³ the arithmetic is exact and above it an epsilon
would only trade missed peels for extra (harmless) exact tests.

## 3. Algorithm

```
BdecPeelEquivalences(dd, F, r):                       # bdec_peel.c:78
    nv ← Cudd_ReadSize(dd)                            # :80
    repeat:                                           # :81  (restart loop)
        sup ← Cudd_SupportIndices(dd, F)              # :84  ascending index
        if |sup| < 2: stop                            # :86
        T ← CountMinterm(F, nv)                       # :92
        for i in sup: σᵢ ← CountMinterm(F ∧ xᵢ, nv)   # :93–99
        for i < j over sup:                           # :100–101
            hit ← PeelTryPair(F, r, sup[i], sup[j],
                              try_eq  = (σᵢ == σⱼ),
                              try_neq = (σᵢ + σⱼ == T))
            if hit: count++; restart outer loop       # :106 (first hit wins)
    return count                                      # :111

PeelTryPair(F, r, xᵢ, yⱼ, try_eq, try_neq):           # bdec_peel.c:39
    if try_eq  and Cudd_bddLeq(F, x ≡ y):  rel ← x≡y, sub ← x,  pat ← EQ   # :46–53
    elif try_neq and Cudd_bddLeq(F, x ⊕ y): rel ← x⊕y, sub ← ¬x, pat ← NEQ # :54–61
    else: return 0                                    # :62
    F' ← Cudd_bddCompose(F, sub, yⱼ)                  # :63  y := x  /  y := ¬x
    append rel to r, tag pattern                      # :66–71
    *F ← F'; return 1                                 # :72–75
```

Step by step:

1. **Support scan** (`src/bdec_peel.c:84–86`). `Cudd_SupportIndices`
   returns the support sorted by ascending variable index (it qsorts —
   `third_party/cudd/cudd/cuddUtil.c:854`). Fewer than two support
   variables → nothing to pair, return.

2. **Signatures** (`:87–99`). One `Cudd_bddAnd(F, xᵢ)` plus one
   `Cudd_CountMinterm` per support variable, each conjunction ref'd and
   immediately deref'd; plus the total T once per round. All counts use
   n_v, so they share a consistent 2^(n_v−k) scaling and Lemmas 1–2 apply
   verbatim.

3. **Gated pair loop** (`:100–108`). Pairs (i, j), i < j, in support-array
   order. The two filter booleans are passed into `PeelTryPair` as
   `try_eq` / `try_neq`; a pair failing both filters costs only the two
   double comparisons. Both loops carry `&& !changed`: the **first**
   successful peel aborts the scan, because F has changed and both the
   support array and every signature are stale.

4. **Exact test and peel** (`PeelTryPair`, `:39–76`). Equivalence is tried
   first: build the 3-node relation BDD `Cudd_bddXnor(x, y)` and test
   `Cudd_bddLeq(F, xnor)`. On miss (and `try_neq`), same with
   `Cudd_bddXor`. On hit, eliminate y — always `sup[j]`, the
   higher-indexed variable — via `Cudd_bddCompose(dd, F, sub, yⱼ)` with
   sub = x (equivalence) or sub = ¬x (antivalence). The relation BDD is
   appended to the result (`Bdec_ResultAdd` takes its own reference,
   `src/bdec_result.c:28–43`) and tagged `BDEC_PAT_EQ` / `BDEC_PAT_NEQ`
   (`src/bdec.h:14–15`); the old F is deref'd and replaced.

5. **Fixpoint restart** (`:81`). After each peel the outer `while (changed)`
   loop recomputes support and signatures from scratch on the reduced F.
   The pass exits when a full filtered scan finds no peelable pair. Note
   this is a *local* fixpoint; `BdecPeelFixpoint` additionally re-runs the
   constant and determined passes around it, because a substitution can
   expose a newly forced literal (e.g. peeling y:=¬x out of a constraint
   that then collapses).

At most one of the two relations can hold for a satisfiable F (both
together force F = 0, and the zero BDD has empty support, so it exits at
step 1); the EQ-before-NEQ order only matters when *both filters* pass, as
in the F = (x ≡ y) example of §2.2.

## 4. Worked example

From `tests/t_peel_eq.c`: manager with four variables a = x₀, b = x₁,
c = x₂, e = x₃, and

    F = (a ≡ b) ∧ (c ⊕ e) ∧ (a ∨ c)

F has 3 minterms over 4 variables: (a,b,c,e) ∈ {0010, 1101, 1110}.

**Round 1.** sup = [0, 1, 2, 3], T = 3, signatures:

| var | σ = \|F ∧ var\| |
|-----|-----------------|
| a   | 2 |
| b   | 2 |
| c   | 2 |
| e   | 1 |

First pair (a, b): σ_a = σ_b = 2 → `try_eq`; σ_a + σ_b = 4 ≠ 3 → no
`try_neq`. Exact test: F ⇒ (a ≡ b) holds (it is a conjunct). **Peel
EQ(a,b)**, substitute b := a. F₁ = (c ⊕ e) ∧ (a ∨ c). Restart.

**Round 2.** sup = [0, 2, 3] (b is gone; it is now a free variable, so all
counts pick up a factor of 2). T = 6, σ_a = 4, σ_c = 4, σ_e = 2.

- (a, c): filter passes for EQ (4 = 4). Exact test *fails* — minterm
  a=0, c=1, e=0 is in F₁. A false positive, caught at the cost of one
  `Cudd_bddLeq`.
- (a, e): EQ filter fails (4 ≠ 2); NEQ filter passes (4 + 2 = 6 = T).
  Exact test *fails* — minterm a=1, c=0, e=1 has a ⊕ e = 0. Second false
  positive, also caught.
- (c, e): NEQ filter passes (4 + 2 = 6). Exact test: F₁ ⇒ (c ⊕ e) holds.
  **Peel NEQ(c,e)**, substitute e := ¬c; (c ⊕ e)[e:=¬c] = 1, so
  F₂ = a ∨ c. Restart.

**Round 3.** sup = [0, 2], T = 12, σ_a = σ_c = 8. Pair (a, c) passes the
EQ filter (8 = 8) but a=1, c=0 ∈ F₂ kills the exact test; the NEQ filter
fails (16 ≠ 12). No peel → fixpoint. Return value 2.

The test then asserts exactly this: `k == 2`, one `BDEC_PAT_EQ` and one
`BDEC_PAT_NEQ` constraint, indices 1 (b) and 3 (e) absent from the reduced
support (`tests/t_peel_eq.c:28–32`), and exactness by parking the reduced
F as the residual and pointer-comparing the re-conjoined result against the
original: (a ≡ b) ∧ (c ⊕ e) ∧ (a ∨ c) == F (`tests/t_peel_eq.c:33–35`,
via `Bdec_Verify`, `src/bdec_result.c:74–80`).

## 5. Complexity & cost guards

Let n = |supp(F)| and |F| the node count.

- **Per round:** support extraction O(|F|); signatures cost n conjunctions
  F ∧ xᵢ plus n + 1 minterm counts, each O(|F|) (single-variable AND,
  memoized DAG traversal) → **O(n·|F|)** per round.
- **Pair scan:** up to n(n−1)/2 filter checks at O(1) each; every filter a
  pair passes pays one `Cudd_bddLeq(F, rel)` with |rel| ≤ 3 nodes, i.e.
  O(|F|) memoized — a pair that passes *both* filters while neither
  relation holds (any pair with σᵢ = σⱼ = T/2 and no forced relation,
  e.g. inside a parity relation) pays two: the EQ test runs and fails,
  then the NEQ test runs and fails (`src/bdec_peel.c:46–61`). Constant
  factor only.
- **Whole pass:** each peel removes one variable, so ≤ n − 1 restarts.
  Worst case — adversarially symmetric F where all signatures collide and
  every pair passes the filter — is **O(n³·|F|)**. In practice each peel
  shrinks both n and usually |F|, and the filter reduces the scan to
  O(n·|F|) signature work plus a handful of exact tests.
- **Memory:** O(n) doubles for `sig`, O(n) ints for `sup`, transient nodes
  for each F ∧ xᵢ (freed immediately, `src/bdec_peel.c:98`).

Cost guards actually present in the code — note that this pass has **no
internal caps** (no pair budget, no per-phase timeout, no support-size
cutoff):

1. **Signature pruning** (`:87–104`) — the main guard; replaces n²/2 exact
   containment tests with n minterm counts plus exact tests only for
   filter-passing pairs.
2. **Restart-on-first-hit** (`&& !changed`, `:100–101`) — never spends
   exact tests against stale signatures after F has changed.
3. **n < 2 early-out** (`:86`).
4. **Manager-level time limit** — the only timeout. `Bdec_Decompose` arms
   `Cudd_SetTimeLimit(dd, opt->timeout_ms)` for the whole pipeline
   (`src/bdec_decompose.c:12–13`; default 0 = off,
   `src/bdec_result.c:9`). On expiry CUDD operations return NULL, which
   this pass converts into its −1 failure path. The design spec's
   per-phase `phase_timeout_ms` was collapsed into this single
   whole-pipeline `timeout_ms` in the implementation.

The signature values themselves are recomputed from scratch every round;
the spec's "cached" qualifier (design doc §4, Phase 0 item 2) did not
survive into the implementation — see §7.

## 6. Failure handling & fallbacks

**The −1 contract** (`src/bdec_peel.h:9–11`): every peel function returns
the number of constraints peeled, or −1 on CUDD failure, *with `*F`
unchanged for the failing step*. Concretely:

- `PeelTryPair` returns −1 when `Cudd_bddXnor` / `Cudd_bddXor`
  (`src/bdec_peel.c:48,56`), `Cudd_bddCompose` (`:64`), or
  `Bdec_ResultAdd` (`:66`, realloc OOM) fails. On every path the partially
  built relation/substitution BDDs are deref'd and `*F` is not touched.
- `BdecPeelEquivalences` returns −1 when `Cudd_SupportIndices` fails
  (`:85`), the signature `malloc` fails (`:91`), a signature conjunction
  returns NULL (`:95`), or `PeelTryPair` reports −1 (`:105`). `sup` and
  `sig` are freed on every exit path.

The NULL-signaling CUDD operations used here — `Cudd_bddAnd`,
`Cudd_bddXnor`, `Cudd_bddXor`, `Cudd_bddCompose` return NULL, and
`Cudd_SupportIndices` returns a negative count, on both memory-out and
time-limit expiry — funnel memout and timeout through the same −1 path.
`Cudd_CountMinterm` is the exception: it returns
`(double)CUDD_OUT_OF_MEM` (−1.0) rather than NULL on failure, and the
code never checks its return value (`src/bdec_peel.c:92,97`), so a
memout there does *not* reach the −1 path — the pass silently continues
with a corrupted total/signature. Soundness is still preserved (the
exact `Cudd_bddLeq` tests gate every peel; a bogus signature only causes
wasted or missed exact tests). No partial or unverified
constraint is ever left in an inconsistent result: a constraint is appended
only *after* its exact `Cudd_bddLeq` proof and *together with* the matching
substitution of F.

**Invariant on the failure path.** Even after a −1, the state is exact:
each *successful* peel preserved (∧ peeled) ∧ *F == F_original (§2.1
theorem), and the failing step changed nothing. The caller nevertheless
applies a blunter fallback: `Bdec_Decompose` treats any −1 from
`BdecPeelFixpoint` as unrecoverable, drops **all** accumulated constraints,
and sets the residual to the original F (`src/bdec_decompose.c:25–36`).
The in-code comment is explicit that the partial state was provably still
exact, but the full reset is trivially provable and the failure path is
cold — simplicity wins. The final `Bdec_Verify(r, F)` then passes by
construction (residual == F pointer-compare), so even total failure yields
`exact = 1` with zero decomposition — the worst case promised by the
design spec (§6): "{residual: F} — zero decomposition, still correct."

On the success path, this pass contributes nothing to the residual: the
reduced F is handed onward (to phase 0c and then bi-decomposition), and
only what *those* phases cannot factor lands in `r->residual`.

## 7. Limitations & design notes

- **Pairwise only.** Forced k-ary parity relations (x ⊕ y ⊕ z ≡ const for
  k ≥ 3) are invisible to this pass: the pairwise projections of such a
  relation are not forced, so the exact tests reject every pair. The
  filters do *not* screen these pairs out — parity balances the minterm
  counts perfectly (σₓ = σ_y = σ_z = T/2, e.g. 2, 2, 2 with T = 4 for
  F = x ⊕ y ⊕ z), so every pair inside the relation passes *both* the EQ
  filter (σᵢ == σⱼ) and the NEQ filter (σᵢ + σⱼ == T) at
  `src/bdec_peel.c:103–104` and pays both `Cudd_bddLeq` calls before
  being rejected. Parity is exactly the filter-degeneration worst case
  described two bullets below: on parity-heavy F the pass pays the full
  O(n²) exact-test scan. The `BDEC_PAT_PARITY` tag exists
  (`src/bdec.h:17`) but is assigned only by phase-4 recognition on
  already-small leaf blocks, never peeled here.
- **Fixed elimination direction.** The eliminated variable is always
  `sup[j]`, the higher CUDD index of the pair (ascending order guaranteed
  by `Cudd_SupportIndices`). There is no heuristic for which substitution
  direction keeps the BDD smaller, and `Cudd_bddCompose` can transiently
  grow F. For variable orders where the natural "defined" variable sits at
  a lower index, the pass keeps the wrong one — harmless for exactness,
  occasionally suboptimal for BDD size.
- **Full restart per hit.** Each successful peel re-derives support and
  all n signatures (O(n·|F|)). Incremental signature maintenance (only
  variables whose counts can have changed) was not implemented; the spec's
  mention of cached signatures is aspirational. For the intended scale
  (100–1k support variables) the recomputation is dominated by the BDD
  operations it gates, but it is the first thing to fix if profiling ever
  flags this pass.
- **Filter degeneration on symmetric functions.** Totally symmetric or
  count-balanced F gives all-equal signatures; every pair passes the EQ
  filter and the pass degrades to the unfiltered O(n²) exact-test scan it
  was meant to avoid. The exact tests still reject quickly (`Cudd_bddLeq`
  fails fast on the first witness path), but cache pressure is real.
- **Rounding past 2⁵³** (§2.3) silently converts completeness into
  best-effort: missed peels, never wrong peels. There is no warning or
  fallback to exact arithmetic (e.g. `Cudd_ApaCountMinterm`) when counts
  leave the exact-double regime.
- **EQ-before-NEQ ordering** is a tiebreak only; both relations
  simultaneously would force F = 0, which never reaches the pair loop
  (empty support, `:86`).
- **Interplay with the other phase-0 passes.** A substitution can expose
  new forced constants or change which variables are functionally
  determined; this is handled not here but by the outer
  `BdecPeelFixpoint` loop re-running all three passes until none makes
  progress (`src/bdec_peel.c:228–245`). Running equivalences *before* the
  determined pass is a quality choice, not a correctness one: a forced
  x ≡ y would otherwise be found by phase 0c as a Skolem definition
  x ≡ g with g = y, costing a `Cudd_bddLICompaction` for a relation this
  pass finds with one 3-node containment test.
- **Spec-vs-implementation drift.** The design doc describes the exact
  test as `F ∧ (x ⊕ y) == 0`; the code uses the equivalent
  `Cudd_bddLeq(F, x ≡ y)`, which avoids materializing the conjunction.
  The doc's per-phase timeout and cached signatures do not exist; the only
  budget is the whole-pipeline `timeout_ms`.
