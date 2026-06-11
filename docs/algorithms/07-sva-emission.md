# Phase 4b: SVA Assumption Emission

Sources: `src/bdec_sva.c`, `src/bdec_sva.h`. Tests: `tests/t_sva.c`,
`tests/golden/expected.sva` (end-to-end via `bdec emit-sva`,
`src/cli/bdec_main.c:366-411`). Upstream: pattern tags from
`src/bdec_pattern.c` (Phase 4a), constraint list type from `src/bdec.h`.

## 1. Purpose

This is the last stage of the pipeline: it turns a finished decomposition —
a `BdecResult` holding referenced constraint BDDs `C₁ … Cₙ`, their pattern
tags, and an optional residual BDD `R` — into a list of SystemVerilog
`assume property (...);` lines (`BdecSvaEmit`, `bdec_sva.c:160-175`). The
pipeline's product guarantee is exactness, `C₁ ∧ … ∧ Cₙ ∧ R ≡ F`; the
emitter's sole job is to render each conjunct as a SystemVerilog boolean
expression that denotes *exactly* the same function, so that the printed
assumption set remains an exact replacement for the original constraint
BDD `F`. Tagged constraints get readable structured forms (`==`, `!=`,
`$onehot`, `$onehot0`, reduction XOR); everything else gets a
sum-of-products derived from BDD path cubes. When an exact rendering would
exceed the cube budget, the emitter refuses and returns `-1` rather than
approximate.

## 2. Theory

Notation: `F` is the original constraint over variables `X`; the
decomposition produced constraints `Cᵢ` and residual `R` with the invariant

    C₁ ∧ C₂ ∧ … ∧ Cₙ ∧ R ≡ F.

The emitter prints one expression `eᵢ` per `Cᵢ` (and `e_R` for `R`).

**Emission invariant (rendering exactness).** Every emitted expression
must satisfy `eᵢ ≡ Cᵢ`. Equivalence, not implication, in *both*
directions.

**Claim 1 (assumption-set fidelity).** If `eᵢ ≡ Cᵢ` for all `i`, the
emitted assumption set constrains the environment to exactly `F`.
*Proof.* SVA assumptions conjoin: the verifier restricts to traces
satisfying `⋀ᵢ eᵢ ∧ e_R`. By rendering exactness this equals
`⋀ᵢ Cᵢ ∧ R`, which by the pipeline invariant equals `F`. No legal-under-`F`
behavior is excluded (no over-constraint, no masked bugs) and no
`F`-forbidden behavior is admitted (no spurious counterexamples). ∎

