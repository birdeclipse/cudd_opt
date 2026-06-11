# Cross-Check: Node-Wise SMT2 Encoding

Sources: `src/bdec_smt2.c`, `src/bdec_smt2.h`, `bridge/z3_check.py`,
`src/cli/bdec_main.c` (`cmd_emit_smt2`, `load_result`), `tests/t_smt2.c`,
`tests/t_cli_emit.sh`.

## 1. Purpose

`BdecSmt2EmitCheck` (`src/bdec_smt2.c:163`) translates a decomposition result
into a single SMT-LIB2 script asserting `F ≢ C₁ ∧ … ∧ Cₖ ∧ R` and ending in
`(check-sat)`; a solver answer of `unsat` certifies the decomposition exact.
It is the third and most independent leg of the exactness cascade described in
the design spec (`docs/superpowers/specs/2026-06-10-bdd-relational-decomposition-design.md`,
§6): opinion 1 is `Bdec_Verify`'s conjoin-and-pointer-compare in the producing
CUDD manager; opinion 2 is `bdec check`, which re-verifies from DDDMP files in
a fresh manager with a fresh variable order; opinion 3 is Z3 — a different
engine (SAT/SMT search, not canonical BDDs) consuming a different encoding
(Tseitin-style node definitions, not a shared DAG), so a bug in CUDD, in the
decomposition pipeline, or in the encoding itself cannot silently agree with
itself. The emitter is an optional debug/cross-check path, not part of the
decomposition hot path, and per its header contract it "does not require or
trust `r->exact`; solver unsat is the equivalence result"
(`src/bdec_smt2.h:9-17`).

## 2. Theory

### Setting

A CUDD BDD edge is a possibly-complemented pointer to a *regular* node. Each
regular internal node `u` carries a variable index `idx(u)` and two outgoing
edges `T(u)` (then) and `E(u)` (else). CUDD's canonical form stores a single
constant node **1**; logical **0** is the complemented edge to it, and the
**then-edge of a stored node is never complemented** — only else-edges and
root/external edges may carry the complement bit. An edge `e` denotes a
Boolean function `⟦e⟧`: `⟦1⟧ = ⊤`, `⟦¬e⟧ = ¬⟦e⟧`, and for a regular node `u`,
by Shannon expansion

```
⟦u⟧ = (v_idx(u) ∧ ⟦T(u)⟧) ∨ (¬v_idx(u) ∧ ⟦E(u)⟧) = ite(v_idx(u), ⟦T(u)⟧, ⟦E(u)⟧)
```

### Encoding

The emitter introduces one SMT Boolean constant `v_i` per support variable and
one Boolean constant `n_u` per regular internal node reachable from any root
(F, every block `Cᵢ`, the residual `R`). Edge references `ref(e)` are printed
by `emit_ref` (`src/bdec_smt2.c:74-82`):

| edge shape | printed term |
|---|---|
| regular edge to constant **1** | `true` |
| complemented edge to constant **1** (logical 0) | `false` |
| regular edge to internal node `u` | `n_u` |
| complemented edge to internal node `u` | `(not n_u)` |

For each emitted node `u` the script contains a full biconditional Tseitin
definition (`src/bdec_smt2.c:124-130`):

```
(declare-const n_u Bool)
(assert (= n_u (ite v_idx(u) ref(T(u)) ref(E(u)))))
```

and the script closes with the equivalence refutation
(`src/bdec_smt2.c:196-208`):

```
(assert (not (= ref(F) (and true ref(C₁) … ref(Cₖ) [ref(R)]))))
(check-sat)
```

The leading `true` keeps the conjunction well-formed when `k = 0` and there is
no residual; the assertion then degenerates to `(not (= ref(F) true))`, i.e.
the (correct) claim that an empty decomposition is exact iff `F ≡ ⊤`.

### Lemma 1 (definitional extension)

*Every total assignment σ to the input constants `v_i` extends uniquely to the
node constants so that all node definitions hold, and in that extension
`n_u = ⟦u⟧(σ) ` for every emitted node `u`.*

**Proof.** Induction over a topological order of the BDD DAG (children before
parents — well-founded because the DAG is acyclic). Constants: `ref` prints
`true`/`false`, which equal `⟦1⟧` and `⟦¬1⟧` under any σ. Step: assume the
claim for `T(u)` and `E(u)`. If an edge `e` is complemented,
`ref(e) = (not n_reg)` evaluates to `¬⟦reg⟧(σ) = ⟦e⟧(σ)`; if regular, to
`⟦e⟧(σ)` directly. The definition `n_u = ite(v_idx(u), ref(T(u)), ref(E(u)))`
therefore forces `n_u = ⟦u⟧(σ)` by Shannon expansion. Uniqueness: each `n_u`
is pinned by an equality whose right-hand side mentions only inputs and
already-determined constants. ∎

