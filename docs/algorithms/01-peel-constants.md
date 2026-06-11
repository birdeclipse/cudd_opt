# Phase 0a: Forced-Constant Peeling

**Code:** `BdecPeelConstants` — `src/bdec_peel.c:4-31`, declared in `src/bdec_peel.h:12`
**Unit test:** `tests/t_peel_const.c`
**Pattern tag:** `BDEC_PAT_CONST` (`src/bdec.h:13`)

## 1. Purpose

Forced-constant peeling is the first and cheapest stage of the phase-0 peel
fixpoint (`BdecPeelFixpoint`, `src/bdec_peel.c:228-245`), which itself is the
first stage of `Bdec_Decompose` (`src/bdec_decompose.c:19`). It finds every
support variable whose value is *implied* by the constraint BDD F — i.e. every
literal ℓ with F ⇒ ℓ — emits each such literal as a standalone single-variable
constraint tagged `BDEC_PAT_CONST`, and replaces F by its cofactor F|ℓ. Each
peel removes one variable from the problem exactly (no approximation), shrinks
the BDD that all subsequent, more expensive phases (equivalence peeling,
Skolem extraction, bi-decomposition) must process, and produces the most
readable possible SVA output: `assume property (x);` or
`assume property (!x);`.

## 2. Theory

Notation: variables x₁..xₙ; a *literal* ℓ is xᵢ or ¬xᵢ, with var(ℓ) its
variable. F|ℓ denotes the Shannon cofactor of F on ℓ (F with var(ℓ) fixed to
the value that satisfies ℓ). supp(F) is the support set. ⇒ is Boolean
implication (the pointwise order ≤ on functions), so F ⇒ ℓ ⟺ F ≤ ℓ.

**Definition (forced literal).** ℓ is forced by F iff F ⇒ ℓ, equivalently
F ∧ ¬ℓ ≡ 0. Write forced(F) for the set of literals forced by F.

**Claim 1 (detection).** `Cudd_bddLeq(dd, F, x)` returns true iff F ⇒ x.

*Proof.* `Cudd_bddLeq(f, g)` implements the test f ≤ g on the function
lattice, which is by definition f ⇒ g. It is a recursive containment check
that creates no result nodes — in particular it cannot fail with NULL, so
detection never needs an error path. The code tests the positive literal
first, then the complement (`src/bdec_peel.c:14-15`). Both can hold only if
F ≡ 0, which is unreachable here (a constant BDD has empty support, so the
per-variable loop body never runs on it). ∎

**Claim 2 (exactness identity).** If F ⇒ ℓ then F ≡ ℓ ∧ F|ℓ.

*Proof.* Shannon expansion on var(ℓ): F = (ℓ ∧ F|ℓ) ∨ (¬ℓ ∧ F|¬ℓ).
From F ∧ ¬ℓ ≡ 0 we get ¬ℓ ∧ F|¬ℓ ≡ 0. But F|¬ℓ does not depend on var(ℓ):
if F|¬ℓ had a satisfying assignment a, then a extended with ¬ℓ would satisfy
¬ℓ ∧ F|¬ℓ — contradiction. Hence F|¬ℓ ≡ 0 and F = ℓ ∧ F|ℓ. ∎

This is why the pass may *replace* F by F|ℓ after emitting ℓ: the pair
(ℓ, F|ℓ) loses no information. Note `Cudd_Cofactor` is the plain cofactor
operator, whose documented contract requires the second argument to be a
cube (it is *not* the constrain/generalized cofactor — that is
`Cudd_bddConstrain`/`Cudd_bddRestrict`; a non-cube second argument is an
error, not constrain semantics). For a cube — here a single literal — the
result is exactly the Shannon cofactor, so the identity applies verbatim to
what the code computes (`src/bdec_peel.c:17`).

**Claim 3 (running invariant).** After k peels of ℓ₁,…,ℓ_k with current BDD
F_k: ℓ₁ ∧ … ∧ ℓ_k ∧ F_k ≡ F₀.

*Proof.* Induction on k; the step is exactly Claim 2 applied to F_{k-1}. ∎

This invariant holds *after every individual peel*, including the last one
before an error return — see §6.

**Claim 4 (the forced set cannot grow).** If F ⇒ ℓ and F ≢ 0, then
forced(F|ℓ) = forced(F) ∖ {ℓ}, taken over the remaining variables.

