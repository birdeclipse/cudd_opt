# Phase 3: ABC Escalate Bridge (Aux-Variable Re-Encoding)

Sources: `bridge/abc_cutenum.py`, `bridge/test_abc_cutenum.py`,
`src/cli/bdec_main.c` (`cmd_dump_blif`, `cmd_gen_test`),
`third_party/cudd/cudd/cuddExport.c` (`Cudd_DumpBlif`, `Cudd_DumpBlifBody`,
`ddDoDumpBlif`), `tests/t_escalate.sh`, design spec
`docs/superpowers/specs/2026-06-10-bdd-relational-decomposition-design.md`
(§4 phase 3, §5–6).

## 1. Purpose

Phases 0–2 decompose `F` into small-support conjuncts using only the
*original* variable vocabulary; whatever resists binary conjunctive splitting
lands in `residual.dddmp` (still exact: `F ≡ C₁ ∧ … ∧ Cₖ ∧ R`). Phase 3 is
the offline recovery path for that residual: `bridge/abc_cutenum.py` dumps
`R` to BLIF (`bdec dump-blif`), has ABC re-synthesize it as a network of
K-input LUTs (`strash; if -K 6`), proves the mapping equivalent to the dump
with ABC's `cec`, and re-emits the network as SystemVerilog — one `wire`
definition per LUT plus a single `assume property (root);`. The result is a
conjunction of small definitional constraints over an *extended* vocabulary
(original inputs plus one auxiliary variable per LUT), exact by construction.
The output `escalate.sva` is consumed downstream as SVA text; it is *not*
re-imported into the BDD pipeline, and `manifest.json`/`blocks.txt` are not
updated (see §7).

## 2. Theory

### Setting

Let `R(x⃗)` be the residual over support variables `x⃗ ⊆ {v0, v1, …}`. Phase 2
failed to find a partition `(X_A, X_C, X_B)` with `|X_C| ≤ max_shared` such
that `(∃X_B.R) ∧ (∃X_A.R) ≡ R`, so no further splitting over `x⃗` alone is
attempted. Phase 3 instead produces a combinational network `N` over `x⃗`
with internal nets `t₁, …, tₘ` (the LUT outputs), topologically ordered so
that each LUT function `hⱼ` reads only primary inputs and nets `t_i` with
`i < j`, and a designated root net `t_r` (named `f0`). The emitted constraint
set is

  Φ ≜ { tⱼ ≡ hⱼ(x⃗, t₁..tⱼ₋₁) : j = 1..m } ∪ { t_r }.

### Theorem 1 (exactness over the extended vocabulary)

If `N` computes `R` — i.e. evaluating the nets bottom-up gives
`t_r = R(x⃗)` for every assignment to `x⃗` — then

  ∃t₁…tₘ . (⋀ⱼ (tⱼ ≡ hⱼ) ∧ t_r)  ≡  R(x⃗).

*Proof.* (⇒) Take any model `(x⃗, t⃗)` of Φ. The equations `tⱼ ≡ hⱼ` force, by
induction along the topological order, `tⱼ` to equal the bottom-up evaluation
of net `j` under `x⃗`; in particular `t_r = N(x⃗) = R(x⃗)`. Since Φ contains
the unit constraint `t_r`, we get `R(x⃗) = 1`. (⇐) Conversely, if
`R(x⃗) = 1`, define `tⱼ := hⱼ(…)` bottom-up — well-defined and unique by the
topological order. All definitional equations hold, and
`t_r = N(x⃗) = R(x⃗) = 1`, so `(x⃗, t⃗) ⊨ Φ`. Hence the projection of Φ's
models onto `x⃗` is exactly the model set of `R`. ∎

### Theorem 2 (conservativity / definitional extension)

Each `R`-model extends to *exactly one* Φ-model: the equations
`tⱼ ≡ hⱼ` determine each `tⱼ` uniquely from `x⃗` and earlier nets (induction
as above). So Φ is a definitional extension of `R` — it constrains the new
variables completely and the old variables no more than `R` does. This is the
same argument that makes Tseitin encoding equisatisfiable; here the cec gate
upgrades it to full equivalence-after-projection. ∎

