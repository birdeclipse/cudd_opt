# Phase 0c: Determined-Variable Peeling (Skolem Extraction)

Source: `src/bdec_peel.c` — `PeelTryDetermined` (lines 121–151), `BdecPeelDetermined`
(lines 153–226), `BdecPeelFixpoint` (lines 228–245).
Contract: `src/bdec_peel.h`. Test: `tests/t_peel_skolem.c`.
Design context: `docs/superpowers/specs/2026-06-10-bdd-relational-decomposition-design.md` §4, Phase 0 step 3.

## 1. Purpose

Phase 0 ("peeling") strips cheap, exact structure off the constraint BDD `F` before
the expensive decomposition phases run. This pass — the third and most powerful of
the three peel rules — finds support variables that are *functionally determined*
by `F`: variables `x` for which every satisfying assignment of the remaining
variables forces a unique value of `x`. Each such variable is peeled off as a
definitional constraint `x ≡ g(Y)` (a Skolem function for `x`), and `F` is replaced
by its projection `∃x.F`, which has strictly smaller support. The win is that the
active BDD that phases 1–2 must partition shrinks by one variable per peel. The
emitted constraint is tagged with a named pattern (`BDEC_PAT_DEF`), but the SVA
emitter has no dedicated rendering for it: in `emit_expr` (`src/bdec_sva.c:130–158`)
only EQ, NEQ, ONEHOT, ATMOSTONE, and PARITY have dedicated forms; DEF falls into
the default case — the comment at line 155 reads
`/* CONST / IMPL / DEF / NONE: orientation-safe SOP */` — and is emitted as a flat
SOP cube expression, not as a definition (no `x == g` form). The tag currently buys
nothing at SVA-emission time. The transformation is exact — the
conjunction of the emitted constraint and the reduced `F` is pointer-identical to
the original `F` — so it never costs precision, only time.

## 2. Theory

Notation: `F(x, Y)` is a BDD over variable `x` and remaining variables `Y`. Write
the cofactors `f₁ = F|x=1`, `f₀ = F|x=0`, and the **care set** `C = ∃x.F = f₁ ∨ f₀`
(the set of `Y`-assignments under which `F` is satisfiable at all). Shannon
expansion: `F = (x ∧ f₁) ∨ (¬x ∧ f₀)`.

**Definition (functional determinedness).** `x` is determined by `F` iff

```
f₀ ∧ f₁ = 0
```

i.e. no assignment of `Y` admits both values of `x`.

**Claim 1 (determinedness ⟹ unique witness).** If `f₀ ∧ f₁ = 0`, then for every
`Y` with `C(Y) = 1` exactly one value of `x` satisfies `F`.
*Proof.* `C(Y) = 1` means `f₀(Y) ∨ f₁(Y) = 1`, so at least one cofactor accepts;
`f₀ ∧ f₁ = 0` means not both. Hence exactly one. ∎

A corollary used repeatedly below: **on the care set, `f₁ = ¬f₀`** (they partition
`C`), so any function pinched between them is uniquely fixed there and completely
free elsewhere.

**Claim 2 (the Skolem interval).** Assume determinedness. For any `g(Y)`:

```
f₁ ⇒ g  and  g ⇒ ¬f₀     ⟺     g ∧ C = f₁ ∧ C
```

*Proof.* (⟹) On `C`, `f₁ = ¬f₀` by the corollary; `g` is sandwiched between two
functions that coincide there, so `g = f₁` on `C`.
(⟸) Where `f₁ = 1`: then `C = 1`, so `g = f₁ = 1`; hence `f₁ ⇒ g`. Where `f₀ = 1`:
then `C = 1` and `f₁ = 0` (determinedness), so `g = f₁ = 0`; hence `g ⇒ ¬f₀`. ∎

So the interval `[f₁, ¬f₀]` is exactly the set of functions that agree with `f₁` on
the care set — every member is a valid Skolem function for `x`, and they differ only
on don't-care inputs.

**Claim 3 (exactness of the peel).** Assume determinedness, and let
`g ∈ [f₁, ¬f₀]`. Then

```
F  ≡  (∃x.F) ∧ (x ≡ g)
```