**Claim 2 (BDD path cubes form a disjoint exact cover).** For a BDD `f`,
let `Paths₁(f)` be the root-to-⊤ paths enumerated by
`Cudd_FirstCube`/`Cudd_NextCube` (complement arcs already folded in), and
`cube(π)` the conjunction of the literals tested along `π` (variables
skipped by a path are don't-cares). Then `⋁_π cube(π) ≡ f` and
`cube(π₁) ∧ cube(π₂) ≡ ⊥` for distinct `π₁ ≠ π₂`.
*Proof.* Exactness is BDD semantics: by induction on the diagram,
`f = (¬v ∧ f|_{v=0}) ∨ (v ∧ f|_{v=1})` at each node (Shannon expansion),
so the disjunction of all 1-path cubes is `f`. Disjointness: two distinct
paths from the same root share a prefix and diverge at some node labeled
`v`, one taking the then-edge (contributing literal `v`) and the other the
else-edge (literal `¬v`); hence `cube(π₁) ∧ cube(π₂) ⇒ v ∧ ¬v ≡ ⊥`. ∎

This is why `BdecSopPrint` needs no ISOP/ZDD machinery: enumeration alone
yields an exact, disjoint SOP. The price is that the cover is generally
*not* minimal (see §4 and §7).

**Claim 3 (parity polarity from one evaluation).** If a constraint carries
`BDEC_PAT_PARITY`, the recognizer guaranteed `f = t` or `f = ¬t` by
pointer comparison, where `t = x₁ ⊕ … ⊕ x_k` over `f`'s support
(`bdec_pattern.c:93-97`); the tag records only the class, not the sign
(`bdec.h:36-39`). Since `t(0,…,0) = 0 ⊕ … ⊕ 0 = 0`:

    f(0⃗) = 1  ⟺  f = ¬t  ⟺  f ≡ "an even number of x₁…x_k are 1"
    f(0⃗) = 0  ⟺  f = t   ⟺  f ≡ "an odd number of x₁…x_k are 1"

*Proof.* `f ∈ {t, ¬t}` and `t(0⃗)=0` make the two cases exhaustive and
mutually exclusive; `t` is by definition the odd-parity indicator. ∎
SystemVerilog `^{x₁,…,x_k}` computes `x₁ ⊕ … ⊕ x_k` (reduction XOR of a
concatenation of 1-bit operands), so the emitter prints `^{…}` for the odd
case and `!(^{…})` for the even case (`emit_parity`, `bdec_sva.c:90-101`,
using `Cudd_Eval` at the all-zeros point).

**Claim 4 (a truncated SOP is unsound as an assumption).** Let
`e = c₁ ∨ … ∨ c_m` be the exact disjoint cover of `Cᵢ` and
`S = ⋁_{j∈T} c_j` for some `T ⊊ {1..m}`. Then `assume property (S)` is
unsound.
*Proof.* Each cube is satisfiable and pairwise disjoint from the others
(Claim 2), so dropping any cube strictly shrinks the union: `S ⊊ Cᵢ`. The
pipeline guarantees `F ⇒ Cᵢ`, but in general `F ⇏ S` — there exist
behaviors in `F ∧ Cᵢ ∧ ¬S` that are legal under the true environment `F`
yet excluded by `assume(S)`. The assumption therefore asserts a constraint
that is not a consequence of `F`: it over-constrains, and any design bug
reachable only via the excluded stimulus is silently masked. ∎

**Claim 5 (a partial assumption *set* is also unsound — the other
direction).** Dropping a whole assumption line instead yields
`⋀_{i∈T} Cᵢ ⊇ F` (each `Cᵢ` is implied by `F`): in general a strictly
weaker environment that admits stimulus `F` forbids, producing spurious
counterexamples and breaking the exactness contract that downstream
consumers rely on. (Strictness is not guaranteed: if the dropped line is
redundant — implied by the remaining conjuncts — dropping it is harmless;
the practical rule of never shipping a subset stands regardless. The
header contract states the unqualified version.) This is the case the
header contract names ("a partial assumption set is weaker, i.e. unsound",
`bdec_sva.h:21-26`).

Claims 4 and 5 fail in opposite directions, but both break `≡` in Claim 1.
That is why the emitter's only failure mode is *refusal* (`-1`), never
approximation in either direction.

**Structured-form exactness.** For `EQ`/`NEQ`/`ONEHOT`/`ATMOSTONE` the
recognizer built the candidate template BDD over `f`'s exact support and
compared pointers — canonical BDDs make pointer equality functional
equality (`bdec_pattern.c:4-7`). So `x == y`, `x != y`, `$onehot({…})`,
`$onehot0({…})` over the support-variable names denote precisely `Cᵢ`;
no semantic gap is introduced by pretty-printing.

## 3. Algorithm

`BdecSvaEmit(dd, r, names, out)` (`bdec_sva.c:160-175`):

```
if dd, r, or out is NULL → return -1
for each constraint c[i] in r (in result order):
    print "assume property ("
    emit_expr(c[i].bdd, c[i].pattern)        # may return -1 → propagate
    print ");\n"
if r->residual:
    print "assume property ("
    BdecSopPrint(residual)                   # may return -1 → propagate
    print "); // residual\n"
return ferror(out) ? -1 : 0
```

**Dispatch** (`emit_expr`, `bdec_sva.c:130-158`), keyed on the tag from
Phase 4a; orientation/polarity is always re-derived from the BDD because
the tag stores the pattern *class* only (`bdec.h:36-39`):

| Tag | Emitted form | Guard → SOP fallback |
|---|---|---|
| `BDEC_PAT_EQ` | `x == y` | support ≠ 2 (`emit_pair`, :105-119) |
| `BDEC_PAT_NEQ` | `x != y` | support ≠ 2 |
| `BDEC_PAT_ONEHOT` | `$onehot({x₁, …, x_k})` | support < 1 (:139-148) |
| `BDEC_PAT_ATMOSTONE` | `$onehot0({x₁, …, x_k})` | support < 1 |
| `BDEC_PAT_PARITY` | `^{…}` or `!(^{…})` per Claim 3 | support < 2 (:149-154) |
| `CONST` / `IMPL` / `DEF` / `NONE` | SOP (`BdecSopPrint`) | — (:155-156) |

The guards defend against mis-tagged constraints and degenerate
aggregates (`$onehot({})`, single-operand `^{…}`); the fallback is always
`BdecSopPrint`, which is correct for any BDD regardless of tag. `CONST`,
`IMPL`, and `DEF` deliberately take the SOP path — the comment calls it
"orientation-safe" (:155): SOP needs no re-derivation of which literal is
forced or which direction the implication points.

**Operand lists** (`emit_list`, `bdec_sva.c:72-85`) come from
`Cudd_SupportIndices`, which returns indices sorted ascending — emission
order is deterministic, which is what makes the golden-file test
(`tests/golden/expected.sva`) possible.

**Names** (`vname`, `bdec_sva.c:4-8`; contract `bdec_sva.h:14-19`): the
caller passes an array indexed by CUDD variable index. A NULL array or a
NULL entry falls back to `v<idx>`. Names are emitted **verbatim and
unescaped** — no sanitization, no quoting. The caller owns legality:
anything that is a valid SystemVerilog identifier or expression in the
target context is acceptable (hierarchical names like `top.u0.req` and
bit-selects like `bus[3]` included), and anything that isn't will produce
broken output without complaint.

**SOP printer** (`BdecSopPrint`, `bdec_sva.c:27-69`) — two passes:

```
if f == ⊤ → print "1'b1";  if f == ⊥ → print "1'b0"      # :28-29
count ← sop_cube_count(f, 1024)        # pass 1, stops at cap+1 (:11-25)
if count < 0 → return -1               # generator failure
if count > 1024:
    print "/* SOP omitted: >1024 cubes; decompose further or escalate */"
    return -1                          # refusal, never truncation (:32-38)
for each cube from Cudd_FirstCube/Cudd_NextCube:          # pass 2
    print "(", literals joined by " && ", ")"
    # cube[i]==2 → skip (don't-care); ==0 → "!name"; ==1 → "name"
    # all-don't-care cube → "(1'b1)"   (:63, unreachable after ⊤ guard)
    cubes joined by " | "
```

The counting pass exists so an over-budget BDD is rejected after at most
1025 cube generations instead of after printing a megabyte of partial —
and unusable — output.

## 4. Worked example

This is the scenario of `tests/t_sva.c:45-88` (three variables,
`names = {"req", "ack", "busy"}` for CUDD indices 0/1/2). The output below
is the verbatim result of running the emitter on that constraint list:

```systemverilog
assume property (req == ack);                                  // C0: a↔b, EQ
assume property ((req && !ack && busy) | (req && ack));        // C1: a∧(b∨c), untagged
assume property (^{req, ack, busy});                           // C2: a⊕b⊕c, PARITY odd
assume property (!(^{req, ack, busy}));                        // C3: ¬(a⊕b⊕c), PARITY even
assume property (req != ack);                                  // C4: a⊕b, NEQ
assume property ((!req && busy) | (req)); // residual          // R:  a∨c
```

Tracing the interesting ones:

- **C1, the SOP fallback.** `a ∧ (b ∨ c)` matches no template
  (`BdecRecognize` returns `NONE` for it), so it goes through
  `BdecSopPrint`. Its BDD (order `a < b < c`) has exactly two 1-paths:
  `a=1, b=0, c=1` and `a=1, b=1` — giving the disjoint cover
  `(req && !ack && busy) ∨ (req && ack)`. Note the *minimal* SOP is
  `(req && ack) ∨ (req && busy)`, also two cubes but **overlapping**; the
  path cover trades minimality for disjointness-by-construction (Claim 2).
- **C2 vs C3, parity polarity.** Both carry the same `BDEC_PAT_PARITY`
  tag. `emit_parity` evaluates each at `(0,0,0)`: `a⊕b⊕c` gives 0 → odd →
  `^{req, ack, busy}`; its complement gives 1 → even →
  `!(^{req, ack, busy})`.
- **C4.** `a ⊕ b` over two variables is tagged `NEQ` (two-variable parity
  is deliberately recognized as XNOR/XOR, `bdec_pattern.c:61-71`), so it
  prints as `req != ack` rather than `^{req, ack}`.
- **Residual.** `a ∨ c` is emitted as SOP with the `// residual` marker
  (`bdec_sva.c:169-173`): paths `a=0, c=1` and `a=1` →
  `(!req && busy) | (req)`.

**Refusal case** (`tests/t_sva.c:27-43`): a 12-variable XOR chain. Its BDD
has one 1-path per odd-parity minterm — every path tests all 12 variables —
so `2¹¹ = 2048` path cubes, exceeding the 1024 budget. `BdecSopPrint`
prints `/* SOP omitted: >1024 cubes; decompose further or escalate */` and
returns `-1`; the test (`tests/t_sva.c:40-42`) asserts only that
`BdecSopPrint` returns `-1` and that the buffer contains the `SOP omitted`
comment — it does not check that no truncated sum was emitted (the
implementation does refuse before printing any cube, since the counting
pass runs first, but the test leaves that unverified). Note that the full
pipeline hits this same refusal path: every variable of a parity function
is functionally determined, so `BdecPeelDetermined`
(`bdec_peel.c:153-226`) peels the whole function as a single phase-0
constraint tagged `BDEC_PAT_DEF` (`bdec_peel.c:219`; phase-0 DEF
constraints are explicitly exempt from the `max_support` bound,
`bdec_peel.c:212-213`), and `BdecRecognizeAll` never re-tags it as
`PARITY` because it skips any constraint whose pattern is already set
(`bdec_pattern.c:111-114`). Emission then takes the DEF→SOP path and
refuses (n=1, pattern `DEF`, `BdecSvaEmit` returns `-1` with the
`/* SOP omitted: >1024 cubes */` comment) — the refusal path is not only
for genuinely unstructured big blocks.

**One-hot family**: `tests/golden/expected.sva:3` shows the end-to-end CLI
emitting `assume property ($onehot0({v1, v2, v3}));` for an `ATMOSTONE`
block, with `v<idx>` fallback names.

## 5. Complexity & cost guards

Let `k = |support(Cᵢ)|`, `nv = Cudd_ReadSize(dd)` (manager variable
count), `p = ` number of 1-paths, `B = BDEC_SVA_MAX_SOP_CUBES = 1024`
(`bdec_sva.h:12`).

- **Structured forms**: `Cudd_SupportIndices` is `O(|nodes(f)|)`;
  `Cudd_Eval` is one root-to-leaf walk, `O(nv)`; list printing is `O(k)`.
  Negligible — leaves have `k ≤ max_support` (default 8) by construction.
- **SOP counting pass** (`sop_cube_count`): stops at `B+1`, so at most
  1025 cube generations regardless of `p`; each `Cudd_NextCube` step is
  bounded by BDD depth. This is the guard that makes *rejection* cheap —
  without it, deciding "too big" on a BDD with millions of paths would
  itself blow up.
- **SOP printing pass**: `O(min(p, B) · nv)` — the literal loop scans all
  `nv` manager variables per cube (`bdec_sva.c:56`), skipping don't-cares,
  not just the support. At the project scale target (≤1k variables) the
  worst case is ~1024 × 1k ≈ 10⁶ character operations; trivial, but worth
  knowing if the manager ever holds very many variables.
- **Whole emission**: linear in output size plus the above per constraint;
  no recursion, no memoization, a constant number of heap allocations per
  call — though not `O(1)` bytes: the `zeros` array in `emit_parity` is
  calloc'd at `Cudd_ReadSize(dd)` ints (`bdec_sva.c:92-93`), i.e. `O(nv)`
  heap, and the `Cudd_SupportIndices` index arrays are `O(k)`.

**Why 1024?** Three converging reasons. (1) *Usefulness*: an assumption
with more than ~1k disjuncts is unreadable and slow for downstream formal
tools to chew on — at that size the right answer is more decomposition,
which is exactly what the refusal comment says ("decompose further or
escalate", i.e. re-run with smaller `max_support` or use the Phase 3 ABC
bridge). (2) *Bounded cost*: together with the counting pass it caps both
emission time and output size per constraint. (3) *Consistency*: it
mirrors the pipeline's other cube-sampling cap (`BdecOptions.max_cubes`,
default 1024, `bdec.h:26`). It is a compile-time constant, not an option —
deliberately not tunable per call.

