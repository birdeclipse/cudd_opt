# Phase 2: Conjunctive Bi-Decomposition with Shared Variables

Source: `src/bdec_bidec.c`, `src/bdec_bidec.h`. Heuristic support:
`src/bdec_partition.c` (interaction graph), `src/bdec_dsd.c` (exact splits,
quantification cubes). Tests: `tests/t_bidec.c`. Design context:
`docs/superpowers/specs/2026-06-10-bdd-relational-decomposition-design.md` §4.

## Purpose

Phase 2 is the workhorse of the `bdec` pipeline: after phase 0 has peeled
forced constants, equivalences and Skolem-determined variables
(`BdecPeelFixpoint`), `Bdec_Decompose` (src/bdec_decompose.c:21) hands the
reduced BDD `B` to `BdecBidecompose`, which recursively factors it into a
conjunction of constraints with small support. Unlike the disjoint split of
phase 1, bi-decomposition produces factors whose supports **overlap** on a
shared variable set X_C, so it can break blocks that no variable partition
separates cleanly. Note an implementation detail that differs from a strict
pipeline reading of the spec: the phase-1 splits (`BdecDisjointSplit`,
`BdecOrderBoundarySplit`) are invoked *inside* the phase-2 recursion at every
level (bdec_bidec.c:49, :61), so cheap exact splits are retried on every
sub-block. Whatever cannot be split lands in `r->residual`, keeping the
result exact by construction.

## Theory

Notation: `B` is the block being decomposed, `supp(B)` its support. A
candidate partition splits `supp(B)` into three disjoint sets
`X_A ∪ X_C ∪ X_B`, with X_C the *shared* variables. Define the projections

```
FA = ∃X_B.B        FB = ∃X_A.B
```

so that supp(FA) ⊆ X_A ∪ X_C and supp(FB) ⊆ X_B ∪ X_C. The goal is
`B ≡ FA ∧ FB`. All claims below are for ROBDDs in one CUDD manager under one
variable order, where canonicity makes `f ≡ g ⇔ pointer(f) == pointer(g)` —
the exactness test is a single pointer compare (bdec_bidec.c:122).

**Claim 1 (soundness — projections only over-approximate).**
`B ⇒ FA ∧ FB` for every partition.
*Proof.* Let m ⊨ B. Then m itself witnesses the existential in `∃X_B.B`, so
m ⊨ FA; symmetrically m ⊨ FB. Hence B ⇒ FA and B ⇒ FB, so B ⇒ FA ∧ FB. ∎
Consequence: a failed test `FA ∧ FB ≠ B` always means *extra* models, never
lost ones. Rejecting a cut and retrying a larger X_C is therefore always
safe; no intermediate attempt can corrupt exactness.

**Claim 2 (exactness when the test passes).**
If the pointer compare succeeds, then B ≡ FA ∧ FB with
supp(FA) ⊆ X_A ∪ X_C and supp(FB) ⊆ X_B ∪ X_C.
*Proof.* Pointer equality of ROBDD nodes implies functional equivalence by
canonicity. For the supports: `∃X_B.B` does not depend on any x ∈ X_B (it is
quantified out) and on no variable outside supp(B), so
supp(FA) ⊆ supp(B) ∖ X_B = X_A ∪ X_C; symmetrically for FB. ∎

**Claim 3 (the projection pair is the strongest, hence complete for a fixed
partition).** If *any* G, H exist with supp(G) ⊆ X_A ∪ X_C,
supp(H) ⊆ X_B ∪ X_C and G ∧ H ≡ B, then already FA ∧ FB ≡ B.
*Proof.* From B ≡ G ∧ H we get B ⇒ G. Since G does not depend on X_B,
`∃X_B.B ⇒ ∃X_B.G ≡ G`, i.e. FA ⇒ G; symmetrically FB ⇒ H. So
FA ∧ FB ⇒ G ∧ H ≡ B, and with Claim 1 (B ⇒ FA ∧ FB) equality follows. ∎
Consequence: when the test at bdec_bidec.c:122 rejects, **no** pair of
factors over those supports exists — the algorithm loses nothing by testing
only projections. The only remedy is to change the partition, i.e. grow X_C.