The practical consequence: on the SVA side the definitional equations need
not be *assumed* at all. `render_sva` (`bridge/abc_cutenum.py:114-127`) emits
them as `wire tⱼ = hⱼ(…);` — in the consuming simulator/formal tool a
continuous assignment holds by construction, which *is* the axiom `tⱼ ≡ hⱼ`.
The only assumption emitted is `assume property (f0);`, and by Theorem 1 that
is equivalent to assuming `R(x⃗)` directly.

### Theorem 3 (soundness of the trust chain)

`escalate.sva` is exact provided (a) `residual.dddmp` faithfully encodes `R`
— verified in memory at decompose time (`Bdec_Verify`,
`src/bdec_decompose.c:42`), but the on-disk store/load round-trip is *not*
re-checked on this path: `load_result`, which re-verifies `F ≡ ⋀Cᵢ ∧ R` by
conjoin + pointer compare (`src/cli/bdec_main.c:283-289`), is invoked only
by `check`/`emit-sva`/`emit-smt2` (`bdec_main.c:311,392,434`), while
`cmd_dump_blif` loads the file via `load_bdd` with no verification and
`t_escalate.sh` runs `decompose → bridge` with no intervening `bdec check`
— (b) the raw BLIF computes `R` (Lemma below — vendor CUDD code,
Shannon-local), (c) `N ≡ raw BLIF` — *not* trusted but *proved* per run by
the `cec` gate (`bridge/abc_cutenum.py:174-182`), and (d) the
mapped-BLIF → SVA transcription is faithful (`parse_blif` + `cube_to_expr`
+ `render_sva`, `abc_cutenum.py:52-127`). A silent ABC miscompile in
`strash`/`if` is caught before anything is written, but the gate verifies
raw BLIF ≡ mapped BLIF *only*: the transcription in (d) runs *after* the
gate and is never verified per run — it is unit-tested only, and a
rendering bug would silently corrupt `escalate.sva` exactly like a
`Cudd_DumpBlif` bug would. The DDDMP load inside `dump-blif`
(`Dddmp_cuddBddLoad`, `bdec_main.c:49`) is likewise unverified on this
path. There are thus at least two unverified links — `Cudd_DumpBlif` (plus
the load feeding it) and the SVA renderer — not one. ∎

### Lemma (mux-network faithfulness of the raw BLIF)

`ddDoDumpBlif` (`third_party/cudd/cudd/cuddExport.c:1006-1110`) emits, per
regular BDD node `u` with variable `x`, then-child `T`, else-edge `E`
(possibly complemented), a 3-input `.names x net(T) net(E) net(u)` whose
cover is `11- 1 / 0-1 1` (regular else) or `11- 1 / 0-0 1` (complemented
else), i.e.

  net(u) = (x ∧ net(T)) ∨ (¬x ∧ net(E))  resp.  (x ∧ net(T)) ∨ (¬x ∧ ¬net(E)),

which is exactly the Shannon expansion with complement-edge semantics. The
constant-one node becomes `.names <id>` / `1`; a complemented root edge gets
an explicit inverter at the output (`Cudd_DumpBlifBody`,
`cuddExport.c:249-268`: `.names <root> f0` with cover `0 1`), a regular root
a buffer (`1 1`). By induction over the DAG, net `f0` computes `R`. ∎

### Why escalation can succeed where phase 2 failed