### Theorem (unsat ⟺ exact)

*The emitted script is unsatisfiable iff `F ≡ C₁ ∧ … ∧ Cₖ ∧ R`.*

**Proof.** By Lemma 1 the models of the definition assertions are in bijection
with input assignments σ, and under that bijection `ref(F)` evaluates to
`F(σ)` and each `ref(Cᵢ)`, `ref(R)` to `Cᵢ(σ)`, `R(σ)` (root references go
through the same complement-aware `emit_ref`). Hence the final assertion is
satisfiable iff some σ witnesses `F(σ) ≠ (⋀ᵢ Cᵢ ∧ R)(σ)`, i.e. iff
`F ≢ ⋀ᵢ Cᵢ ∧ R`. Contrapositive: unsat ⟺ exact. ∎

Note the encoding uses *equalities*, not the one-sided implications of
polarity-optimized Tseitin. That is load-bearing: root constants occur under
both polarities inside `(not (= … …))`, so implication-only definitions would
not preserve the equivalence. Full biconditionals give model *bijection*, not
mere equisatisfiability, which is what the theorem needs.

### Lemma 2 (declared-before-referenced)

*Every `n_u` is declared and defined before any assertion references it.*

**Proof.** `emit_nodes` (`src/bdec_smt2.c:114-149`) uses a two-phase explicit
stack: processing an unexpanded frame for `u` marks `u` visited, pushes `u`'s
emit frame, then pushes unexpanded frames for `u`'s non-constant, unvisited
children *above* it. Since the stack is LIFO, every descendant's emit frame is
executed before `u`'s emit frame pops. A child found already visited had its
emit frame pushed above all frames then on the stack, so it was emitted before
any later frame can reference it. Roots in the final equivalence assertion are
referenced only after all `emit_nodes` calls return. ∎

## 3. Algorithm

`BdecSmt2EmitCheck(dd, F, r, out)` runs four phases:

**Phase 0 — argument guard** (`src/bdec_smt2.c:165`). Any NULL of
`dd`/`F`/`r`/`out` returns −1.

**Phase 1 — input declarations** (`src/bdec_smt2.c:167-183`). A `char` array
of size `Cudd_ReadSize(dd)` is filled by `mark_support`
(`src/bdec_smt2.c:153-161`), which calls `Cudd_SupportIndices` on `F`, each
`r->c[i].bdd`, and `r->residual` (if present) — i.e. the *union of supports*,
so a variable appearing only in a block (or only in `F`) is still declared.
The script header is `(set-logic QF_UF)` followed by one
`(declare-const v<idx> Bool)` per used CUDD variable index. Indices are CUDD
variable indices (`Cudd_NodeReadIndex`), not levels — the same namespace as
`manifest.json` support arrays and `names.txt` (`src/cli/bdec_main.c:117-119`).

**Phase 2 — node definitions** (`src/bdec_smt2.c:185-193`). A single
`PtrSet` visited set (open-addressing hash over regular node pointers,
`src/bdec_smt2.c:13-70`) is created once and **shared across all roots**:
`emit_nodes` is called for `F`, then each block, then the residual. Because
CUDD's unique table guarantees one regular node per (index, then, else)
triple, structure shared between `F` and the blocks — common in practice,
since blocks are derived from `F` — is defined exactly once.

`emit_nodes` itself, in pseudocode:

```
emit_nodes(f):
    root ← Regular(f)
    if constant(root) or root ∈ seen: return
    push (root, EXPAND)
    while stack nonempty:
        (u, phase) ← pop
        if phase = EMIT:
            print "(declare-const n_u Bool)"
            print "(assert (= n_u (ite v_idx(u) ref(T(u)) ref(E(u)))))"
        else:                      # EXPAND
            if u ∈ seen: continue          # duplicate frame from a DAG join
            seen ← seen ∪ {u}
            push (u, EMIT)
            for kid in {T(u), E(u)}:
                k ← Regular(kid)
                if not constant(k) and k ∉ seen: push (k, EXPAND)
```

The explicit heap-allocated stack (`Frame`/`Stack`,
`src/bdec_smt2.c:86-108`) replaces C-stack recursion deliberately: the
comment at `src/bdec_smt2.c:110-113` calls out safety for multi-million-node
BDDs, matching the design target of BDDs up to ~10M nodes. The duplicate
check on EXPAND frames (`src/bdec_smt2.c:133`) is required because a shared
node can be pushed by two parents before either frame is processed.