**Claim 4 (rectangle characterization — what growing X_C buys).**
For an assignment α to X_C let S_α = {(a, b) : (a, α, b) ⊨ B} ⊆
2^X_A × 2^X_B. Then FA ∧ FB ≡ B iff every S_α is a Cartesian product
A_α × B_α ("rectangle").
*Proof.* (FA ∧ FB) evaluated at (a, α, b) is
`[∃b′. (a,α,b′) ⊨ B] ∧ [∃a′. (a′,α,b) ⊨ B]` — membership of a in the
row-projection and of b in the column-projection of S_α. This agrees with B
at every (a, α, b) iff S_α equals the product of its two projections. ∎
Moving a variable from X_A ∪ X_B into X_C splits each cofactor S_α into two
finer cofactors. A satisfying set that is a *union* of rectangles (typical
of disjunctions, see test case 5) is not itself a rectangle, but its
cofactors may be — so growing X_C strictly increases the chance that the
test passes, at the price of larger leaf supports and more iterations.
Functions with no rectangular cofactor structure at all (XOR/parity, test
case 2) never pass and are pushed to the residual by design.

**Claim 5 (termination).** Every recursive call strictly shrinks support.
*Proof.* In the exact branch, k ≥ 2 components over the active vars
(bdec_bidec.c:86-87) means X_A (component 0) and X_B (the rest) are both
nonempty; by Claim 2, supp(FA) ⊆ supp(B) ∖ X_B ⊊ supp(B) and
supp(FB) ⊊ supp(B). In the disjoint-split branch each part is a projection
onto one of k ≥ 2 components, and in the order-boundary branch each side
keeps a proper nonempty prefix/suffix of the support. So |supp| is a
strictly decreasing positive measure along every recursion path, bounded
above by |supp(F)|; the recursion terminates without any depth limit. ∎
The depth-64 cap (`BDEC_MAX_DEPTH`, bdec_bidec.c:6, checked at :42) is
therefore **not** needed for termination — it is a cost/quality backstop
that sends pathologically unbalanced chains (support shrinking by one
variable per level on a 1000-var block) to the residual instead of doing
~1000 levels of graph builds and quantifications. The comment at
bdec_bidec.c:40-41 says exactly this.

**Result invariant.** On every return 0 from `BdecBidecompose(dd, B, r, o,
depth)`: (∧ of leaves added during the call) ∧ (residual factor ANDed in
during the call) ≡ B. *Proof* by induction over the recursion: B ≡ 1 adds
nothing (line 37); the leaf case adds B itself (line 39); every residual
path ANDs B itself into `r->residual` via `push_residual` (lines 42, 45, 50,
62, 76, 145); the split branches recurse on parts whose conjunction is
pointer-verified equal to B (Claim 2 here; `acc == F` at bdec_dsd.c:145 and
`conj == B` at bdec_dsd.c:89 for the phase-1 splits), and the induction
hypothesis covers each part. Since the residual accumulates by AND
(bdec_bidec.c:10-18), contributions from sibling blocks compose
multiplicatively, so the pipeline-level invariant `(∧ all leaves) ∧ residual
≡ F` holds whenever every call returned 0. ∎ Return −1 is precisely the
case where this invariant may be broken — see the failure section.

## Algorithm

Entry point: `BdecBidecompose` (src/bdec_bidec.c:35-146), called from
`Bdec_Decompose` with `depth = 0` (src/bdec_decompose.c:21).