*Proof.* RHS `= C ∧ (x ≡ g) = (x ∧ g ∧ C) ∨ (¬x ∧ ¬g ∧ C)`.
By Claim 2, `g ∧ C = f₁ ∧ C = f₁` (since `f₁ ⊆ C`).
On `C`, `¬g = ¬f₁ = f₀`, so `¬g ∧ C = f₀ ∧ C = f₀` (since `f₀ ⊆ C`).
RHS `= (x ∧ f₁) ∨ (¬x ∧ f₀) = F` by Shannon expansion. ∎

**Claim 4 (why LICompaction is sound here, and why off-care values are
irrelevant).** `Cudd_bddLICompaction(dd, f₁, C)` implements safe BDD minimization
(Hong–Beerel style leaf-identifying compaction): it returns a function `g` that
agrees with `f₁` wherever `C = 1`, with `|g| ≤ |f₁|` guaranteed (never larger).
By Claim 2 the agreement property alone places `g` in `[f₁, ¬f₀]`, so Claim 3
applies *regardless of what values `g` takes off the care set*. Off-care behavior
affects only `g`'s BDD size and support — that freedom is precisely what compaction
exploits to shrink `g`. Exactness can therefore never be compromised by the
minimization, only improved in cost. ∎

**Invariant.** Each peel step preserves
`(⋀ emitted constraints) ∧ F_current ≡ F_original`: the step replaces
`F_current` by `∃x.F_current` while appending `x ≡ g`, and Claim 3 says the
conjunction of the two equals the old `F_current`. By induction the invariant holds
across the whole pass and across the fixpoint driver. `Bdec_Verify`
(`src/bdec_result.c:74`) checks it mechanically by re-conjoining and
pointer-comparing.

## 3. Algorithm

### 3.1 Candidate test — `PeelTryDetermined` (src/bdec_peel.c:121–151)

For support variable index `xi`:

1. `f₁ = Cudd_Cofactor(dd, F, x)` and `f₀ = Cudd_Cofactor(dd, F, ¬x)` — exact
   cofactors, not `Cudd_bddRestrict` approximations (lines 124–129).
2. `both = Cudd_bddAnd(dd, f₁, f₀)`; determinedness is the pointer compare
   `both == Cudd_ReadLogicZero(dd)` (line 136) — O(1), no traversal.
3. Not determined → return 0. Determined → compute
   `care = Cudd_bddOr(dd, f₁, f₀) = ∃x.F` (line 142) and hand back referenced
   `f₁` and `care`. Return 1.

The expensive Skolem compaction is deliberately **not** done here; it is deferred to
the caller, which runs it once per round on the winning candidate only (comment,
lines 118–120).

### 3.2 Peel loop — `BdecPeelDetermined` (src/bdec_peel.c:153–226)

```
count = 0
repeat
    sup = support indices of F                     # Cudd_SupportIndices, line 158
    best = none
    for each xi in sup:                            # lines 168–192
        if PeelTryDetermined(F, xi) hit:
            sz = |support(care)|                   # Cudd_SupportSize, line 180
            keep (xi, f₁, care) iff sz < best.sz   # smallest care support wins
    if no candidate: stop                          # fixpoint, line 194
    g    = Cudd_bddLICompaction(f₁_best, care_best)    # line 195, once per round
    defc = x_best ≡ g                              # Cudd_bddXnor, line 204
    append defc to result, tag BDEC_PAT_DEF        # lines 214–219, phase = 0
    F := care_best                                 # = ∃x.F, line 222
    count++
return count
```

Key implementation choices, in the order they appear:

- **Care-support proxy selection (lines 160–165, comment).** Candidates are ranked
  by `Cudd_SupportSize(dd, care)`, *not* by the support of the compacted Skolem
  function. The care support is a cheap proxy for the Skolem's support: `g` is
  produced from `f₁` and `care`, both of whose supports are subsets of
  `support(F) \ {x}`, and a small projection tends to admit a small definition.
  The original implementation (commit `c6e1725`) ran `Cudd_bddLICompaction` inside
  `PeelTryDetermined` for *every* candidate and ranked by `Cudd_SupportSize(dd, g)`
  — O(n) compactions per round, O(n²) over a full peel of n variables. Commit
  `366dcf3` ("perf: single LICompaction per peel round via care-support proxy")
  moved compaction to the caller: now exactly **one LICompaction per round, O(n)
  total**, at the price of a heuristic rather than exact ranking (see §7).
- **One peel per round, then full rescan.** Peeling `x` changes `F`, which changes
  the determinedness (and the best Skolem) of every remaining variable — e.g. two
  mutually-determined variables must not both be peeled against the *old* `F`.
  Restarting the scan after each peel keeps the reasoning simple and correct.