Over the original vocabulary, some functions have no *binary* split into two
∃-projections — e.g. at-most-one over 3 variables (the actual `gen-test`
residual, §4). Over the extended vocabulary, *every* function decomposes:
each constraint in Φ has support ≤ K+1 (K LUT inputs plus the defined net;
K = 6 default, so ≤ 7, within the pipeline's `max_support` default of 8),
and the root constraint is a unit literal. Exactness is preserved by
Theorem 1; the price is the ∃-quantified reading of the aux variables, which
the SVA realization discharges for free via `wire` definitions.

## 3. Algorithm

Driver: `main` (`bridge/abc_cutenum.py:130-193`). Exit contract (module
docstring, lines 19-21): 0 ok, 1 failure, 2 prerequisites missing.

```
escalate(outdir, K=6):
  if abc not on PATH:               exit 2          # :138-140
  if no outdir/residual.dddmp:      exit 2          # :141-145
  in a TemporaryDirectory td:                       # :147
    bdec dump-blif residual.dddmp -o td/residual.blif   # :151-160
    abc -c "read_blif raw; strash; if -K K; write_blif mapped"  # :161-169
    if mapped missing:              exit 1          # :170-173
    abc -c "cec raw mapped"                          # :176-177
    if rc != 0 or "Networks are equivalent" ∉ stdout: exit 1    # :178-182
    outputs, blocks = parse_blif(mapped)             # :183-184
    sva = render_sva(outputs, blocks, K)             # :185
  write outdir/escalate.sva; exit 0                  # :190-193
```

Step by step:

1. **BLIF dump** — `cmd_dump_blif` (`src/cli/bdec_main.c:462-507`) loads the
   DDDMP file (`load_bdd`, `:46-53`, `DDDMP_VAR_MATCHIDS` so stored variable
   ids are kept) and synthesizes input names `v<idx>` for *every* manager
   variable (`:483-491`); with `inames == NULL`, CUDD would emit bare
   integers — legal BLIF tokens but not SVA identifiers once they reach
   `escalate.sva` (comment `:454-461`). `Cudd_DumpBlif` (`:493-499`, model
   name `bdec_residual`, `onames == NULL` → output named `f0`, `mv = 0`)
   writes `.inputs` restricted to the support of `R`
   (`cuddExport.c:127-168`), one mux `.names` per unique regular node
   (visited table dedup), and the root buffer/inverter. Internal net names
   are node addresses in hex.

2. **LUT mapping** — `abc -c "read_blif …; strash; if -K 6; write_blif …"`
   (`abc_cutenum.py:161-165`). `strash` structurally hashes the mux network
   into an AIG; `if -K 6` performs K-feasible-cut LUT mapping; `write_blif`
   emits one `.names` per LUT with an on-set cover. ABC renames internal
   nets (`new_n5_`-style) but keeps the `v<idx>` primary inputs and the `f0`
   output, so the mapped network speaks the same vocabulary as every other
   SVA artifact (`emit-sva` defaults to `v<idx>` too — `vname`,
   `src/bdec_sva.c:4-6`).

3. **Equivalence gate** — `cec raw mapped` run with `check=False`
   (`:176-177`); pass requires *both* exit code 0 *and* the literal substring
   `"Networks are equivalent"` in stdout (`cec_equivalent`, `:107-111`).
   The string match is mandatory: ABC exits 0 even when it prints
   `Networks are NOT EQUIVALENT.` — see §7. Introduced in commit `c508733`
   ("mapping must be verified, not trusted", comment `:174-175`).

4. **BLIF parse** — `parse_blif` (`:52-72`) over `logical_lines` (`:35-49`),
   which strips `#` comments and joins `\` continuations. It collects
   `.outputs` names and `(output, inputs, cubes)` triples per `.names` block
   (output = last token). Any other dot-directive (`.model`, `.inputs`,
   `.end`, `.latch`, …) closes the current block; a `.names` with no signals
   raises `BlifError`; stray cube lines outside a block are ignored.

5. **SVA rendering** — `render_sva` (`:114-127`) requires exactly one output
   and at least one block, then emits `wire <out> = <expr>;` per block and
   `assume property (f0);`. `cube_to_expr` (`:75-104`) builds the expression:
   empty cover → `1'b0` (BLIF constant 0); a constant block (`["1"]` row, no
   inputs) → `1'b1`; per row, pattern chars map `1`→`name`, `0`→`!name`,
   `-`→skip; an all-`-` cube renders `1'b1`; rows are OR-ed. Hard errors
   (`BlifError`): output column `0` (off-set cover — ABC writes on-set
   covers for mapped networks, anything else is unexpected, `:88-90`), any
   output column other than `0`/`1`, cube width ≠ input count, and any
   pattern char outside `{0,1,-}`.

