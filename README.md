# cudd_opt — `bdec`: exact relational decomposition of CUDD BDD constraints

`bdec` is a C library and CLI that takes a constraint BDD `F(x1..xn)` (a
characteristic function that must be TRUE) and decomposes it **exactly**
into a conjunction of relational sub-constraints, each over a small subset
of the support variables:

```
F  ≡  C₁ ∧ C₂ ∧ … ∧ Cₖ ∧ R
```

Each `Cᵢ` has small support (default ≤ 8 variables); the residual `R` holds
whatever does not factor and may be absent. The decomposition is exact —
mechanically verified, no information loss, no over-approximation — and can
be rendered as SystemVerilog `assume property (...)` lines.

## Why

A symbolic simulator accumulates architectural design constraints from
multi-cycle sequential SVA assumptions. The conjoined constraint BDD grows
each cycle and eventually blows up CUDD. `bdec` finds the relational
structure hidden in that monolithic BDD, with two downstream uses:

1. **Symbolic simulation:** replace one monolithic BDD constraint with a
   network of small BDDs to avoid blowup during image computation.
2. **SVA assumption extraction:** each `Cᵢ` is implied by `F`, so each can
   be emitted as `assume property (...)` to divide and conquer design
   verification. Exactness means the assumption set is also complete — it
   constrains the environment to exactly `F`, no more and no less.

Scale target: 100–1k support variables, BDDs up to ~10M nodes.

## How it works

A cost-cascaded pipeline; every phase preserves the exactness invariant
`C₁ ∧ … ∧ Cₖ ∧ R ≡ F`, checked by CUDD pointer compares (ROBDD canonicity
makes equivalence a free pointer test):

| Phase | What | Where |
|-------|------|-------|
| 0 | Peel forced constants, forced equivalences, Skolem-determined variables (fixpoint) | `src/bdec_peel.c` |
| 1 | Exact disjoint AND-splits: interaction-graph components + order-boundary probes | `src/bdec_dsd.c`, `src/bdec_partition.c` |
| 2 | Conjunctive bi-decomposition with shared variables | `src/bdec_bidec.c` |
| 3 | Offline residual escalation via ABC LUT mapping (optional, Python bridge) | `bridge/abc_cutenum.py` |
| 4 | Pattern recognition (eq, parity, one-hot, …) + SVA emission | `src/bdec_pattern.c`, `src/bdec_sva.c` |

Full per-pass documentation with theory and proofs:
[`docs/algorithms/README.md`](docs/algorithms/README.md). Design spec:
[`docs/superpowers/specs/2026-06-10-bdd-relational-decomposition-design.md`](docs/superpowers/specs/2026-06-10-bdd-relational-decomposition-design.md).

## Features

- **Exact by construction** — failed splits land in the residual; the worst
  case is zero decomposition, never a wrong one. `result->exact` is set
  only after mechanical verification.
- **Triple verification cascade** — in-manager pointer compare
  (`Bdec_Verify`), independent re-check from disk artifacts in a fresh
  manager (`bdec check`), and an optional Z3 cross-check via a node-wise
  SMT2 encoding (`bdec emit-smt2` + `bridge/z3_check.py`).
- **Readable SVA output** — recognized patterns print as named relations
  (`x == y`, `$onehot({...})`, reduction XOR); everything else falls back
  to an exact sum-of-products from BDD path cubes.
- **Self-contained artifacts** — DDDMP in, a directory of re-importable
  per-block DDDMP files plus `blocks.txt` / `manifest.json` out; every
  consumer re-verifies before trusting disk.
- **ABC escalation bridge** — residuals that resist conjunctive splitting
  are re-encoded as small LUT definitions over auxiliary variables,
  equivalence-checked by ABC `cec`.
- **Library-first** — the CLI is the same library wrapped in file IO;
  in-process integrators link `libbdec` and call `Bdec_Decompose` directly.
  Only dependency: CUDD (vendored as a submodule).

## Building

Requirements:

- CMake ≥ 3.20 and a C11 compiler
- `make` + autotools toolchain (the vendored CUDD submodule is built via its
  own `configure`/`make`, driven automatically by CMake `ExternalProject`)
