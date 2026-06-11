# Phase 1: Exact Disjoint Splitting (Components + Order-Boundary)

Sources: `src/bdec_dsd.c`, `src/bdec_dsd.h`, `src/bdec_partition.c`,
`src/bdec_partition.h`. Tests: `tests/t_dsd.c`, `tests/t_graph.c`.
Call site: `BdecBidecompose` in `src/bdec_bidec.c:47-66`.

## 1. Purpose

Phase 1 looks for the cheapest possible decomposition: an exact conjunctive
split `F ≡ P₁ ∧ … ∧ Pₖ` where the `Pᵢ` have pairwise-disjoint support, so
that the pipeline can recurse on strictly smaller, independent blocks before
the expensive shared-variable bi-decomposition (phase 2) runs. Two
strategies are tried in order inside the recursive driver
(`src/bdec_bidec.c:47-66`): first `BdecDisjointSplit`, a multi-way split
along connected components of a sampled variable-interaction graph; then
`BdecOrderBoundarySplit`, a heuristic-free 2-way probe at every boundary of
the current BDD variable order. Both share the same exactness gate — a CUDD
pointer compare — so a successful split is *verified*, never assumed, and a
failed split costs nothing but time: the block simply falls through to
phase 2 or to the residual.

## 2. Theory

Notation: `F` is a BDD over support `V`; for `X ⊆ V`, `∃X.F` denotes
existential abstraction of all variables in `X`; `F|c` is the cofactor of
`F` by a cube `c`. All BDDs live in one `DdManager` under one variable
order, so ROBDD canonicity holds: two node pointers are equal iff the
functions are equal.

**Claim 1 (projections over-approximate — soundness direction).**
For any `X ⊆ V`: `F ⇒ ∃X.F`.

*Proof.* For a single variable `x`, `∃x.F = F|ₓ₌₀ ∨ F|ₓ₌₁`, and
`F = (¬x ∧ F|ₓ₌₀) ∨ (x ∧ F|ₓ₌₁) ⇒ F|ₓ₌₀ ∨ F|ₓ₌₁`. Induction over the
variables of `X` gives the general case. ∎

Consequently, for any partition of `V` into blocks `C₁,…,Cₖ` with
projections `Pᵢ = ∃(V∖Cᵢ).F`, we always have `F ⇒ ⋀ᵢ Pᵢ`, i.e.
`F ⊆ ⋀ᵢ Pᵢ` as sets of satisfying assignments. Each `Pᵢ` is individually
implied by `F` (safe to emit as an `assume property`); the only possible
error is *strictness* — the conjunction admitting assignments `F` forbids.

**Claim 2 (the exactness gate decides equivalence).**
`⋀ᵢ Pᵢ ≡ F  ⟺  conj == F` as a pointer compare, where
`conj = Cudd_bddAnd(…)` of the projections.

*Proof.* ROBDDs are canonical: within one manager and one variable order,
each Boolean function has exactly one node. `Cudd_bddAnd` returns the
canonical node of the conjunction, so pointer equality with `F` holds iff
the functions are identical. Combined with Claim 1, `conj == F` rules out
strictness, so the split is exact. ∎

**Claim 3 (component projections recover true factors).**
If `F = G₁ ∧ … ∧ Gₖ` with pairwise-disjoint supports `Xᵢ = supp(Gᵢ)` and
`F ≢ 0`, then `∃(V∖Xᵢ).F ≡ Gᵢ` for every `i`.

*Proof.* Since the `Xⱼ` are disjoint, quantification distributes over the
factors it does not touch:
`∃(V∖Xᵢ).F = Gᵢ ∧ ⋀_{j≠i} (∃Xⱼ.Gⱼ)`.
`F ≢ 0` forces every `Gⱼ ≢ 0`, hence `∃Xⱼ.Gⱼ ≡ 1` (some assignment of `Xⱼ`
satisfies `Gⱼ`, and no other variable occurs in it). So the product
collapses to `Gᵢ`. ∎

Claims 1–3 together say: if the variable grouping matches a real disjoint
factorization, the projections reconstruct it exactly and the gate passes;
if the grouping is wrong, the gate fails closed and nothing is emitted.
The grouping itself is the heuristic part — and it has a structural blind
spot:

**Claim 4 (path-cube linkage — why the sampled graph defeats itself).**
Let `F = G₁ ∧ … ∧ Gₖ` with disjoint supports and every `Gᵢ` non-constant.
Then *every* 1-path cube `c` of the ROBDD of `F` assigns (non-dash) at
least one variable from `supp(Gᵢ)` for *every* `i`.

*Proof.* A 1-path cube satisfies `F|c ≡ 1`, hence `Gᵢ|c ≡ 1` for each `i`.
If `c` assigned no variable of `supp(Gᵢ)`, then `Gᵢ|c = Gᵢ ≢ 1` —
contradiction. ∎

So in the cube co-occurrence graph (§3.1), every sampled cube contributes
an edge between every pair of blocks: every variable that appears non-dash
in at least one *sampled* cube lands in one component. Under full
enumeration that makes the graph over a conjunction of independent blocks
*connected* (in practice near-complete) with one component, and
`BdecDisjointSplit` returns 0 on exactly the inputs phase 1 was motivated
by. (Strictly: `BdecGraphBuild` truncates at `max_cubes`
(`src/bdec_partition.c:36`, default 1024), so a support variable absent
from every sampled cube is an isolated vertex and `BdecGraphComponents`
can return `k ≥ 2`; the behavioral conclusion survives because the
pointer-compare gate rejects any non-factorization, so no wrong split is
emitted.) This was discovered during implementation, not design
(`tests/t_dsd.c:56-59` and the comment at `src/bdec_bidec.c:56-60` record
it). `BdecOrderBoundarySplit` is the answer: it consults no heuristic graph
at all.

**Claim 5 (order-boundary completeness for order-aligned factors).**
If `F = G ∧ H` with disjoint supports and the variable order places all of
`supp(G)` before all of `supp(H)`, then the boundary probe at
`b = |supp(G)|` succeeds.

*Proof.* At that boundary, top = `supp(G)` and bottom = `supp(H)`. By
Claim 3, `∃bottom.F ≡ G` and `∃top.F ≡ H`, so the probed conjunction is
`G ∧ H ≡ F` and the pointer compare passes (Claim 2). ∎

Independent blocks have no sifting affinity, so dynamic reordering tends to
leave them contiguous in the order; deeper factorizations (`k > 2`) are
found by recursing on the two halves.

## 3. Algorithm

### 3.1 Variable interaction graph — `BdecGraphBuild` (`src/bdec_partition.c:4-43`)

```
BdecGraph { int n; int *vars; double *w; }   // src/bdec_partition.h:9-13
```

1. `Cudd_SupportIndices(dd, F, &g->vars)` collects the support; a negative
   return (`CUDD_OUT_OF_MEM`) frees and returns `NULL`
   (`src/bdec_partition.c:7-8`).
2. An `n×n` symmetric `double` weight matrix is `calloc`'d; a constant `F`
   (`n == 0`) returns immediately with no edges (`:12`).
3. Cubes are enumerated with `Cudd_FirstCube` / `Cudd_NextCube`. Quirk
   handled at `:23-25`: when `F` is the zero BDD the generator is non-NULL
   but *empty*, and `Cudd_NextCube` must not be called on it, so the loop
   is guarded by `Cudd_IsGenEmpty`.
4. For each cube, the positions whose value is not 2 (non-dash) are
   collected (`:28-29`) and every pair gets `+1.0` on both symmetric matrix
   entries (`:30-35`) — weight = co-occurrence count in sampled path cubes.
5. Enumeration stops after `max_cubes` cubes (`:36`); the pipeline default
   is 1024 (`src/bdec_result.c:7`).

`BdecGraphComponents` (`src/bdec_partition.c:50-73`) runs an explicit-stack
DFS over the `active` variables, treating `w > 0` as an edge; it writes a
component id into `comp[i]` (−1 for inactive), returns the component count
`k`, or −1 on allocation failure. `BdecGraphPickCutVar`
(`:75-85`) — highest weighted-degree active variable — belongs to phase 2
and is not used here.

### 3.2 Component split — `BdecDisjointSplit` (`src/bdec_dsd.c:114-163`)

```
if g.n < 2: return 0                              # :116
k = components(g, all-active)                     # :122
if k < 0: return -1;  if k < 2: return 0          # :123-124
acc = ONE
for ci in 0..k-1:                                 # :130-144
    cube  = BdecVarsCube(g, keep = (comp==ci))    # cube of V \ C_ci
    P_ci  = ∃cube.F                               # Cudd_bddExistAbstract
    acc   = acc ∧ P_ci
if acc == F:  return k, parts = {P_ci}            # exactness gate, :145
else:         deref everything, return 0          # :151-156
```