6. **Write** — `escalate.sva` is written into `outdir` only after every gate
   has passed (`:190-192`); all intermediates live in the temporary
   directory and are deleted on exit.

Integration test: `tests/t_escalate.sh` runs `gen-test → dump-blif` always
(asserting `.model`, `.names`, and `.inputs v0` are present — the `v<idx>`
namespace check), then, only if `abc` is installed and `decompose
--max-support 2 --no-pattern` left a residual, runs the bridge and asserts
`escalate.sva` exists and contains `assume property`. Unit tests
(`bridge/test_abc_cutenum.py`) cover parsing, rendering, and the cec-output
classifier without requiring ABC.

## 4. Worked example

The `t_escalate.sh` fixture: `cmd_gen_test` (`src/cli/bdec_main.c:541-567`)
builds `F = onehot(v0..v3) ∧ (v4 ≡ v5)` over 6 variables. `decompose
--max-support 2 --no-pattern` peels `v4 ≡ v5` (block `c0000`, pattern `eq`)
and the Skolem-determined `v0 ≡ ¬v1∧¬v2∧¬v3` (block `c0001`, pattern `def`),
leaving residual `R = ∃v0.onehot(v0..v3) = at-most-one(v1, v2, v3)` — which
phase 2 cannot split: every binary projection pair, e.g.
`(∃v3.R) ∧ (∃v1.R) = AMO(v1,v2) ∧ AMO(v2,v3)`, wrongly admits
`v1=v3=1, v2=0`. `blocks.txt` records `residual.dddmp none 2`.

`bdec dump-blif d/residual.dddmp -o residual.blif` produces (actual output;
hex net names vary per run):

```
.model bdec_residual
.inputs v1 v2 v3
.outputs f0
.names 59e40001            # constant-1 node
1
.names v3 59e40001 59e40001 59e40008   # net = v3
11- 1
0-0 1
.names v2 59e40001 59e40008 59e40009   # net = v2 ∨ v3
11- 1
0-1 1
.names v2 59e40008 59e40001 59e4000a   # net = v2 ∧ v3
11- 1
0-0 1
.names v1 59e40009 59e4000a 59e4000b   # net = v1∧(v2∨v3) ∨ ¬v1∧(v2∧v3)
11- 1
0-1 1
.names 59e4000b f0                     # complemented root → inverter
0 1
.end
```

Unwinding the muxes: `f0 = ¬(v1∧(v2∨v3) ∨ ¬v1∧v2∧v3) = AMO(v1,v2,v3)`. ✓

With support 3 ≤ K = 6 the whole residual fits in a single LUT, so `if -K 6`
maps it to one `.names v1 v2 v3 f0` block with an on-set cover of AMO(3),
e.g. `00- 1 / 0-0 1 / -00 1`. Feeding that mapped BLIF through the actual
`parse_blif` + `render_sva` yields:

```
// auto-generated by abc_cutenum.py -- aux-var re-encoding of residual
// abc: if -K 6; inputs v<idx> = CUDD var index; wire names are abc nets
wire f0 = (!v1 && !v2) | (!v1 && !v3) | (!v2 && !v3);
assume property (f0);
```

For the multi-LUT case (aux variables actually appearing), the unit-test
fixture `MAPPED` (`bridge/test_abc_cutenum.py:11-22`) maps a 3-input
function onto two LUTs; `render_sva` produces exactly
(asserted at `test_abc_cutenum.py:103-108`):

```
wire new_n4_ = (v0 && v1);
wire f0 = (new_n4_) | (v2);
assume property (f0);
```

