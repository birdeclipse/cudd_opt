# Phase 4a: Relational Pattern Recognition

Source: `src/bdec_pattern.c`, `src/bdec_pattern.h`, tag definitions in `src/bdec.h:11-21`,
consumed by `src/bdec_sva.c` (emission) and `src/cli/bdec_main.c` (manifests, artifact reload).
Tests: `tests/t_pattern.c`.

## 1. Purpose

After phases 0–2 have decomposed the constraint BDD `F` into a conjunction of
small-support blocks `C₁ ∧ … ∧ Cₙ ∧ R`, pattern recognition attaches a *class
tag* (`BdecPattern`, `src/bdec.h:11-21`) to each block: forced literal,
equality, disequality, parity, one-hot, at-most-one, or literal implication.
The tag exists purely so that the SVA emitter (`bdec_sva.c`) can print a named,
human-readable relation (`x == y`, `$onehot({a, b, c})`, `^{p, q, r}`) instead
of a raw sum-of-products, and so that `manifest.json` / `blocks.txt` can report
what kind of structure was found. Recognition never modifies any BDD — it is
metadata-only, so it cannot affect the exactness of the decomposition. Blocks
that match nothing keep `BDEC_PAT_NONE` and fall back to the path-cube
(disjoint-cover) sum-of-products printer at emission time.

## 2. Theory

Notation: `F`, `f`, `g` are Boolean functions over variables `x₁ … xₙ`;
`support(f)` is the set of variables `f` depends on; `⊕` is XOR, `≡` is XNOR
(Boolean biconditional), `∧`/`∨` are AND/OR, `¬` is negation, `⇒` is
implication, `∃x.f = f|ₓ₌₀ ∨ f|ₓ₌₁`.

### Theorem 1 (pointer equality is semantic equality)

In a CUDD manager, for BDD nodes `f`, `g` built under the same variable order:
`f = g` as pointers ⟺ `f ≡ g` as Boolean functions.

*Proof.* ROBDDs are a canonical form: for a fixed variable order, every Boolean
function has exactly one reduced ordered BDD (Bryant 1986). CUDD maintains this
invariant operationally — every node is hash-consed through the unique table,
and complement edges are canonicalized by the "regular then-child" rule, so two
construction paths for the same function return the same pointer. Conversely,
identical pointers trivially denote identical functions. ∎

**Corollary (no false positives).** The recognizer's matching predicate is a
pointer compare `f == t` (e.g. `bdec_pattern.c:68,83,95`) where `t` is the
template function built over `support(f)`. By Theorem 1, a tag is assigned
*only if* `f` is semantically equal to the template relation. A wrong tag is
impossible; there is no probabilistic or structural matching anywhere.

**Corollary (completeness w.r.t. the library).** If `f` equals some template
function over its own support, the match is found — building the template
necessarily produces the very node `f` already in the unique table — *unless*
a CUDD allocation fails during template construction, in which case that
template is skipped and the block soundly degrades to `NONE` (§6).

`¬t` is the complement-edge pointer, computable in O(1) by `Cudd_Not`, so
complement-polarity checks (`f == Cudd_Not(t)`) are equally exact and free.

### Lemma 2 (k=1: single-support functions are literals)

If `|support(f)| = 1` with `support(f) = {x}` and `f` is non-constant, then
`f ∈ {x, ¬x}`.

*Proof.* By Boole expansion, `f = (¬x ∧ f|ₓ₌₀) ∨ (x ∧ f|ₓ₌₁)`. Both cofactors
are constants (they cannot depend on `x`, and `support(f) = {x}` excludes
everything else). The four constant combinations yield `0, 1, ¬x, x`; `f`
depends on `x`, so the cofactors differ, leaving `x` or `¬x`. ∎
This is why the `k=1` case (`bdec_pattern.c:58-59`) returns `BDEC_PAT_CONST`
from support analysis alone, with no template built and no pointer compare.

### Lemma 3 (k=2 case analysis is exhaustive)

There are 16 two-variable Boolean functions; exactly 10 have full support
`{x, y}`: `x ⊕ y`, `x ≡ y`, four OR-of-literals `(±x ∨ ±y)`, and four
AND-of-literals `(±x ∧ ±y)`. The recognizer covers `x ≡ y` → `EQ`,
`x ⊕ y` → `NEQ`, and all four OR forms → `IMPL` (each `ℓ₁ ∨ ℓ₂` is a literal
implication: `¬x ∨ y ≡ x ⇒ y`, `x ∨ y ≡ ¬x ⇒ y`, etc.). The four AND forms
return `NONE` — deliberately: a top-level constraint `ℓ₁ ∧ ℓ₂` forces both
literals (`F ⊆ ℓᵢ`), so phase-0 constant peeling (`bdec_peel.c:4-31`) consumes
it as two `CONST` constraints before any block ever reaches the recognizer.
`tests/t_pattern.c:26-29` pins this behavior.