`BdecVarsCube` (`src/bdec_dsd.c:4-16`) builds the positive cube of every
graph variable with `keep[i] == 0` — i.e. the variables to *abstract* — one
`Cudd_bddAnd` at a time, returning a referenced cube or `NULL` on failure.
The gate at `:145` is the literal pointer compare `acc == F` of Claim 2.
Note the split is multi-way: all `k` components are projected and verified
in one shot.

### 3.3 Order-boundary split — `BdecOrderBoundarySplit` (`src/bdec_dsd.c:27-112`)

1. **Guards** (`:30-35`): `Cudd_SupportIndices` failure → −1; support size
   `n < 2` → 0; `n > BDEC_BOUNDARY_MAX_SUPPORT` (256, `:18`) → 0 — the
   probe loop is O(n) quantification pairs, and huge blocks are left to
   phase 2 plus the pipeline timeout (comment at `:33-34`).
2. **Sort by order position** (`:39-44`): each support index is paired with
   `Cudd_ReadPerm(dd, var)` — its *current* position in the variable
   order — and the array is `qsort`'d by that position. The split therefore
   tracks dynamic reordering, not creation-time indices.
3. **Suffix-cube precomputation** (`:48-63`): `suffix[i]` = positive cube
   of order-sorted variables `i..n−1`, with `suffix[n] = ONE`, built
   bottom-up with one `Cudd_bddAnd` each. This makes every boundary's
   "bottom" cube an O(1) lookup instead of an O(n) rebuild per boundary
   (O(n) total cube work instead of O(n²)).
4. **Probe loop** (`:68-106`), boundaries `b = 1 … n−1`, first hit wins:
   - `top` grows by one variable per iteration (`:69-73`) — the prefix cube
     of variables `0..b−1`.
   - `G = ∃suffix[b].B` (abstract the bottom, keep the top half, `:75`);
     `H = ∃top.B` (abstract the top, keep the bottom half, `:78`).
   - `conj = G ∧ H`; `exact = (conj == B)` pointer compare (`:81-89`).
   - On the first exact hit, `parts = {G, H}` is returned with `ret = 2`
     (`:91-101`); otherwise `G`, `H` are deref'd and the next boundary is
     probed.
5. **Cleanup** (`:107-110`): `top`, all `n+1` suffix cubes, and the sorted
   array are released on every exit path.

### 3.4 Where phase 1 sits in the pipeline

`Bdec_Decompose` runs phase-0 peeling to fixpoint, then calls
`BdecBidecompose(dd, f, r, opt, 0)` (`src/bdec_decompose.c:19-21`). Inside
`BdecBidecompose` (`src/bdec_bidec.c:35-66`): blocks with support
≤ `max_support` (default 8) are accepted as leaves; recursion depth is
capped at `BDEC_MAX_DEPTH` = 64; then `BdecDisjointSplit` is tried, then
`BdecOrderBoundarySplit`, then phase-2 shared-set growth. A successful
split's parts are deref'd after recursion by `recurse_parts`
(`src/bdec_bidec.c:24-33`), so multi-way factorizations emerge from
repeated 2-way order-boundary hits even though that primitive only ever
returns two parts.

## 4. Worked example

From `tests/t_dsd.c`: `F = (a ∨ b) ∧ (c ↔ e)` over CUDD variables
0,1,2,3 (creation order = variable order).

**Cube enumeration** (what `BdecGraphBuild` sees): the 1-paths of `F` are

```
a=1        c=1 e=1      (b dash)
a=1        c=0 e=0
a=0 b=1    c=1 e=1
a=0 b=1    c=0 e=0
```

Per Claim 4, every cube assigns at least one of `{a,b}` *and* both of
`{c,e}`, so the co-occurrence graph gets edges a–c, a–e, b–c, b–e, a–b,
c–e: connected, `k = 1`, and `BdecDisjointSplit` on the sampled graph
returns 0. The test accepts `rc == 0 || rc == 2` for exactly this reason
(`tests/t_dsd.c:55-64`) — the heuristic may legitimately miss, but it must
never split wrongly.