Node names are the regular pointer printed with `%p` (e.g. `n0x6000021c…`),
which the unique table guarantees distinct; no counter or map is needed.

**Phase 3 — equivalence assertion** (`src/bdec_smt2.c:196-209`). Roots are
printed through `emit_ref`, so a complemented `F` or block root becomes
`(not n_…)` — exercised by the `F2 = ¬(a∧b)` case in `tests/t_smt2.c:23-32`.
The residual, when present, is appended as one more conjunct; the encoding
draws no distinction between blocks and residual. The function returns
`ferror(out) ? -1 : 0`.

**CLI wrapper.** `bdec emit-smt2 <outdir> -o <file>`
(`src/cli/bdec_main.c:413-448`) loads `F.dddmp` plus every entry of
`blocks.txt` through `load_result` (`src/cli/bdec_main.c:223-293`), which
re-derives pattern tags via `BdecRecognizeAll` and — critically — re-verifies
the loaded artifacts with `Bdec_Verify` in the fresh manager, exiting 2 on
mismatch *before* any emission ("emit must never trust disk artifacts",
`src/cli/bdec_main.c:283-289`). The residual file is routed through
`Bdec_ResultSetResidual`, not `Bdec_ResultAdd`.

**z3 bridge.** `bridge/z3_check.py` is the end-to-end driver:
`z3_check.py <outdir> [--bdec path]` invokes `bdec emit-smt2` into a temp
file, runs `z3` on it, and maps the outcome to an exit code:

| exit | meaning | trigger (`bridge/z3_check.py`) |
|---|---|---|
| 0 | exact | z3 stdout is exactly `unsat` (lines 46-48) |
| 1 | NOT exact | any other z3 output — `sat`, `unknown`, garbage (lines 49-50) |
| 2 | prerequisites missing | no `z3` on PATH (22-24); `<outdir>/blocks.txt` absent (25-28); `bdec` binary not found (36-39); `bdec emit-smt2` exited non-zero (40-43) |

The temp `.smt2` file is unlinked in a `finally` block. The gated shell test
`tests/t_cli_emit.sh:31-34` runs z3 directly only when it is on PATH and
requires the literal answer `unsat`; the unit test `tests/t_smt2.c:79-80`
deliberately does not depend on a solver.

## 4. Worked example

From `tests/t_smt2.c:6-21`: `F = a ∧ b` over CUDD variables 0 (`a`) and 1
(`b`), decomposed into blocks `{a, b}` with no residual.

BDD structure: `F`'s root `u₁` has `idx = 0`, `T(u₁) = u₂`, `E(u₁) = ¬1`
(logical 0, a complemented else-edge — legal; a complemented *then*-edge
would violate CUDD canonical form). Node `u₂` has `idx = 1`, `T = 1`,
`E = ¬1`. The projection function `b = Cudd_bddIthVar(dd, 1)` is the triple
(1, **1**, ¬**1**) — by unique-table canonicity it *is* `u₂`. Block `a` is a
distinct node `u₃ = (0, 1, ¬1)`.

Emission trace (pointer names replaced by `u₁`/`u₂`/`u₃` for readability):

```
(set-logic QF_UF)
(declare-const v0 Bool)              ; union of supports: {0, 1}
(declare-const v1 Bool)
(declare-const nu2 Bool)             ; emit_nodes(F): u2 before u1 (post-order)
(assert (= nu2 (ite v1 true false)))
(declare-const nu1 Bool)
(assert (= nu1 (ite v0 nu2 false)))  ; complemented else-edge → "false"
(declare-const nu3 Bool)             ; emit_nodes(C1 = a): new node
(assert (= nu3 (ite v0 true false)))
                                     ; emit_nodes(C2 = b): u2 ∈ seen → no output
(assert (not (= nu1 (and true nu3 nu2))))
(check-sat)
```

The second `emit_nodes` call returning without output is the shared-visited-set
behavior in action: block `b` was already defined during `F`'s traversal.
Z3 answers `unsat` — for every assignment, `ite(v0, ite(v1,⊤,⊥), ⊥) ≡
v0 ∧ v1 ≡ (and ⊤ v0 v1)`.