### Lemma 4 (parity polarity from one evaluation)

If `f` is parity-class over `S = support(f)`, i.e. `f = ⊕ₓ∈S x` or
`f = ¬⊕ₓ∈S x`, then `f(0,…,0) = 1 ⟺ f` is the complemented (even-parity)
form.

*Proof.* `⊕ₓ∈S x` evaluated at the all-zeros point is `0`; its complement is
`1`. The two forms disagree at every point, in particular at `0⃗`. ∎
This is exactly how `emit_parity` (`bdec_sva.c:87-101`) re-derives polarity
from the BDD via `Cudd_Eval` at the all-zeros point — the tag itself carries
no polarity (§3, tag-is-class-only).

### Theorem 5 (recognition preserves exactness)

If `C₁ ∧ … ∧ Cₙ ∧ R ≡ F` holds before `BdecRecognizeAll`, it holds after.

*Proof.* `BdecRecognizeAll` (`bdec_pattern.c:110-115`) writes only the
`pattern` field of each `BdecConstraint`; no `DdNode*` is created, replaced,
or dereferenced in the result. The conjunction is a function of the `bdd`
fields only. ∎ Soundness of *emission* then rests on two facts: (a) tags are
never wrong (Corollary to Theorem 1), and (b) every orientation/polarity
detail absent from the tag is re-derived from the BDD itself at print time
(Lemma 4 for parity; support-name listing for EQ/NEQ/ONEHOT/ATMOSTONE; the
orientation-safe SOP for everything else, `bdec_sva.c:155-156`).

## 3. Algorithm

### Entry points

- `BdecRecognize(dd, f) → BdecPattern` (`bdec_pattern.c:53-108`): classify one BDD.
- `BdecRecognizeAll(dd, r)` (`bdec_pattern.c:110-115`): walk `r->c[0..n)`, call
  `BdecRecognize` on every constraint still tagged `BDEC_PAT_NONE`, and *skip*
  constraints already tagged. The residual `r->residual` is never touched.

The skip rule implements the division of labor with phase 0: peeling tags its
own emissions at creation time — `BDEC_PAT_CONST` at `bdec_peel.c:23`,
`BDEC_PAT_EQ`/`BDEC_PAT_NEQ` at `bdec_peel.c:71`, `BDEC_PAT_DEF` at
`bdec_peel.c:219` — so the recognizer only ever runs on the untagged
bi-decomposition leaves (`Bdec_ResultAdd` with phase 2 at `bdec_bidec.c:39`,
default tag `BDEC_PAT_NONE` from `bdec_result.c:39`).

### Pipeline integration

`Bdec_Decompose` (`bdec_decompose.c:38-42`) runs recognition *after* lifting
the CUDD time limit:

```c
if (opt->timeout_ms) Cudd_UnsetTimeLimit(dd);
if (opt->enable_pattern) BdecRecognizeAll(dd, r);
Bdec_Verify(r, F);
```

so a budget that expired during phases 0–2 cannot poison the (cheap) template
builds with spurious NULLs. The pass is optional: `opt->enable_pattern`
(default 1, `bdec_result.c:8`), CLI flag `--no-pattern`
(`bdec_main.c:150-151`).

### Per-block classification (`BdecRecognize`)

```
sup ← Cudd_SupportIndices(dd, f)              # ascending var indices
k ← |sup|
if k ≤ 0:            return NONE              # constant, or support query failed
if k = 1:            return CONST             # Lemma 2: f is a literal
if k = 2:
    t ← x ≡ y                                 # one Cudd_bddXnor
    if f = t:        return EQ
    if f = ¬t:       return NEQ               # complement edge, O(1)
    for ℓ₀ ∈ {x,¬x}, ℓ₁ ∈ {y,¬y}:             # ≤ 4 Cudd_bddOr
        if f = ℓ₀ ∨ ℓ₁:  return IMPL          # class only; signs re-derived later
    return NONE
# k ≥ 3
t ← x₁ ⊕ … ⊕ xₖ                               # k XOR applies
if f = t or f = ¬t:  return PARITY            # both polarities
t ← AMO(sup) ∧ (x₁ ∨ … ∨ xₖ)                  # exactly-one
if f = t:            return ONEHOT
t ← AMO(sup) = ⋀_{i<j} ¬(xᵢ ∧ xⱼ)             # k(k−1)/2 NAND·AND pairs
if f = t:            return ATMOSTONE
return NONE
```