*Proof.* By Claim 2 the models of F are exactly {a ∪ {ℓ} : a ⊨ F|ℓ} — a
bijection between models of F|ℓ (over V ∖ {var(ℓ)}) and models of F. Let m be
any literal with var(m) ≠ var(ℓ).
(⊇) If F ⇒ m and a ⊨ F|ℓ, then a ∪ {ℓ} ⊨ F ⇒ m; since m does not mention
var(ℓ), a ⊨ m. So F|ℓ ⇒ m.
(⊆) If F|ℓ ⇒ m, then F ≡ ℓ ∧ F|ℓ ⇒ F|ℓ ⇒ m.
Finally var(ℓ) ∉ supp(F|ℓ), and F|ℓ ≢ 0 (else F ≡ 0), so no literal of
var(ℓ) is forced by F|ℓ. ∎

**Corollary (single sweep suffices).** One left-to-right sweep over the
initial support detects *every* forced literal, in any order: peeling one
forced literal neither creates nor destroys the forcedness of the others.
Consequently the outer `while (changed)` sweep loop performs at most one
productive sweep plus one empty sweep that certifies the fixpoint (§3, §7).

**Claim 5 (termination).** supp(F|ℓ) = supp(F) ∖ {var(ℓ)} — the ⊆ direction
is generic to cofactoring; equality follows from Claim 2, since F ≡ ℓ ∧ F|ℓ
and conjunction with a satisfiable literal over a disjoint variable preserves
dependence on every other variable. So each peel strictly shrinks the
support by exactly one variable; the pass performs at most n peels total. ∎

## 3. Algorithm

`BdecPeelConstants(DdManager *dd, DdNode **F, BdecResult *r)`
(`src/bdec_peel.c:4-31`):

```
count := 0
repeat                                          # sweep loop, line 6
    changed := false
    sup := Cudd_SupportIndices(dd, *F)          # lines 8-10; -1 on memout
    for each index i in sup:                    # line 11
        x := Cudd_bddIthVar(dd, sup[i])
        if      Cudd_bddLeq(*F, x):   lit := x        # F ⇒ x,  line 14
        else if Cudd_bddLeq(*F, ¬x):  lit := ¬x       # F ⇒ ¬x, line 15
        else continue
        nf := Cudd_Cofactor(*F, lit)            # F|lit, line 17; NULL → -1
        Bdec_ResultAdd(r, lit, phase=0)         # line 20; -1 on realloc fail
        tag last constraint BDEC_PAT_CONST      # line 23
        deref *F; *F := nf                      # lines 24-25
        count++; changed := true                # line 26
until not changed
return count                                    # line 30
```

Walkthrough, matching the implementation:

1. **Support enumeration** (`Cudd_SupportIndices`, `src/bdec_peel.c:9`).
   Returns the sorted variable indices of the current `*F`. For a constant
   BDD (F ≡ 1 or F ≡ 0) it returns 0 with a NULL array, so the pass is a
   no-op on constants. A negative return (CUDD memout) aborts with −1.
2. **Per-variable containment test** (`src/bdec_peel.c:12-16`). For each
   support index, two `Cudd_bddLeq` calls check F ⇒ x then F ⇒ ¬x
   (Claim 1). No hit → next variable.
3. **Cofactor reduction** (`src/bdec_peel.c:17-19`). On a hit, compute
   `nf = Cudd_Cofactor(dd, *F, lit)` = F|lit and reference it. By Claim 2
   this is an exact replacement.
4. **Emit constraint** (`src/bdec_peel.c:20-23`). `Bdec_ResultAdd(r, lit, 0)`
   appends the literal BDD itself (the projection-variable node or its
   complement) as a constraint with source phase 0; `Bdec_ResultAdd` takes
   its own reference (`src/bdec_result.c:36`) and clears `r->exact`
   (`src/bdec_result.c:41`). The pattern field of the just-added constraint
   is then set to `BDEC_PAT_CONST`.
5. **Swap** (`src/bdec_peel.c:24-25`). The old `*F` is recursively
   dereferenced and replaced by the referenced cofactor — the caller-visible
   contract "old *F deref'd, new *F ref'd" from `src/bdec_peel.h:9-11`.
6. **Sweep loop** (`src/bdec_peel.c:6, 26-29`). Any peel sets `changed`, and
   after the inner loop finishes the whole sweep restarts on a fresh support
   array. Note the inner loop deliberately *continues over the stale* `sup`
   array after a peel: by Claim 4 the remaining entries are still exactly
   the right candidates (and by Claim 5 a peel removes only var(ℓ) itself
   from the support — whose entry is already behind the loop cursor — so no
   remaining entry is ever actually outside the current support). The
   restart sweep then necessarily finds nothing (Corollary to Claim 4) and
   terminates the loop.

The return value is the number of literals peeled, or −1 on CUDD failure
(§6). Within the phase-0 fixpoint, this pass runs *first* in every round
(`src/bdec_peel.c:235`), before equivalence and determined-variable peeling.