- **`max_support` exemption (comment, lines 212–213).** The DEF constraint's
  support is `{x} ∪ support(g)` and may exceed the `max_support` leaf bound
  (default 8, `Bdec_DefaultOptions`, `src/bdec_result.c:5`). It is added anyway:
  the leaf-acceptance bound is enforced only in the bi-decomposition phase
  (`src/bdec_bidec.c:39`). Rationale: the peel is exact and cheap, and each one
  removes a variable from the active `F` — the pipeline's real bottleneck —
  whereas re-running the test later cannot get cheaper. Downstream consumers must
  therefore tolerate wide `BDEC_PAT_DEF` constraints.
- **Result bookkeeping.** `Bdec_ResultAdd` takes its own reference (so the local
  `defc` ref is dropped at line 220); the pattern tag is set post-add (line 219)
  because `Bdec_ResultAdd` initializes it to `BDEC_PAT_NONE`. The `phase` argument
  is `0` — phase 0 of the pipeline.

### 3.3 Fixpoint driver — `BdecPeelFixpoint` (src/bdec_peel.c:228–245)

```
total = 0
loop:
    ch  = BdecPeelConstants(F)        # forced literals      (lines 4–31)
    ch += BdecPeelEquivalences(F)     # forced x≡y / x⊕y     (lines 78–112)
    ch += BdecPeelDetermined(F)       # this pass
    if ch == 0: break
    total += ch
```

The ordering is deliberate. The code comment (lines 229–231) documents only the
second and third points below — equivalences-before-determined and the outer loop;
the constants-before-everything rationale is this document's own elaboration, not
part of the cited comment:

- **Constants before everything.** A forced literal `x` is, formally, a determined
  variable with constant Skolem function `g ∈ {0, 1}`. Running the constant pass
  first emits it as a one-variable `BDEC_PAT_CONST` constraint instead of a
  degenerate `BDEC_PAT_DEF` (`x ≡ 1`), and a `Cudd_bddLeq` test against a literal
  is far cheaper than two cofactors plus an AND.
- **Equivalences before determined.** If `F ⇒ (x ≡ y)`, both `x` and `y` are
  functionally determined, and the determined pass would burn a LICompaction to
  emit `x ≡ g`, with `g` typically compacting to the single literal `y` (not
  guaranteed: `Cudd_bddLICompaction` only ensures agreement with `f₁` on the care
  set and `|g| ≤ |f₁|`, not minimality — `g` must equal `y` only on the care set)
  — a degenerate, more expensive Skolem definition either way. The equivalence
  pass catches the pair with a signature-pruned
  `Cudd_bddLeq` test, emits the cleaner `BDEC_PAT_EQ`/`BDEC_PAT_NEQ` tag (which
  the SVA emitter renders idiomatically), and eliminates `y` by substitution
  (`Cudd_bddCompose`) rather than quantification.
- **Outer loop until no rule fires.** A determined peel replaces `F` by `∃x.F`,
  which can expose new forced constants or equivalences that were previously
  masked (and vice versa), so the driver iterates the cascade to a global
  fixpoint. Termination is guaranteed: every successful peel removes at least one
  variable from `support(F)`, which is finite.

The pipeline driver `Bdec_Decompose` (`src/bdec_decompose.c:19`) calls
`BdecPeelFixpoint` once, before bi-decomposition.

## 4. Worked example

Both examples are the actual test cases in `tests/t_peel_skolem.c`.

### 4.1 Skolem extraction (`t_peel_skolem.c:9–29`)

Variables `a = idx 0`, `b = 1`, `z = 2`, `w = 3`;

```
F = (z ≡ (a ∧ b)) ∧ (a ∨ b ∨ w)
```

`z` is defined by `a, b`; `w` is constrained but not determined. The candidate scan
in the first round:

| var | f₁ = F\|v=1            | f₀ = F\|v=0          | f₁ ∧ f₀         | determined? |
|-----|------------------------|----------------------|------------------|-------------|
| a   | z ≡ b                  | ¬z ∧ (b ∨ w)         | ¬z ∧ ¬b ∧ w      | no |
| b   | z ≡ a                  | ¬z ∧ (a ∨ w)         | ¬z ∧ ¬a ∧ w      | no |
| z   | a ∧ b                  | ¬(a ∧ b) ∧ (a∨b∨w)   | 0                | **yes** |
| w   | z ≡ (a ∧ b)            | (z ≡ (a∧b)) ∧ (a∨b)  | (z≡(a∧b)) ∧ (a∨b)| no |