**Component split with a correct grouping** (`tests/t_dsd.c:26-43`): the
test hand-crafts a graph with edges only a–b and c–e, giving components
`{a,b}` and `{c,e}`. The projections are
`∃{c,e}.F = (a∨b) ∧ ∃{c,e}.(c↔e) = a∨b` and `∃{a,b}.F = c↔e`
(Claim 3); their conjunction is pointer-identical to `F`, so
`rc == 2` and — by canonicity — the returned parts are pointer-equal to the
original factor BDDs `f1`, `f2`.

**The gate rejecting a non-factorization** (`tests/t_dsd.c:45-54`): for
`f1 = a ∨ b` with a zero-weight 2-variable graph, components are `{a}` and
`{b}`, but `∃b.(a∨b) = 1` and `∃a.(a∨b) = 1`, so `acc = 1 ≠ f1` and the
gate returns 0 with `parts_out` untouched. Disconnection of the heuristic
graph proves nothing; only the pointer compare does.

**Order-boundary split on the same `F`**: support sorted by `Cudd_ReadPerm`
is `a,b,c,e`. Boundary `b=1` (top `{a}`): `G = ∃{b,c,e}.F = 1`,
`H = ∃a.F = c↔e`, `conj = c↔e ≠ F` — reject. Boundary `b=2` (top
`{a,b}`): `G = ∃{c,e}.F = a∨b`, `H = ∃{a,b}.F = c↔e`, `conj == F` —
first hit wins, return `{a∨b, c↔e}`. The block boundary aligned with the
order, so the heuristic-free probe found what the sampled graph could not.

`tests/t_graph.c` covers the graph layer itself on `F = (a∨b) ∧ (c∨e)`:
it asserts only the weak property that survives Claim 4 — `k ≥ 1`, and *if*
the graph happens to disconnect, at least one of the two blocks must stay
inside a single component (`comp[0] == comp[1] || comp[2] == comp[3]`,
`tests/t_graph.c:27-29`; weaker than separating `{a,b}` from `{c,e}` — a
partition like `{a,b,c},{e}` would also pass, and the test's own comment
overstates what the assertion checks) — plus inactive-variable masking
(`comp == −1` for deactivated positions). Exact-split correctness is
deliberately enforced downstream, not in the graph.

## 5. Complexity & cost guards

| Step | Cost | Guard |
|------|------|-------|
| `BdecGraphBuild` | O(`max_cubes` · (n + d²)) cube processing, d = non-dash vars per cube; O(n²) doubles for the matrix | `max_cubes`, default 1024 (`src/bdec_result.c:7`) — bounds enumeration on BDDs with astronomically many paths; at the 1k-var scale target the matrix is ~8 MB |
| `BdecGraphComponents` | O(n²) dense-matrix DFS | none needed at n ≤ ~1k |
| `BdecDisjointSplit` | k cube builds (n − \|Cᵢ\| ANDs each, (k−1)·n ANDs total, i.e. O(k·n)) + k `Cudd_bddExistAbstract` + k-term AND chain; quantification is the dominant, potentially exponential-blowup step | only attempted once per block; failure is cheap (return 0) |
| `BdecOrderBoundarySplit` | O(n) suffix-cube ANDs precompute, then per boundary 2 `Cudd_bddExistAbstract` + 1 `Cudd_bddAnd`; worst case n−1 boundaries → ~2n quantifications | `BDEC_BOUNDARY_MAX_SUPPORT` = 256 (`src/bdec_dsd.c:18,35`): beyond that, up to ~510 quantifications against a ~10M-node BDD is not "free" anymore; huge blocks rely on phase 2 + `timeout_ms` instead (comment `:33-34`) |

The suffix-cube array is the one micro-optimization worth naming: without
it each boundary would rebuild its bottom cube from scratch (O(n²) ANDs
across the loop); with it, cube work is O(n) total and the loop cost is
purely the quantifications. The exactness gate itself is effectively free —
`Cudd_bddAnd` of already-built operands plus one pointer compare — which is
the core reason this pipeline is BDD-native rather than AIG- or SMT-based
(design spec §2).

## 6. Failure handling & fallbacks

Both split functions use a three-valued return contract
(`src/bdec_dsd.h:10-27`):

- **`k ≥ 2`** — verified exact split; `*parts_out` holds `k` referenced
  BDDs, caller derefs each and frees the array.