The test's second scenario (`tests/t_smt2.c:23-32`) sets both `F` and the
single block to `¬(a∧b)` in a separate `BdecSmt2EmitCheck` call; each call
creates a fresh visited set (`src/bdec_smt2.c:185-186`), so that script does
contain full definitions for both nodes of `¬(a∧b)`. `Cudd_Not` creates no
new BDD nodes (it only flips the complement bit), so within that script the
block's `emit_nodes` call adds no definitions beyond those already emitted
for `F`, and both root references print as `(not nu1)` — the test greps for
`"(not n"`. The third scenario (`tests/t_smt2.c:34-43`) routes
`b` through `Bdec_ResultSetResidual` and checks the script still terminates in
`(check-sat)`; the residual appears as the last conjunct. The fourth
(`tests/t_smt2.c:45-77`) builds a 40-minterm, 12-variable BDD intended to
force the visited set past its initial capacity (growth fires above 128
entries — see below). Its `Cudd_DagSize > 128` CHECK is one short of a
strict guarantee, though: `Cudd_DagSize` counts the constant node, which is
never inserted into the visited set, and growth fires only on the 129th
insertion (`(n+1)·2 > 256`), so `Cudd_DagSize == 129` would satisfy the
CHECK yet yield only 128 internal nodes and no growth — a strict guard
needs `> 129`. In practice the 40-minterm BDD is far larger, so the growth
path is covered.

## 5. Complexity & cost guards

Let `N` be the number of distinct regular internal nodes reachable from
`{F} ∪ {Cᵢ} ∪ {R}`, `k = r->n`, and `V` the number of support variables.

- **Time:** O(N + k + V) expected. Each node is expanded once (visited-set
  guard), each expansion does O(1) hash operations (open addressing at load
  factor ≤ ½, Fibonacci-mixed hash with the low 4 alignment bits dropped,
  `src/bdec_smt2.c:19-23`) and emits O(1) lines. `Cudd_SupportIndices` is
  linear in each operand's node count.
- **Output size:** O(N + k + V) lines — two lines per node, one per variable,
  one assertion. This linearity is the module's reason for existing: the file
  comment (`src/bdec_smt2.c:1-6`) contrasts it with SOP expansion, which is
  worst-case exponential in the support size (the SVA emitter's SOP fallback —
  plain path-cube enumeration via `Cudd_FirstCube`/`Cudd_NextCube`,
  `src/bdec_sva.c:11-69` — has exactly that failure mode, which is why its
  `BDEC_SVA_MAX_SOP_CUBES` cap exists).
- **Memory:** O(N) for the visited set (doubling from 256 slots when
  `(n+1)·2 > cap`, `src/bdec_smt2.c:60-61`) plus O(depth) ≤ O(N) for the
  frame stack (doubling from 64 frames, `src/bdec_smt2.c:96-103`).

There are **no node-count caps, timeouts, or output budgets in this module**.
The actual guards are structural and positional:

1. The encoding is linear, so cost is bounded by the BDD the caller already
   holds in memory — the emitter cannot blow up worse than its input.
2. It is an opt-in debug path (`emit-smt2` subcommand / explicit library
   call), never invoked by `Bdec_Decompose`; the header warns that "very
   large BDDs produce proportionally large SMT2 and solver runtimes"
   (`src/bdec_smt2.h:14-15`) and leaves the budget decision to the caller.
3. Solver cost is unbounded by construction — propositional equivalence is
   coNP-complete — and `z3_check.py` imposes no z3 timeout (see §7).

The initial capacities (256 slots ⇒ first growth at 129 live entries, 64
frames) are conventional small powers of two sized so that toy BDDs never
reallocate; `tests/t_smt2.c:45-63` exists precisely to cover the growth path,
with a `Cudd_DagSize(big) > 128` check guarding against BDD minimization
shrinking the case below the threshold (an off-by-one guard — a strict
guarantee needs `> 129`, see §4 — but the actual BDD is far larger).

## 6. Failure handling & fallbacks

`BdecSmt2EmitCheck` returns 0 on success and **−1** on every failure path; it
never aborts, never emits a partial verdict, and never consults `r->exact`:

| failure | site | result |
|---|---|---|
| NULL `dd`/`F`/`r`/`out` | `src/bdec_smt2.c:165` | −1 |
| `calloc` of the `used` array fails | `src/bdec_smt2.c:168-169` | −1 |
| `Cudd_SupportIndices` returns < 0 (CUDD_OUT_OF_MEM) | `src/bdec_smt2.c:155-156` | −1, `used` freed |
| visited-set or stack allocation fails | `src/bdec_smt2.c:29, 45, 61, 100` | −1, stack freed (`src/bdec_smt2.c:147`) |
| stream error | `src/bdec_smt2.c:209` (`ferror`) | −1 |