Only `z` survives; its care set is
`C = (a ∧ b) ∨ (¬(a ∧ b) ∧ (a∨b∨w)) = a ∨ b ∨ w = ∃z.F`, with support size 3
(no contest, but it would win any tie-break on care support). The Skolem interval
is `[a ∧ b, (a ∧ b) ∨ ¬(a∨b∨w)]` — off the care set (`a = b = 0, w = 0`) the value
of `g` is free. `Cudd_bddLICompaction(a ∧ b, a∨b∨w)` returns `g = a ∧ b` (already
minimal; compaction never enlarges). The pass emits

```
defc = z ≡ (a ∧ b)        tagged BDEC_PAT_DEF
F   := a ∨ b ∨ w
```

The rescan over `{a, b, w}` finds no determined variable (e.g. for `a`:
`f₁ = 1`, `f₀ = b ∨ w`, product `≠ 0`), so `BdecPeelDetermined` returns 1. The test
asserts exactly that: one constraint, `BDEC_PAT_DEF`, `z` (index 2) absent from the
reduced support, and `Bdec_Verify` confirming
`(z ≡ (a∧b)) ∧ (a∨b∨w) == F` by pointer equality.

### 4.2 Fixpoint driver (`t_peel_skolem.c:34–50`)

```
F2 = a ∧ (b ≡ a) ∧ (z ≡ b)
```

The test comment reads "a forced, then the chain collapses" — but note what
actually happens: BDDs are canonical, so the BDD handed to the driver *is* the cube
`a ∧ b ∧ z`. The syntactic chain never existed at the BDD level. Consequently
`BdecPeelConstants` alone peels all three variables as `BDEC_PAT_CONST` literals in
its first sweep; the equivalence and determined passes never fire, and the second
driver iteration sees `ch == 0`. Result: `k2 == 3`, three constraints,
`F2 == Cudd_ReadOne(dd)`, verification exact. The example demonstrates that the
peel rules operate on the semantic function, not on formula structure — and that
the constants-first ordering converts what could have been three degenerate Skolem
definitions into three one-literal constraints.

## 5. Complexity & cost guards

Let `n = |support(F)|` and `|F|` the BDD node count.

- **Per candidate test**: two single-literal cofactors, O(|F|) each, plus one
  conjunction, O(|f₁|·|f₀|) worst case, plus (on hit) one disjunction and an O(|C|)
  support count. The determinedness decision itself is a free pointer compare.
- **Per round**: ≤ n candidate tests + exactly **one** `Cudd_bddLICompaction`
  (O(|f₁|·|C|)-ish) + one `Cudd_bddXnor`.
- **Per pass**: each round peels exactly one variable, so ≤ n rounds →
  O(n²) determinedness tests but only **O(n) compactions total**. The superseded
  implementation compacted every candidate of every round: O(n²) compactions —
  the dominant cost at the design scale of 100–1k support variables
  (spec §1, "Scale target"). CUDD's computed table absorbs much of the rescan
  redundancy in practice, since most cofactors are unchanged between rounds.
- **Caps and budgets actually present in the code**: none inside `bdec_peel.c`.
  There is no node budget, no per-phase timeout, and no candidate cap. The two
  guards that apply are structural (winner-only compaction, above) and global: the
  whole-pipeline CUDD time limit `Cudd_SetTimeLimit(dd, timeout_ms)` installed by
  `Bdec_Decompose` (`src/bdec_decompose.c:12–13`, default off, `timeout_ms = 0`),
  which makes any CUDD operation return NULL and routes the pass into the −1 path
  below.
- **`max_support` is deliberately *not* a guard here** (default 8): phase-0 DEF
  constraints bypass the leaf bound (lines 212–213; enforced only at
  `src/bdec_bidec.c:39`) because an exact peel that shrinks the active `F` is worth
  a wide constraint.

## 6. Failure handling & fallbacks

**The −1 contract** (`src/bdec_peel.h:9–11`): each peel function returns the number
of constraints peeled, or −1 on CUDD failure (NULL return from any operator —
memory-out or time-limit expiry), with ***F* unchanged for the failing step**.
Specifically:

- `PeelTryDetermined` stores nothing on −1; every intermediate (`f₁`, `f₀`,
  `both`, `care`) is dereferenced on its own error path (lines 125–146).
- `BdecPeelDetermined` releases the current best candidate before propagating −1
  from the scan (lines 171–178), and releases `best_f1`/`best_care`/`g`/`defc` on
  each later failure point (lines 196–218). No references leak;
  `tests/t_peel_skolem.c:54` ends with `Cudd_CheckZeroRef(dd) == 0`.
- A −1 after *some* successful peels is still a consistent state: `*F` holds the
  last successfully reduced BDD, `r` holds the constraints peeled so far, and the
  invariant `(⋀ r) ∧ *F ≡ F_original` still holds because the failing step mutated
  nothing.

**Caller policy** (`Bdec_Decompose`, `src/bdec_decompose.c:18–36`): any −1 from
`BdecPeelFixpoint` sets `failed`, which drops *all* partial constraints and resets
the result to `{residual: F_original}`. The in-code comment acknowledges this is
stricter than necessary — the partial peel result is provably still exact — but
the whole-F reset is "trivially provable and the failure path is cold". The
exactness contract from the design spec §6 is thus kept in the worst case by
returning zero decomposition rather than an unverified one. `Bdec_Verify` runs
unconditionally at the end and is what actually sets `r->exact`.

What lands in residual in the *success* case: nothing from this pass. The reduced
`F` flows on to bi-decomposition; whatever that phase cannot split becomes the
residual. The peel itself never produces residual content.

## 7. Limitations & design notes

- **LICompaction minimizes node count, not support.** The design spec (§4, phase 0
  step 3) states the objective as "minimizing g's **support**, not just node
  count", but `Cudd_bddLICompaction` guarantees only `|g| ≤ |f₁|` with agreement on
  the care set. Small support is a common side effect, not a guarantee. A
  dedicated support-minimizing Skolem chooser (e.g. iterating
  `Cudd_bddExistAbstract` over candidate variables of `f₁` while staying inside
  the interval) is a deferred upgrade.
- **The care-support proxy can mis-rank.** `support(care)` upper-bounds the
  variables the *reduced F* mentions, not the variables the *Skolem* needs; a
  candidate with wide care support can still admit a tiny `g` (the worked example
  itself: `|support(C)| = 3` but `|support(g)| = 2`). The trade was made knowingly
  in commit `366dcf3` to buy O(n) compactions; the ranking only affects *which*
  determined variable is peeled first, never correctness.
- **Greedy, order-sensitive, no backtracking.** When several variables are
  mutually determined, the first winner consumes the others' definitional role;
  different peel orders yield different (all exact) constraint sets. There is no
  search over peel orders.
- **Wide and large DEF constraints are unbounded.** `g` has no size cap; for a
  pathological `F`, `x ≡ g` can be nearly as large as `F` itself, merely relocated
  from the residual into a constraint. Downstream phases (pattern recognition,
  SVA emission via the disjoint-cube SOP fallback — `BdecSopPrint`,
  `src/bdec_sva.c:27–69`, which enumerates the BDD's disjoint path cubes via
  `Cudd_FirstCube`/`Cudd_NextCube`, not an ISOP computation) must cope.
- **Full rescan per round.** The pass recomputes all cofactors each round rather
  than incrementally maintaining candidate state. Acceptable because CUDD's
  computed table caches repeated subproblems, but it is O(n) redundant top-level
  calls per peel.
- **Equivalence-pass signature caveat propagates here.** The equivalence pass
  prunes pairs with minterm-count signatures that the code comments call "dyadic,
  exact in double" (`src/bdec_peel.c:87–89`). That holds while counts fit a 53-bit
  mantissa; at the spec's 100–1k variable scale, rounding can make truly-equal
  signatures compare unequal, silently skipping the containment test. The missed
  `x ≡ y` then surfaces in *this* pass as a degenerate one-literal Skolem
  definition — correctness preserved, pattern quality and cost degraded.
- **Stylistic quirk**: when no candidate exists, line 194 reaches `continue` with
  `changed == 0`, exiting the `while` on re-test. It reads like a loop
  continuation but is the pass's fixpoint exit.
- **Determinedness is exact by construction.** The pass uses true cofactors and a
  pointer compare against logical zero — there is no approximation anywhere in the
  hit test, so a reported peel is never speculative and never needs verification
  beyond the final `Bdec_Verify`.