### The `BDEC_PAT_CONST` tag

Per the contract in `src/bdec.h:36-39`, a pattern tag identifies the pattern
*class only*; the orientation/polarity (here: which literal, positive or
negative) is never stored separately — it must be re-derived from the
constraint BDD itself. Consumers honor this:

- The SVA emitter routes `BDEC_PAT_CONST` to the orientation-safe
  sum-of-products printer (`src/bdec_sva.c:155-156`), which prints `x` or
  `!x` from the BDD's actual polarity.
- The standalone recognizer classifies any constraint with support size 1 as
  `BDEC_PAT_CONST` (`src/bdec_pattern.c:59`) — sound because a non-constant
  function of one variable is necessarily x or ¬x.

## 4. Worked example

From `tests/t_peel_const.c:8-20`. Over variables a = x₀, b = x₁, c = x₂:

```
F = a ∧ ¬b ∧ (b ∨ c)
```

BDD canonicity does the "propagation" up front: ¬b ∧ (b ∨ c) ≡ ¬b ∧ c, so
the BDD handed to the pass is already the cube a ∧ ¬b ∧ c. The test comment
"forces a=1, b=0, then c=1" describes the *logical* entailment chain; in the
canonical BDD all three literals are forced simultaneously, and no
unit-propagation machinery is needed — `Cudd_bddLeq` sees each one directly.

Sweep 1, support = {0, 1, 2}:

| i | var | F ⇒ x? | F ⇒ ¬x? | peel | F after peel |
|---|-----|--------|---------|------|--------------|
| 0 | a | yes | — | emit `a` (CONST) | ¬b ∧ c |
| 1 | b | no | yes | emit `¬b` (CONST) | c |
| 2 | c | yes | — | emit `c` (CONST) | 1 |

Sweep 2: `Cudd_SupportIndices(dd, 1)` returns 0 → no candidates → `changed`
stays 0 → loop exits. Return value 3.

The test then asserts exactly what the theory promises:
`k == 3`; `F == Cudd_ReadOne(dd)` (fully consumed); every emitted constraint
carries `BDEC_PAT_CONST`; and `Bdec_Verify(r, F0) == 1`, i.e. the re-conjoined
a ∧ ¬b ∧ c is *pointer-equal* to the original BDD (Claim 3 with F_k = 1).
The end-to-end test `tests/t_decompose.c:63` likewise checks that a pipeline
run over a constraint containing a forced literal yields at least one
CONST-tagged block.

## 5. Complexity & cost guards

Let |F| be the node count of the current BDD and n = |supp(F)|.

- `Cudd_SupportIndices`: O(|F|) per sweep, plus O(n log n) for the sort.
- `Cudd_bddLeq(F, lit)`: worst case O(|F|·|lit|); the literal BDD has one
  internal node, so effectively O(|F|), memoized in the CUDD cache, and it
  allocates **no** result nodes. Up to 2 calls per support variable.
- `Cudd_Cofactor(F, lit)`: O(|F|) for a cube argument; the result never has
  more nodes than F, so the BDD shrinks (or stays equal) at every peel —
  there is no intermediate blowup anywhere in this pass.
- Sweep cost: O(n·|F|). By the Corollary to Claim 4 the loop runs at most
  one productive sweep plus one empty certification sweep, so the whole pass
  is O(n·|F|) — even though the loop structure alone would only bound it by
  n + 1 sweeps, i.e. O(n²·|F|), if the lemma did not hold.

**Cost guards: there are none local to this pass, deliberately.** It has no
candidate cap, no minterm-count signatures (those belong to the O(n²)
equivalence pass, `src/bdec_peel.c:87-99`), and no support-size gate — a
CONST constraint has support exactly 1, which trivially satisfies any
`max_support` (default 8, `src/bdec_result.c:5`), so no gating is needed.
The only budget that reaches this code is the whole-pipeline CUDD time limit:
`Bdec_Decompose` arms `Cudd_SetTimeLimit(dd, opt->timeout_ms)` when
`timeout_ms` is nonzero (`src/bdec_decompose.c:12-13`; default 0 = off,
`src/bdec_result.c:9`). CUDD enforces the time limit only in its
node-allocation paths, so on expiry `Cudd_Cofactor` returns NULL;
`Cudd_SupportIndices` performs no time-limit check — its only negative
return is CUDD_OUT_OF_MEM when its plain int-array allocation fails. A
timeout therefore reaches this pass only through the `Cudd_Cofactor` call,
and either failure is converted into the pass's −1 contract.

## 6. Failure handling & fallbacks