- Python 3 (optional: bridge scripts and one unit test)
- [`just`](https://github.com/casey/just) (optional convenience wrapper)

```sh
git clone --recursive https://github.com/<you>/cudd_opt.git
cd cudd_opt

just configure   # cmake -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo
just build       # cmake --build build -j
just test        # ctest --test-dir build --output-on-failure
```

Without `just`, run the underlying commands directly:

```sh
cmake -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j
ctest --test-dir build --output-on-failure
```

The test suite registers 18 ctest tests: 13 C unit/fuzz tests, 4 shell
end-to-end tests (CLI, emitters, escalate, golden SVA diff), and 1 Python
unittest for the BLIF parser in the bridge. Tests that need external tools
(`abc`, `z3`) skip gracefully when those are not on `PATH`.

The CLI binary lands at `build/bdec`; the static library at
`build/libbdec.a` (CUDD is built into `build/cudd-install/`).

## CLI usage

```
bdec <decompose|check|gen-test|emit-sva|emit-smt2|dump-blif> ...
```

A complete round trip, using the built-in test fixture
(`onehot(x0..x3) ∧ (x4 ≡ x5)`):

```sh
# 1. generate a test input BDD (DDDMP text format)
build/bdec gen-test F.dddmp

# 2. decompose into an output directory
build/bdec decompose F.dddmp -o out \
    --max-support 8 --max-shared 4        # defaults, shown for clarity
# prints: blocks=3 residual=no exact=yes
# other flags: --no-pattern (skip tag recognition), --timeout-ms N

# 3. independently re-verify from disk, in a fresh CUDD manager
build/bdec check out
# prints: exact

# 4. emit SVA assumptions; optional -n maps CUDD var indices to signal
#    names (one "<idx> <name>" pair per line; unnamed vars print as v<idx>)
printf '4 a\n5 b\n' > names.txt
build/bdec emit-sva out -o constraints.sva -n names.txt
# constraints.sva starts with: assume property (a == b);

# 5. emit an SMT2 equivalence check and hand it to z3
build/bdec emit-smt2 out -o check.smt2
z3 check.smt2        # expect: unsat  (decomposition exact)

# extra: dump any BDD to BLIF (used by the ABC escalation bridge)
build/bdec dump-blif out/residual.dddmp -o residual.blif
```

Example `emit-sva` output for the fixture:

```systemverilog
assume property (v4 == v5);
assume property ((!v0 && !v1 && !v2 && v3) | (!v0 && !v1 && v2) | (!v0 && v1) | (v0 && !v1 && !v2 && !v3));
assume property ($onehot0({v1, v2, v3}));
```

`decompose` writes a self-contained artifact directory:

```
out/
├── F.dddmp          # canonical re-store of the input
├── c0000.dddmp ...  # one file per constraint block
├── residual.dddmp   # only if the decomposition left a residual
├── blocks.txt       # machine-readable: one "<file> <pattern> <phase>" per block
└── manifest.json    # human-readable summary with per-block support sets
```

Exit codes: `0` ok, `1` usage or IO error, `2` not exact (or `check`
mismatch). `check`, `emit-sva`, and `emit-smt2` all re-verify the artifacts
against `F.dddmp` before doing anything, so a tampered or corrupt output
directory is always caught.

## Library API

Link `libbdec.a` (plus CUDD) and include `src/bdec.h`:

```c
#include "bdec.h"

BdecOptions o;
Bdec_DefaultOptions(&o);          /* max_support=8, max_shared=4, ...   */

BdecResult *r = Bdec_Decompose(dd, F, &o);
/* r->c[0..r->n)  constraint BDDs with phase + pattern tag (referenced) */
/* r->residual    unfactored remainder, NULL if none                    */
/* r->exact       set by mechanical verification                       */

DdNode *conj = Bdec_Conjoin(r);   /* referenced AND of all blocks       */
int ok = Bdec_Verify(r, F);       /* conj == F pointer compare          */

Bdec_ResultFree(r);
```

`BdecOptions` carries `max_support` (leaf acceptance), `max_shared`
(bi-decomposition shared-set cap), `max_cubes` (cube sample cap for the
interaction graph), `enable_pattern`, and `timeout_ms` (whole-pipeline CUDD
time limit; on timeout the remaining block goes to the residual and the
result is still exact).

## Bridges (optional, Python)

Both live in `bridge/` and shell out to external tools; neither is required
to build or use the core pipeline.

- **`bridge/z3_check.py <outdir> [--bdec path]`** — independent exactness
  cross-check. Runs `bdec emit-smt2` on the artifact directory and asks Z3
  to refute `F ≢ ⋀Cᵢ ∧ R`. Exit 0 on `unsat` (exact), 1 otherwise, 2 when
  prerequisites (`z3`, `bdec`, outdir) are missing.
- **`bridge/abc_cutenum.py <outdir> [--bdec bdec] [--abc abc] [-K 6]`** —
  phase-3 escalation. Dumps `residual.dddmp` to BLIF, has ABC map it to
  K-input LUTs (`strash; if -K`), equivalence-checks the mapping with
  `cec`, and writes `<outdir>/escalate.sva`: one wire definition per LUT
  plus a root assumption — exact over the extended (aux-variable)
  vocabulary. Exit 0 ok, 1 failure, 2 when prerequisites (`abc`, residual,
  `bdec`) are missing.

## Project status

v1 is complete: phases 0–4, the CLI, both bridges, the verification
cascade, and the full test suite. Deliberately out of scope in v1 (design
spec §8):

- Full Bertacco–Damiani disjoint-support decomposition (v1 uses
  quantification splitting, which finds the same AND-splits).
- Craig interpolation bridge (design slot reserved, stub only).
- Disjunctive (OR) decomposition output — conjunctive only.
- BDD construction from RTL; the input is always an existing BDD.