## 6. Failure handling & fallbacks

`BdecSvaEmit` returns `-1` on any of:

| Cause | Site |
|---|---|
| `dd`, `r`, or `out` NULL | `bdec_sva.c:162` |
| `Cudd_FirstCube` returns NULL (CUDD memout) | :17, :46 |
| `Cudd_SupportIndices` returns < 0 (`CUDD_OUT_OF_MEM`) | :77, :109, :125 |
| `calloc` failure for the all-zeros vector | :94 |
| SOP over budget (> 1024 cubes) | :32-38 |
| stream error at end (`ferror(out)`) | :174 |

Mis-tagged or degenerate constraints are **not** failures: support-count
guards route them to `BdecSopPrint`, which is exact for any BDD (§3).

**Residual** is whatever the upstream phases could not split — it is
emitted like any untagged constraint, as SOP under the same budget, with a
trailing `// residual` comment. A huge unstructured residual is therefore
the most likely source of a `-1`.

**State of the output on failure.** Emission streams directly to `out`;
on `-1` the file already contains every successfully emitted line, plus —
in the over-budget case — a dangling `assume property (/* SOP omitted:
… */` with no closing `);`. A useful side effect: the partial file is not
syntactically valid SystemVerilog, so it cannot be silently consumed as a
complete assumption set. The CLI keeps the partial file on disk but exits
fatally (`die("emission failed (oversized SOP?)")`,
`src/cli/bdec_main.c:400-402`).