The `ferror` check is what makes the fixed-size `fmemopen` buffers in
`tests/t_smt2.c` sound: a truncated write surfaces as −1 rather than a
silently short script. On −1 the output stream may already contain a partial
script; the contract is that **−1 means the output must be discarded**. The
CLI honors this by exit code: `cmd_emit_smt2` dies with "emission failed"
(exit 1) after `fclose` (`src/cli/bdec_main.c:438-440`), so the truncated
file may remain on disk but no exit-0 path ever blesses it — and
`z3_check.py` maps that non-zero exit to its own exit 2, never to a verdict.

Residual handling needs no fallback here: by pipeline policy (design spec §6,
"any CUDD operation returning NULL → send the block to residual"), whatever
the decomposition could not factor is itself an ordinary BDD conjunct, and the
emitter encodes it identically to a block (`src/bdec_smt2.c:190-191,
203-206`). An inexact-leaf decomposition with a residual therefore still
yields a complete, checkable script (`tests/t_cli_emit.sh:24-29`).

`z3_check.py`'s three-valued exit contract separates *verdicts* from
*infrastructure*: 0/1 are verdicts (exact / not exact), 2 means "no verdict —
fix the environment". Callers must not collapse 2 into 1; CI gating on
"exit ≠ 0 fails the build" is safe, but reporting should distinguish them.

## 7. Limitations & design notes

- **Via the CLI, z3's "sat" branch is nearly unreachable for bdec-produced
  artifacts.** `load_result` re-verifies the artifacts with CUDD and exits 2
  before emission (`src/cli/bdec_main.c:285-289`), so `z3_check.py` returns 2
  — not 1 — for a tampered or corrupt outdir. Exit 1 fires only when z3
  fails to answer `unsat` after CUDD verification passed: a genuine `sat` is
  the correlated-engine-bug case the third opinion exists for, but `unknown`
  or garbage z3 output maps to 1 as well (`bridge/z3_check.py:49-50`, cf. the
  §3 table) even though that is an infrastructure problem rather than a
  verdict disagreement. The library entry
  point has no such gate: calling `BdecSmt2EmitCheck` directly on an inexact
  `BdecResult` produces a script z3 answers `sat` to.
- **Node names are raw pointer addresses** (`n%p`). They are unique and stable
  within one emission, but not across runs (ASLR, allocation order), so
  emitted scripts are not byte-reproducible and cannot be golden-file-diffed;
  tests check structure (`strstr`) and solver verdicts instead.
- **No counterexample extraction.** On `sat`, `z3_check.py` prints z3's
  one-word stdout and exits 1 (`bridge/z3_check.py:49-50`); the script
  contains no `(get-model)`, so the disagreeing assignment — the single most
  useful debugging artifact — must be recovered by hand.
- **No solver timeout.** `z3_check.py` runs z3 with no time or memory limit;
  on a pathological instance the cross-check hangs rather than degrading to
  "unknown". The gated shell test mitigates by only running on small
  generated cases.
- **No variable naming.** `emit-sva` accepts `-n names.txt`; `emit-smt2` does
  not — variables are always `v<idx>`. Cross-referencing against named SVA
  output requires the `manifest.json` support arrays, which share the index
  namespace (`src/cli/bdec_main.c:117-119`).
- **`(set-logic QF_UF)` is a superset declaration.** The script uses only
  Bool constants and core operators — no uninterpreted functions. QF_UF is
  universally accepted, but a strict solver could be handed pure SMT core.
- **Defensive generality in `emit_ref`.** CUDD canonical form guarantees
  then-edges are never complemented, so the `(not …)` branch can only fire
  for else-edges and root references; `emit_ref` nonetheless handles all four
  edge shapes uniformly, so correctness does not depend on the invariant —
  only the prose claim "complement only on else/root" does.
- **Alignment assumption in the hash.** `ptrset_hash` discards the low 4
  pointer bits (`src/bdec_smt2.c:20`), assuming ≥16-byte `DdNode` alignment.
  A weaker-aligned allocator would only degrade hash spread, not correctness.
- **Portability.** The unit test uses POSIX `fmemopen`, absent from strict
  C11; the emitter itself uses only standard `stdio`.
- **`z3_check.py` always re-emits.** It shells out to `bdec emit-smt2` on a
  fresh temp file rather than accepting a pre-built `.smt2`, trading
  flexibility for the guarantee that the checked script matches the artifacts
  on disk at check time.