1. **Terminal cases** (bdec_bidec.c:37-42). `B == 1` → done. Support size
   ≤ `o->max_support` → emit B as a leaf via `Bdec_ResultAdd(r, B, 2)`; the
   `2` is the source-phase tag (`BdecConstraint.phase`, src/bdec.h:35).
   `depth > 64` → `push_residual(dd, B, r)`. Note the order: a small block
   becomes a leaf even past the depth cap.

2. **Interaction graph** (bdec_bidec.c:44, `BdecGraphBuild`,
   src/bdec_partition.c:4-43). Enumerates up to `o->max_cubes` satisfying
   cubes of B with `Cudd_FirstCube`/`Cudd_NextCube`; every pair of variables
   that are both non-dash in a cube gets +1.0 on a dense |supp|×|supp|
   symmetric weight matrix. Build failure (memout) → residual.

3. **Free exact splits, retried at every level.**
   *Phase 1* `BdecDisjointSplit` (bdec_bidec.c:49, src/bdec_partition.c via
   src/bdec_dsd.c:114-163): connected components of the graph; project B
   onto each component, accept only if the re-conjoined projections are
   pointer-equal to B. *Phase 1b* `BdecOrderBoundarySplit`
   (bdec_bidec.c:61, src/bdec_dsd.c:27-112): for each boundary in the
   current BDD variable order, test `(∃bottom.B) ∧ (∃top.B) == B`; first hit
   wins. This exists because the cube graph is near-complete for functions
   whose every BDD path assigns all variables (e.g. a conjunction of two
   one-hots, test case 4) — the component heuristic is blind there, but an
   order-aligned block boundary is still found exactly. Either split with
   k ≥ 2 parts recurses via `recurse_parts` (bdec_bidec.c:23-33).

4. **Shared-set growth loop** (bdec_bidec.c:78-141):

```
active ← supp(B);  X_C ← ∅
while |X_C| < o.max_shared:
    v ← BdecGraphPickCutVar(g, active)        # highest weighted degree
    if v = ⊥: break
    active ← active ∖ {v};  X_C ← X_C ∪ {v}   # v joins the shared set
    k ← BdecGraphComponents(g, active)
    if k < 2: continue                        # not disconnected yet (budget spent)
    X_A ← component 0;  X_B ← active ∖ X_A    # k > 2 lumps the rest into X_B
    FA ← ∃X_B.B;  FB ← ∃X_A.B                 # Cudd_bddExistAbstract
    if FA ∧ FB == B:                          # pointer compare (Claims 2-3)
        recurse(FA, depth+1); recurse(FB, depth+1); return 0
    # else: inexact for this partition — keep growing X_C (Claim 4)
return push_residual(B, r)                    # stubborn block
```

   `BdecGraphPickCutVar` (src/bdec_partition.c:75-85) returns the active
   variable with maximum weighted degree — the greedy proxy for "most
   coupling", whose removal is most likely to disconnect the graph and
   which, once shared, removes the most rectangle-violating interaction.
   The `keep[]` masks at bdec_bidec.c:92-97 build the quantification cubes
   with `BdecVarsCube` (src/bdec_dsd.c:4-16): `cubeB` abstracts X_B (keeps
   X_A ∪ X_C, producing FA), `cubeA` abstracts X_A (producing FB). Shared
   vars are kept in **both** factors — that is the entire point of phase 2.

5. **Exit states.** `done` after an exact split → 0; loop exhausted
   (`nshared == max_shared`, no active var left, or a CUDD NULL broke out)
   → the whole block is ANDed into the residual (bdec_bidec.c:145), exact
   by the invariant.

## Worked example

Test case 3 (tests/t_bidec.c:42-55), with `max_support = 2`,
`max_shared = 1`. Let `M = ite(a, s, c) = (a ∧ s) ∨ (¬a ∧ c)` over variables
a=0, s=1, c=2.

1. |supp(M)| = 3 > 2, depth 0 — no terminal case.
2. **Graph.** The BDD for M (order a < s < c) has two paths to ONE:
   `(a=1, s=1, c=–)` and `(a=0, s=–, c=1)`. The sampled cubes therefore
   produce exactly two edges: a–s (weight 1) and a–c (weight 1); s and c
   never co-occur.