i.e. Φ = { new_n4_ ≡ v0∧v1, f0 ≡ new_n4_ ∨ v2, f0 } — by Theorem 1
equivalent, after projecting out the aux wires, to `(v0∧v1) ∨ v2`.

## 5. Complexity & cost guards

- **Dump** — `O(|R|)`: one `.names` (≤ 2 cube rows) per unique regular node,
  visited-table dedup, plus one root buffer/inverter. The `inames` array is
  `O(#manager vars)` but `.inputs` lists only the support. BLIF text size is
  linear in BDD node count — for the ~10M-node scale target this is a
  hundreds-of-MB file, which is why phase 3 is offline and optional.
- **`strash`** — linear in network size (structural hashing into an AIG; the
  mux network has ≤ 3 AIG nodes per BDD node).
- **`if -K 6`** — priority-cut K-feasible-cut enumeration; roughly linear in
  AIG size for fixed K (ABC keeps a bounded priority-cut set per node;
  exhaustive cut enumeration would grow exponentially with K).
- **`cec`** — SAT-based combinational equivalence checking, exponential in
  the worst case, but the miter here compares a network against its own
  mapping (high structural similarity), which ABC's fraiging dispatches
  cheaply in practice. **No timeout is set on either ABC subprocess** — a
  pathological residual can stall the bridge (see §7).
- **K = 6 (the only tunable, `-K`, `abc_cutenum.py:135`)** — caps each LUT
  cover at ≤ 2⁶ = 64 cube rows, so every emitted `wire` is a bounded,
  readable disjunction; each definitional constraint has support
  ≤ K+1 = 7, just inside the pipeline's `max_support` default of 8; and 6 is
  the standard FPGA-LUT sweet spot for ABC's mapper. Larger K → fewer aux
  variables but wider, less readable covers.
- The `BDEC_SVA_MAX_SOP_CUBES = 1024` budget (`src/bdec_sva.h:12`) governs
  the *emit-sva* ISOP path, not the bridge; bridge covers are bounded by the
  mapping itself (≤ 2^K rows per LUT by construction), so no explicit cube
  cap is needed here.

## 6. Failure handling & fallbacks

**Exit-code contract** (`abc_cutenum.py` docstring `:19-21`):

| Code | Meaning | Triggers |
|------|---------|----------|
| 2 | prerequisites missing | `abc` not on PATH (`:138-140`); no `residual.dddmp` (`:141-145`); `bdec` binary not found (`:153-156`) |
| 1 | pipeline failure | `dump-blif` nonzero (`:157-160`); abc nonzero (`:166-169`); abc exit 0 but no mapped BLIF (`:170-173`); cec gate fail (`:178-182`); `BlifError` during parse/render (`:186-189`) |
| 0 | success | `escalate.sva` written (`:190-192`) |

On *any* failure `outdir` is left untouched — `escalate.sva` is the last
write, all intermediates live in a `TemporaryDirectory`, and the
previously-verified `residual.dddmp` remains the authoritative artifact;
`bdec check` and `emit-sva` are unaffected. This matches the design spec §6
policy: "Bridge tools missing or failing → escalate reports and leaves out/
untouched."

**How the residual got there — the `-1` contract.** Library phase functions
return `-1` on unrecoverable CUDD failure: the peelers
`BdecPeelConstants`/`BdecPeelEquivalences`/`BdecPeelDetermined`/
`BdecPeelFixpoint` (`src/bdec_peel.h:12-15`), the DSD splitters
(`src/bdec_dsd.h:13,25`), and `BdecBidecompose` (`src/bdec_bidec.h:16`,
"r may then hold partial" results). A
CUDD call returning NULL (memout) means *abandon that split attempt, send
the block to residual* — never crash, never emit an unverified constraint.
The pipeline therefore always terminates exact; the worst case is
`{residual: F}` with zero decomposition, and phase 3 is precisely the
recovery path for whatever that policy accumulated.