Template constructors: `tmpl_parity` (`bdec_pattern.c:9-17`),
`tmpl_atmostone` (`bdec_pattern.c:19-35`), `tmpl_onehot`
(`bdec_pattern.c:37-51`, built as `AMO ∧ any`). Within each support size the
tests run **cheap before expensive**, and each match short-circuits the rest:
at k=2 one XNOR precedes up to four ORs; at k≥3 parity (O(k) applies on
O(k)-node BDDs) precedes the O(k²)-apply one-hot/at-most-one builds.

Because templates are constructed over `f`'s *own* support indices, the match
predicate is precisely "`f` is this relation over its own variables". All
library templates are symmetric in their variables (parity, AMO, one-hot,
XNOR) or tried in all sign combinations (IMPL), so the ascending index order
from `Cudd_SupportIndices` is immaterial to what can match.

### The tag-is-class-only contract

`BdecConstraint.pattern` "identifies pattern CLASS only; orientation/polarity
(which literal in IMPL/CONST, parity sign) must be re-derived from bdd at
emission time" (`src/bdec.h:36-39`). Concretely, all four OR-of-literal
orientations collapse to the single tag `IMPL` (`bdec_pattern.c:81-83`), and
`PARITY` covers both polarities (`bdec_pattern.c:95`). At emission
(`emit_expr`, `bdec_sva.c:130-158`):

| Tag | Emission | Orientation source |
|---|---|---|
| `EQ` / `NEQ` | `a == b` / `a != b` | support names (`emit_pair`, `bdec_sva.c:105-119`) |
| `PARITY` | `^{…}` or `!(^{…})` | `Cudd_Eval` at all-zeros (Lemma 4, `bdec_sva.c:90-101`) |
| `ONEHOT` / `ATMOSTONE` | `$onehot({…})` / `$onehot0({…})` | support list |
| `CONST`, `IMPL`, `DEF`, `NONE` | path-cube (disjoint-cover) sum-of-products (`BdecSopPrint`) | the BDD itself — orientation-safe by construction (`bdec_sva.c:155-156`) |

The contract means a tag can steer *formatting* but never *semantics*: every
piece of sign information the emitter prints is read back from the canonical
BDD, so even a hypothetically mislabeled class could not flip a polarity.
Defensive guards in the emitter (`emit_pair` falling back to SOP on non-binary
support, the empty-aggregate guards at `bdec_sva.c:140-153`) make the SOP
fallback the answer to any tag/BDD disagreement.

### Why `DEF` is peel-time-only

`BDEC_PAT_DEF` (`x ≡ g(Y)`, a Skolem definition) is assigned exclusively by
phase-0 determined-variable peeling (`bdec_peel.c:219`), where `g` is
*constructed* via `Cudd_bddLICompaction`. The recognizer cannot re-derive it:
recognizing "this BDD is `x ≡ g` for *some* `g`" would require choosing which
support variable is the defined one and re-synthesizing `g` — that information
exists only at peel time. Consequently `BdecRecognize` never returns `DEF`.

This matters for the dddmp round-trip. `bdec decompose` writes each block to
`c%04d.dddmp` plus pattern names in `blocks.txt` / `manifest.json` — but those
strings are explicitly **informational only** (`bdec_main.c:117-119,218-220`).
When `check` / `emit-sva` / `emit-smt2` reload the artifacts, `load_result`
rebuilds every tag from scratch via `BdecRecognizeAll`
(`bdec_main.c:281`) — the BDDs on disk are authoritative, the strings are not.
A block tagged `DEF` at decompose time therefore reloads as whatever the
template library says — typically `NONE` (e.g. `x ≡ (y ∧ z)` matches no
template), occasionally a real class if `g` degenerates (`x ≡ (y ⊕ z)` is
`¬(x ⊕ y ⊕ z)`, i.e. `PARITY`). For the typical `DEF → NONE` case the emitted
SVA is **identical either way**, because `emit_expr` routes `DEF` and `NONE`
through the same SOP default branch (`bdec_sva.c:155-156`).

## 4. Worked example

From `tests/t_pattern.c`, manager variables `v0..v3`.

**One-hot, k=3** (`t_pattern.c:37-41`). The test builds
`f = exactly-one(v0, v1, v2)` with the `onehot` helper in `tests/t_util.h:11-27`
— note it interleaves the OR-chain and NAND-conjunction in a *different
operation order* than `tmpl_onehot`. Trace of `BdecRecognize(dd, f)`:

1. `Cudd_SupportIndices` → `sup = [0,1,2]`, `k = 3`. Not 1, not 2 → k≥3 branch.
2. `tmpl_parity` builds `t = v0 ⊕ v1 ⊕ v2`. `f(1,1,1) = 0` but `t(1,1,1) = 1`,
   so `f ≠ t` and the first pointer compare fails. That point does *not*
   separate `f` from `¬t` (both are 0 at `(1,1,1)`); the second compare
   `f == Cudd_Not(t)` fails for a different reason — e.g. at `(1,0,0)`,
   one-hot `f = 1` but even-parity `¬t = 0`. Both pointer compares fail.
3. `tmpl_onehot` builds `AMO = (¬v0∨¬v1) ∧ (¬v0∨¬v2) ∧ (¬v1∨¬v2)`, then
   `any = v0 ∨ v1 ∨ v2`, then `t = AMO ∧ any`. This is the same Boolean
   function the test built, so the unique table hands back the *identical
   pointer* despite the different construction sequence (Theorem 1) →
   `f == t` → **`BDEC_PAT_ONEHOT`**.

**At-most-one, k=3** (`t_pattern.c:42-48`). The test builds AMO indirectly as
`onehot ∨ (¬v0 ∧ ¬v1 ∧ ¬v2)` — exactly-one or all-zeros. Recognition: parity
fails, one-hot fails (`AMO ≠ onehot`: the all-zeros point separates them), and
the third template `tmpl_atmostone` reproduces the same canonical node →
**`BDEC_PAT_ATMOSTONE`**. Again the test's construction route differs from the
template's; only the function matters.

**Negative case** (`t_pattern.c:50-54`): 3-input majority
`maj = ite(v0, v1∨v2, v1∧v2)` matches none of the three k≥3 templates →
**`BDEC_PAT_NONE`**; at emission it would print as SOP.

**`BdecRecognizeAll` semantics** (`t_pattern.c:56-65`): a result holding
`c[0] = (v0 ≡ v1)` pre-tagged `BDEC_PAT_DEF` and `c[1] = maj` untagged. After
the pass, `c[0]` still reads `DEF` (pre-existing tags are never overwritten —
the peel-time tag wins) and `c[1]` is `NONE` (recognition ran and found
nothing).

## 5. Complexity & cost guards

Let `k = |support(f)|`. Template construction costs, in CUDD apply calls:

| Template | Applies | Result BDD size |
|---|---|---|
| k=2 XNOR | 1 | O(1) |
| k=2 IMPL probes | ≤ 4 | O(1) each |
| parity | k XORs | O(k) (linear with complement edges) |
| at-most-one | k(k−1)/2 NANDs + k(k−1)/2 ANDs | O(k) |
| one-hot | AMO + k ORs + 1 AND | O(k) |

Every operand and every intermediate result is an O(k)-node BDD, so each apply
is effectively constant-time. Worst case per block (no match, k≥3) is all
three templates: `k + [k(k−1) + k + 1] + k(k−1) = 2k² + 1` applies.

The recognizer itself contains **no explicit budget** — the cost guard is
inherited from upstream: bi-decomposition only emits leaf blocks with
`support ≤ max_support` (`bdec_bidec.c:39`), default 8 (`bdec_result.c:5`),
so `k ≤ 8` ⇒ at most 2·64 + 1 = 129 applies per unmatched block. The
sole exception is phase-0 `DEF` constraints, which are exempt from the
`max_support` bound by design (`bdec_peel.c:212-213`) — but during decompose
they arrive pre-tagged and are skipped, and on artifact reload (where they are
re-recognized as untagged blocks) the template builds are still only
polynomial in `k` over O(k)-node BDDs, so even a 100-variable reloaded `DEF`
block costs ~10⁴ cheap applies.

The cube-explosion guard lives downstream, not here: `BdecSopPrint` refuses to
print more than `BDEC_SVA_MAX_SOP_CUBES = 1024` cubes (`bdec_sva.h:12`,
`bdec_sva.c:30-37`) — and *never truncates*, because a partial sum-of-products
is a weaker constraint and therefore unsound as an assumption. 1024 matches the
`max_cubes` sampling default (`bdec_result.c:7`): generous enough for any
k≤8 block (≤ 2⁸ minterms), small enough that an unexpectedly fat residual
produces a diagnostic comment instead of a megabyte of SVA.