- **`0`** — clean negative: no exact split found (graph connected, gate
  rejected, support < 2, or support > 256). `parts_out` is untouched. Not
  an error; the caller proceeds to the next strategy.
- **`−1`** — CUDD or allocation failure: `Cudd_SupportIndices < 0`
  (`CUDD_OUT_OF_MEM`), any `Cudd_bddAnd` / `Cudd_bddExistAbstract`
  returning `NULL` (memout / time-limit hook), or `malloc`/`calloc`
  failure. All intermediate references are released before returning
  (e.g. `src/bdec_dsd.c:55-59`, `:157-162`); the tests close with
  `Cudd_CheckZeroRef(dd) == 0` to enforce this.

The −1 contract deliberately does *not* mean "abort the pipeline". The
caller maps it to `push_residual` (`src/bdec_bidec.c:50,62` →
`:10-18`), which ANDs the unsplit block into `r->residual`. The result
therefore stays exact by construction under any failure: worst case is zero
decomposition with everything in the residual, never a crash and never an
unverified constraint (design spec §6). `BdecGraphBuild` returning `NULL`
is handled the same way (`src/bdec_bidec.c:44-45`).

One CUDD sharp edge is handled explicitly: for `F = zero`,
`Cudd_FirstCube` returns a non-NULL but empty generator on which
`Cudd_NextCube` must not be called; `BdecGraphBuild` guards with
`Cudd_IsGenEmpty` (`src/bdec_partition.c:23-25`).

## 7. Limitations & design notes

- **The sampled graph cannot see disjoint conjunctive structure.** Claim 4
  is not a sampling artifact — *every* 1-path crosses *every* non-constant
  factor, so no `max_cubes` budget fixes it. On the motivating input class
  (conjunctions of independent blocks) `BdecDisjointSplit` with the v1
  cube-sampled graph essentially never fires; it earns its keep when the
  caller supplies a better graph (the API takes `const BdecGraph *` —
  pluggable by design) and as the component engine reused by phase 2,
  where deactivating cut variables disconnects the graph legitimately.
  This was discovered during implementation; the design spec's "v1
  fallback: quantification splitting over connected components … finds the
  same AND-splits" (spec §4, phase 1) turned out to be wrong for path-cube
  weights, and `BdecOrderBoundarySplit` was added as the heuristic-free
  replacement.
- **Order-boundary only finds order-aligned splits.** If reordering
  interleaves two independent blocks, no single boundary separates them and
  the probe returns 0 (Claim 5's hypothesis fails). The bet is that sifting
  keeps independent blocks contiguous since they share no nodes to attract
  each other; nothing in the code enforces or re-establishes this (no
  reorder is triggered before probing).
- **2-way only, first hit wins.** `BdecOrderBoundarySplit` returns the
  topmost exact boundary and stops; finer factorizations are recovered by
  recursion in `BdecBidecompose`, at the cost of re-running support
  extraction, graph building, and probing per level (capped at depth 64,
  `src/bdec_bidec.c:6`).
- **The 256-var guard is a cliff, not a slope.** A block with 257 support
  variables gets no boundary probing at all, even though its first few
  boundaries might be cheap. A budgeted partial probe (e.g. coarse
  boundaries first) is a possible refinement; the current code prefers the
  simple guard plus the pipeline-level `timeout_ms`.
- **Edge weights are counts but used as booleans.** `BdecGraphBuild`
  accumulates `double` co-occurrence weights, yet `BdecGraphComponents`
  only tests `w > 0`. The weights exist for phase 2's
  `BdecGraphPickCutVar`; for phase 1 the matrix is effectively an
  adjacency matrix stored at 8 bytes per entry.
- **Phase numbering vs. code layout.** "Phase 1" (this document) and
  phase 2 are not separate pipeline stages in the code: both live inside
  the recursive `BdecBidecompose`, with the disjoint strategies tried first
  at every recursion level. Constraints discovered here are tagged with
  source phase 2 in the result (`Bdec_ResultAdd(r, B, 2)`,
  `src/bdec_bidec.c:39`), so manifest consumers see them attributed to the
  bi-decomposition stage.
- **Full Bertacco–Damiani DSD remains future work** (spec §8): the
  decomposition-tree approach would find OR/XOR/PRIME structure that
  neither strategy here can, and would seed phase-2 partitions; v1 ships
  only the two conjunctive strategies above.