**Never weaken.** The same principle as `BdecSvaEmit`'s `-1` contract
(`src/bdec_sva.h:21-26`: a partial assumption set is semantically *weaker*,
i.e. unsound — hard-stop, never emit a subset) applies in the bridge: a
`BlifError` mid-parse aborts before anything is written; there is no partial
`escalate.sva`. Likewise the cec gate failing means *no* output, not a
best-effort one.

**Graceful skip.** `tests/t_escalate.sh:17` exits 0 with `skip: no abc` when
ABC is not installed, and runs the bridge only if `residual.dddmp` exists
(`:19`) — the escalate path is strictly optional.

## 7. Limitations & design notes

- **Discovered ABC quirk — `cec` exits 0 on verification failure.** ABC's
  exit status reflects command-processing success, not the verification
  verdict; `Networks are NOT EQUIVALENT.` still exits 0. The gate therefore
  string-matches stdout for `"Networks are equivalent"` (`cec_equivalent`,
  `:107-111`; classifier behavior pinned by
  `test_abc_cutenum.py:83-99`, including the banner-prefixed and garbage
  cases) *in addition to* requiring exit 0. If a future ABC rewords the
  message, the gate fails closed (exit 1, nothing written) — safe, but
  the match string would need updating. Fixed in commit `c508733`.
- **On-set covers only (v1).** A cover row with output column `0` aborts
  with a clear error (`:88-90`). ABC writes on-set covers for mapped
  networks, so this is a defensive guard, not an expected path — but a BLIF
  from another producer may legitimately use off-set covers and will be
  rejected.
- **Net names trusted verbatim.** ABC nets (`new_n5_`, …) are assumed to be
  legal SVA identifiers; no sanitization or escaping is performed (same
  caller-supplies-legal-names contract as `BdecSvaEmit`,
  `src/bdec_sva.h:14-18`). Primary inputs are safe by construction
  (`v<idx>`).
- **No re-import, no manifest update.** The design spec §5 envisioned the
  bridge "writ[ing] new blocks plus a shrunk residual back into out/ and
  updat[ing] the manifest"; the implementation instead emits a *side
  artifact* consumed as SVA wires. Consequences: `bdec check` and the z3
  cross-check never see the escalated form (its only verification is the
  per-run cec gate), `manifest.json` does not list it, and the aux variables
  exist solely on the SVA side — they are never DDDMP blocks or CUDD
  variables.
- **Whole-mapping take.** The spec's cut-enumeration idea (pick high-reuse
  cut functions, introduce aux vars selectively) was simplified: *every* LUT
  in the mapping becomes an aux definition, with no reuse scoring or cut
  selection. Simpler and exact, but the aux-variable count is whatever the
  mapper produces.
- **Single output assumed** (`render_sva`, `:116-117`) — valid because the
  residual is always one root BDD, but the parser would mis-render
  multi-output BLIF from other sources.
- **No subprocess timeouts.** Neither the mapping nor the cec call is
  time-bounded; a hung ABC hangs the bridge. The C pipeline's `timeout_ms`
  (`BdecOptions`, `src/bdec.h:28`, CLI flag `--timeout-ms` — a
  whole-pipeline CUDD time limit) does not extend here.
- **Escalation ≠ proof of non-decomposability.** The residual is only what
  *binary* projection splitting under `max_shared` failed on. The worked
  example shows the gap: `AMO(v1,v2,v3)` has an exact 3-way conjunctive form
  over the original vocabulary (`AMO(v1,v2) ∧ AMO(v1,v3) ∧ AMO(v2,v3)`, each
  conjunct a ∃-projection) that pairwise splitting cannot reach. Escalation
  is a heuristic recovery for the splitter's blind spots, not evidence that
  no original-vocabulary decomposition exists.
- **Craig interpolation deferred** (spec §4: "later, optional"; §8 out of
  scope) — the design slot for CNF-side glue-constraint synthesis when the
  residual is too big to re-import remains a stub.