## 6. Failure handling & fallbacks

The recognizer is the one component of the library with **no `-1` contract**.
Elsewhere the convention is: any CUDD call returning NULL (memout / time
limit) makes the function return `-1` with its outputs in a defined state —
the peel passes (`bdec_peel.c:10,18,48,...`), `BdecSopPrint`, `BdecSvaEmit`
all do this, and `Bdec_Decompose` answers a `-1` from phases 0–2 by discarding
partial constraints and parking the *whole* original `F` in the residual
(`bdec_decompose.c:25-36`), keeping the exactness contract at the price of
zero decomposition. `BdecRecognize`, by contrast, returns the tag enum and
cannot signal failure; every failure mode collapses to a safe degradation:

- `Cudd_SupportIndices` failing (returns −1) is folded into the `n ≤ 0` check
  (`bdec_pattern.c:56`) → `NONE`. (`free(NULL)` is harmless.)
- Any template constructor returning NULL aborts *that template only* — its
  partial intermediates are dereferenced (`bdec_pattern.c:13,25,28,43`) and
  the next template is still tried (`bdec_pattern.c:94-105`).
- Worst case: the block keeps `BDEC_PAT_NONE` and is emitted as SOP, which is
  always semantically correct.

A missed tag is a *cosmetic* loss (uglier SVA), never a soundness loss —
which is why "swallow the failure and return NONE" is the right contract here
while it would be wrong anywhere that transforms BDDs. The residual is never
tagged at all: `BdecRecognizeAll` iterates only `r->c[]`, and on reload the
`residual.dddmp` line is routed through `Bdec_ResultSetResidual`, not
`Bdec_ResultAdd` (`bdec_main.c:273-275`); SVA prints it as SOP with a
`// residual` comment (`bdec_sva.c:169-173`).

Reloaded artifacts get a final safety net independent of tags: `load_result`
re-verifies `⋀ Cᵢ ∧ R == F` by pointer compare in a fresh manager and exits
with code 2 on mismatch (`bdec_main.c:283-289`), so no emit command can ever
trust a tampered or corrupt output directory.

## 7. Limitations & design notes

- **Fixed, small template library.** Only the relations enumerated in §3 are
  recognized. The design spec
  (`docs/superpowers/specs/2026-06-10-bdd-relational-decomposition-design.md`,
  §Phase 4) also lists implication *chains* and vector comparisons driven by
  variable-name grouping; neither is implemented — `BdecRecognize` sees only a
  `DdNode*` and has no access to names. Deferred, not designed away.
- **Exact match only.** A block that is "one-hot AND one extra cube" or a
  parity over a *subset* of its support matches nothing; there is no
  decomposition-during-recognition. That is by design — factoring is the job
  of phases 0–2; phase 4a only names what they produced.
- **No complement checks for ONEHOT/ATMOSTONE.** Only `PARITY` and the
  `EQ`/`NEQ` pair exploit `Cudd_Not`; `¬onehot` / `¬AMO` ("at least two set",
  etc.) tag as `NONE`. Cheap to add, but no SVA idiom was wanted for them.
- **ONEHOT is tested before ATMOSTONE, and builds AMO internally** —
  so classifying a true AMO block constructs the at-most-one template twice
  (`bdec_pattern.c:98-105`, `tmpl_onehot` calling `tmpl_atmostone` at
  `bdec_pattern.c:38`). At k ≤ 8 this is noise; worth knowing if the library
  ever grows a large-k caller.
- **AND-of-literals is intentionally unrecognized at k=2** (Lemma 3): the
  pipeline can never present one (constant peeling eats it), so standalone
  `BdecRecognize` callers should not expect a tag for `x ∧ y`
  (`t_pattern.c:26-29`).
- **Tags are not round-trip stable, emissions are.** Disk pattern strings are
  informational; reload re-derives tags from the BDDs (authoritative,
  `bdec_main.c:218-220,281`). `DEF` in particular cannot survive a round-trip
  (§3). One observable wrinkle: an in-process `BdecSvaEmit` on a fresh
  decompose result prints a `DEF` block as SOP, while the CLI `emit-sva` after
  reload could print the same block in template form if its Skolem function
  happens to coincide with a library relation (e.g. `PARITY`). The two outputs
  are semantically equivalent constraints over the same canonical BDD — only
  the surface syntax differs.
- **Recognition runs outside the time budget** (`bdec_decompose.c:38-40`),
  a deliberate asymmetry: the pipeline budget protects against exponential BDD
  blowup, which template construction over ≤ 8 variables cannot exhibit.