**The hard-stop contract** (`bdec_sva.h:21-26`): in-process integrators
must treat `-1` as a hard stop *for the affected constraint set*. Do not
ship the partial output, do not re-emit "just the constraints that
worked", do not post-process the comment away. Both salvage strategies
are unsound — using a truncated expression over-constrains (Claim 4),
using a subset of the assumption lines under-constrains (Claim 5). The
correct reactions are: decompose further (smaller `max_support` /
`max_shared`), escalate the residual through the Phase 3 bridge, or keep
using the original monolithic `F`.

## 7. Limitations & design notes

- **Path cubes, not ISOP.** The design spec
  (`docs/superpowers/specs/2026-06-10-bdd-relational-decomposition-design.md`,
  Phase 4) calls for a `Cudd_zddIsop` sum-of-products fallback; the
  implementation enumerates BDD path cubes instead. Path enumeration is
  simpler (no ZDD machinery), exact, and disjoint by construction, but the
  cover can be larger than a minimal ISOP — C1 in §4 already shows a
  non-minimal literal count (`(req && !ack && busy)` where `(req && busy)`
  would do), and contrived examples can exceed the cube budget where an
  ISOP would fit.
- **The budget is variable-order-sensitive.** The number of 1-paths — and
  hence pass/fail against the 1024 cap — depends on the current CUDD
  variable order, not just on the function. The same constraint can be
  emittable under one order and refused under another. Nothing in the
  emitter triggers or exploits reordering.