The header contract (`src/bdec_peel.h:9-11`): *"Returns #peeled, -1 on CUDD
failure (in which case \*F is unchanged for the failing step)."* The three
failure points and their cleanup:

| Site | Failure | Action (`src/bdec_peel.c`) |
|------|---------|----------------------------|
| `Cudd_SupportIndices` returns < 0 | memout (no time-limit check in this call) | return −1 (line 10). CUDD sets the output array to NULL on this path, so there is nothing to free. |
| `Cudd_Cofactor` returns NULL | memout/timeout | `free(sup)`, return −1 (line 18). `*F` untouched for this step. |
| `Bdec_ResultAdd` returns −1 | realloc failure | deref the already-computed cofactor, `free(sup)`, return −1 (lines 20-22). `*F` untouched for this step. |

"Unchanged for the failing **step**" is the precise wording: peels completed
earlier in the same call have already updated `*F` and appended constraints,
and stay that way. This is still sound — Claim 3 holds after every step, so
even a partially-completed run satisfies (∧ emitted lits) ∧ *F ≡ F_original.

What the caller does with −1: `Bdec_Decompose` (`src/bdec_decompose.c:18-36`)
treats any negative return from the peel fixpoint as unrecoverable, drops
*all* partial constraints, and sets the residual to the *original* F via
`Bdec_ResultSetResidual(r, F)`. The result is then trivially exact —
worst case is zero decomposition, never a wrong one. The comment at
`src/bdec_decompose.c:27-31` acknowledges that this full reset is stronger
than necessary (the partial peel result is provably exact by Claim 3) but
keeps the cold failure path simple over clever.

Two further safety properties:

- `Bdec_ResultAdd` clears `r->exact` on every append
  (`src/bdec_result.c:41`), so nothing this pass does can leave a stale
  exactness flag; `Bdec_Verify` must re-establish it by re-conjoining and
  pointer-comparing against the original F (`src/bdec_result.c:74-80`).
- Reference discipline is airtight in all paths: the unit test ends with
  `Cudd_CheckZeroRef(dd) == 0` (`tests/t_peel_const.c:24`).

## 7. Limitations & design notes

- **Unit consequences only.** The pass finds single-literal implications.
  Forced relations between variables (x↔y, x⊕y), determined variables
  (x ↔ g(Y)), and weaker implied clauses are out of scope here by design —
  the first two are phases 0b/0c in the same file, the rest fall to later
  phases or residual.
- **The sweep loop is one sweep too defensive — provably.** By Claim 4 the
  forced set cannot grow after a peel, so the second iteration of
  `while (changed)` can never find anything; it exists purely as a
  structural fixpoint guard, making the code's termination/completeness
  argument independent of the lemma at the cost of one O(n·|F|) clean sweep.
- **Stale support iteration.** Within a sweep the inner loop keeps walking
  the support array computed before any peel. For this pass the staleness is
  provably vacuous: by Claim 5 a forced-literal peel removes exactly var(ℓ)
  and no other variable from supp(F), and var(ℓ)'s own index is never
  revisited, so every entry the loop still tests lies inside the current
  support. Even if a stale entry could occur, the test would be a guaranteed
  miss (a variable outside the support is forced only by F ≡ 0, impossible
  here), wasting only `Cudd_bddLeq` calls.
- **The fixpoint rerun is (mathematically) vacuous for constants.** The
  comment at `src/bdec_peel.c:230-231` justifies the outer
  `BdecPeelFixpoint` loop with "A determined peel can expose new constants."
  The model-projection argument of Claim 4 extends to the other two peels:
  substitution y≔x (or y≔¬x) under F ⇒ x↔y, and replacement F ≔ ∃x.F under
  determinedness, both induce model bijections/projections that preserve
  every implied formula over the remaining variables — so no peel of any
  phase-0 kind can create a *new* forced literal. The reruns of
  `BdecPeelConstants` in later fixpoint rounds are therefore expected to
  return 0 always. The loop is cheap insurance (one support scan plus 2n
  containment tests per round) and is kept; this discrepancy between the
  in-code comment and the math is a known quirk, not a soundness issue.
- **Unsatisfiable F is not detected.** F ≡ 0 has empty support, so the pass
  peels nothing and returns 0; semantically *every* literal is forced by an
  unsatisfiable constraint, but emitting them would be useless. The zero BDD
  flows unchanged to later phases. Symmetrically F ≡ 1 returns 0 immediately.
- **Polarity is intentionally not stored.** Only the class tag
  `BDEC_PAT_CONST` is recorded; downstream consumers re-derive the literal's
  sign from the constraint BDD (`src/bdec.h:36-39`, `src/bdec_sva.c:155`).
  This keeps the tag immune to any future transformation of the constraint
  BDD.