3. **Phase 1** finds one connected component {a, s, c} (linked through a) —
   no disjoint split. **Phase 1b** tests boundary a | s,c:
   `(∃{s,c}.M) ∧ (∃a.M) = 1 ∧ (s ∨ c) ≠ M`; and boundary a,s | c:
   `(¬a ∨ s) ∧ 1 ≠ M`. No order-boundary split.
4. **Growth loop.** Weighted degrees: a = 2, s = 1, c = 1 →
   `PickCutVar` selects **a**. Deactivate a (X_C = {a}, nshared = 1).
   Components over {s, c}: no edge → k = 2, X_A = {s}, X_B = {c}.
   Projections:

   ```
   FA = ∃c.M = ite(a, s, 1) = ¬a ∨ s
   FB = ∃s.M = ite(a, 1, c) =  a ∨ c
   ```

   Check `FA ∧ FB`: cofactor a=1 gives s ∧ 1 = s = M|a=1; cofactor a=0
   gives 1 ∧ c = c = M|a=0. So `(¬a ∨ s) ∧ (a ∨ c) ≡ M` — CUDD builds this
   conjunction and the pointer compare succeeds.
5. **Recursion.** FA and FB each have support 2 ≤ max_support → both become
   leaves tagged phase 2. The test asserts exactly this shape:
   `r3->n == 2 && r3->residual == NULL` and `Bdec_Verify(r3, M) == 1`.

Contrast with two rejection modes from the same test file:

- **Case 1** (t_bidec.c:6-28): F = (a∨s) ∧ (s∨c) ∧ (a∨c) (2-of-3 majority),
  `max_shared = 2`. All three variables interact pairwise, so after cutting
  the top-degree variable the remaining two stay connected (k = 1 →
  `continue`), and after the second cut only one variable is active. The
  budget is exhausted **without the projection test ever running**; F lands
  in the residual — still exact, `Bdec_Verify == 1`.
- **Case 5** (t_bidec.c:85-103): F5 = (a∧s) ∨ (c⊕e) with `max_cubes = 1`.
  The single sampled cube leaves at least one variable dashed, so cuts *do*
  disconnect the graph (k ≥ 2) and projections are computed — but
  projections of a disjunction over-approximate (e.g. ∃{c,e}.F5 = 1, since
  c ⊕ e is satisfiable for any a,s), so the first two cuts (a, then c) are
  **rejected** by the pointer test. With the default `max_shared = 4` the
  remaining budget never reaches the test: the third cut (s) leaves
  active = {e} (k = 1) and the fourth (e) leaves active = ∅ (k = 0), so
  both hit the `k < 2 → continue` path (bdec_bidec.c:87) without computing
  projections. The budget is exhausted with two rejections plus two
  no-test iterations, ending with `r5->residual == F5`. This exercises
  Claim 1: rejection is detected, not silently absorbed.

## Complexity & cost guards

Let s = |supp(B)|, |B| = node count. Per call:

- **Graph build**: O(max_cubes · s²) weight updates plus cube-enumeration
  cost; the dense matrix is s² doubles (8 MB at s = 1000 — fine for the
  spec's 100–1k variable target).
- **Components / PickCutVar**: O(s²) each per loop iteration (dense scan).
- **Growth loop**: ≤ max_shared iterations, each with at most two
  `Cudd_bddExistAbstract` calls and one `Cudd_bddAnd` — the dominant cost.
  These are worst-case super-polynomial in |B|, but memoized by CUDD's
  computed table; the exactness check itself is O(1) (pointer compare).
- **Recursion**: support strictly shrinks per level (Claim 5), so depth is
  bounded by s; the depth cap truncates it at 64.

Actual budgets in the code, with defaults from `Bdec_DefaultOptions`
(src/bdec_result.c:4-10):

| Guard | Value | Where | Why |
|---|---|---|---|
| `max_support` | 8 | bdec_bidec.c:39 | Leaf acceptance. Small enough that phase-4 pattern matching (template build + pointer compare) and ISOP/SVA emission stay trivial (≤ 2⁸ minterms). |
| `max_shared` | 4 | bdec_bidec.c:81 | Caps the loop at 4 cut attempts per block — at most 8 large quantifications — and bounds the support overlap between sibling factors. Note the budget is consumed even by cuts that fail to disconnect (`k < 2 → continue` after `nshared++`, lines 84-87). |
| `max_cubes` | 1024 | bdec_partition.c:36 | Caps the cube sample at 1024 cubes regardless of BDD node count; each cube costs up to C(ndn,2) pair updates with ndn ≤ s, so the build is bounded by max_cubes · O(s²) — ~5×10⁸ updates at the spec's 1000-variable target. Beyond the cap the sample adds little signal. |
| `BDEC_MAX_DEPTH` | 64 | bdec_bidec.c:6,42 | Quality backstop, not a termination requirement (Claim 5); bounds total work on long unbalanced split chains. |
| `BDEC_BOUNDARY_MAX_SUPPORT` | 256 | bdec_dsd.c:18,35 | Phase 1b probes O(s) boundaries, each costing two quantifications; above 256 vars that probing is skipped and the block relies on phase 2 plus the timeout. |
| `timeout_ms` | 0 (off) | bdec_decompose.c:12-13 | Pipeline-level `Cudd_SetTimeLimit`; on expiry CUDD operations return NULL, which phase 2 converts into residual fallbacks (below). |

The defaults are engineering judgment from the design spec (§3/§4), not the
result of benchmark tuning.

## Failure handling & fallbacks

The design rule (spec §6) is: *never crash, never emit an unverified
constraint; the worst case is `{residual: F}`*. Phase 2 implements it with
two distinct failure tiers.

**Tier 1 — recoverable: push the block to the residual.**
`push_residual` (bdec_bidec.c:10-18) ANDs B into `r->residual` (or sets it
if empty), preserving the invariant exactly. It is the landing zone for:
graph build failure (:45), phase-1/1b returning −1 (:50, :62), allocation
failure of the loop scratch arrays (:73-77), depth cap (:42), and the
ordinary "stubborn block" exit (:145). Inside the growth loop, any CUDD
NULL — cube construction (:98-102), either projection (:109-113), or the
conjunction for the exactness test (:115-120) — `break`s out rather than
continuing to hammer a degraded (memout/timeout) manager, and falls through
to the stubborn-block residual. A NULL from `BdecGraphComponents`'s
internal allocation surfaces as k = −1 and is treated like k < 2 (:87).

**Tier 2 — unrecoverable: return −1.** Three sources: `push_residual`
itself failing (only via the `Cudd_bddAnd` of the residual accumulation
returning NULL at :13 — `Bdec_ResultSetResidual` always returns 0),
`Bdec_ResultAdd`'s realloc failing in the leaf-emission terminal case
(:39), and a child recursion failing inside the exact branch (:128-135) or
inside `recurse_parts` (:23-33, which gates later children on earlier
success but still derefs everything).

**The −1 contract** (bdec_bidec.h:13-15): on −1, `r` may hold partial
leaves *without the matching residual* — e.g. the FA subtree was emitted
but FB's contribution was lost — so `leaves ∧ residual` is now strictly
weaker than F (an over-approximation: every emitted leaf is implied by F,
since each is a chain of projections/cofactors of F, but constraints are
missing). The caller must either discard `r` or restore exactness by
setting the residual to the whole original F — sound because F ⇒ each leaf,
hence `leaves ∧ F ≡ F`. `Bdec_Decompose` (src/bdec_decompose.c:25-36) takes
the even simpler route on any failure: drop **all** leaves and set
`residual := F`, which is "trivially provable and the failure path is cold"
(its comment). `Bdec_Verify` (src/bdec_result.c:74-80) then re-conjoins
everything and pointer-compares against F, so `r->exact` is set only by
mechanical verification, never by assumption.

## Limitations & design notes

- **Greedy cut, not min-cut.** The spec (§4 phase 2, step 2) calls for
  min-cut / greedy modularity partitioning; the implementation ships the
  simpler highest-weighted-degree removal (`BdecGraphPickCutVar`). A
  hub-and-spoke graph suits this well; two dense clusters joined by a thin
  cut do not — the heuristic will pull cluster-internal hubs into X_C
  before the actual cut vars. Real partitioning is a deferred upgrade.
- **Sampling bias.** `Cudd_FirstCube` enumeration is deterministic in BDD
  order, so the first `max_cubes` cubes are not a uniform sample; with a
  small cap the graph can describe only one region of B (case 5 exploits
  `max_cubes = 1` deliberately). Conversely, for functions whose every path
  assigns all variables the graph is complete and carries no cut signal at
  all — the order-boundary split (phase 1b) was added precisely as the
  discovered mitigation for that case (see the comment at
  bdec_bidec.c:55-60 and test case 4).
- **Binary split only.** X_A is always graph component 0; if the cut
  produces k > 2 components, the rest are lumped into X_B
  (bdec_bidec.c:89-96) and any further separation is delegated to the
  recursion on FB. Adequate, but it re-pays graph construction per level.
- **Monotone X_C, no backtracking.** Cut variables never return to the
  active set, and budget is consumed even by cuts that fail to disconnect
  the graph — `max_shared` can be exhausted without a single projection
  test (worked example, case 1). There is also no exploration of
  alternative cut orders.
- **Conjunctive only.** XOR/parity (case 2) has no nontrivial conjunctive
  bi-decomposition (no rectangular cofactor structure for any partition,
  Claim 4) and lands in the residual *by design*. Disjunctions are not in
  that class: case 5's F5 = (a∧s) ∨ (c⊕e) *does* have an exact nontrivial
  conjunctive bi-decomposition — by distribution
  F5 ≡ (a ∨ (c⊕e)) ∧ (s ∨ (c⊕e)), i.e. X_A = {a}, X_B = {s},
  X_C = {c, e}, and the projection pair for that partition passes the
  pointer test (∃s.F5 = a ∨ (c⊕e), ∃a.F5 = s ∨ (c⊕e)); every X_C-cofactor
  is a rectangle (S_α = 2^{a} × 2^{s} when c⊕e = 1, S_α = {1} × {1} when
  c⊕e = 0). F5 lands in the residual only because the greedy
  max-weighted-degree cut order (a first, then c — never isolating {c, e}
  as X_C) and the `max_cubes = 1` sampled graph never propose that
  partition — a heuristic limitation, not mathematical
  non-decomposability. For the truly non-decomposable cases the intended
  remedy is the offline phase-3 escalation (ABC cut enumeration with
  auxiliary variables), which is a separate tool and out of scope here.
- **Peak memory of the test.** Each attempt materializes FA, FB and
  FA ∧ FB before discarding them; on a near-blowup manager this is what
  the NULL→break paths are for, but the attempt itself can be the trigger.
- **Phase tag flattening.** Every leaf emitted from this file carries
  source-phase tag 2 (bdec_bidec.c:39), including leaves that were actually
  isolated by the embedded phase-1/1b splits — the per-phase attribution in
  the result is coarser than the spec's phase table suggests.
- **Quirks.** k = −1 (allocation failure in `BdecGraphComponents`) silently
  spends one unit of `max_shared` budget instead of aborting (:87) — benign
  but lossy. `BDEC_MAX_DEPTH` is a compile-time constant, not a
  `BdecOptions` field. Leaves are not deduplicated; identical constraints
  reached through different branches are stored twice (harmless for
  exactness, noisy for emission).