- **A wording quirk in the source.** The comment at `bdec_sva.c:33-34`
  calls a partial sum "a semantically weaker constraint". In terms of
  satisfying sets a partial disjunction is strictly *smaller*, i.e. a
  *stronger* constraint (Claim 4); "weaker" precisely describes the
  partial-assumption-*set* case in the header (Claim 5). The operative
  conclusion — unsound, refuse — is correct in both directions.
- **`CONST`/`IMPL`/`DEF` have no structured renderings.** A forced literal
  prints as `(req)` rather than `req`, an implication `p → q` prints as
  `(!p) | (p && q)` rather than `p |-> q` or `!p || q`, and Skolem
  definitions are not turned into `let` bindings or intermediate wires.
  Exact but less readable than it could be; the design doc's
  "vector comparison" template (bit-vector grouping from names) is also
  not implemented.
- **Purely combinational output.** Emitted properties are boolean
  expressions with no clocking event or `disable iff`; binding them to a
  clock (and mapping time-stamped variables back to sequential form) is
  entirely the caller's concern, consistent with the library's
  BDD-in/text-out scope.
- **Names are trusted verbatim.** No escaping, no keyword check, no
  duplicate detection. A name like `end` or `a b` produces invalid SV; a
  name longer than the 32-byte fallback buffer is fine (the buffer is only
  used for the `v<idx>` fallback).
- **Two-variable parity is reported as `NEQ`**, three-plus as `PARITY`
  (recognizer behavior, `bdec_pattern.c:61-71, 91-97`). Semantically
  equivalent output, but a consumer grouping assumptions by pattern tag
  should not expect `^{a, b}` to ever appear.
- **Per-cube literal scan is `O(nv)`**, not `O(k)` (§5) — harmless at the
  current scale target, a known inefficiency if a manager ever holds tens
  of thousands of variables.
