#!/usr/bin/env python3
"""Independent exactness cross-check: run z3 on bdec's emit-smt2 output.

Usage: z3_check.py <outdir> [--bdec path/to/bdec]
Exit 0 when z3 reports unsat (decomposition exact), 1 otherwise,
2 when prerequisites are missing (z3, outdir, bdec).
"""
import argparse
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("outdir", type=Path)
    ap.add_argument("--bdec", default="bdec")
    args = ap.parse_args()

    if shutil.which("z3") is None:
        print("z3_check: z3 not found on PATH", file=sys.stderr)
        return 2
    if not (args.outdir / "blocks.txt").exists():
        print(f"z3_check: {args.outdir} is not a bdec output dir",
              file=sys.stderr)
        return 2

    with tempfile.NamedTemporaryFile(suffix=".smt2", delete=False) as tf:
        smt2 = Path(tf.name)
    try:
        try:
            subprocess.run([args.bdec, "emit-smt2", str(args.outdir),
                            "-o", str(smt2)], check=True)
        except FileNotFoundError:
            print(f"z3_check: bdec binary not found: {args.bdec}",
                  file=sys.stderr)
            return 2
        except subprocess.CalledProcessError as e:
            print(f"z3_check: bdec emit-smt2 failed (exit {e.returncode})",
                  file=sys.stderr)
            return 2
        out = subprocess.run(["z3", str(smt2)], capture_output=True,
                             text=True, check=False).stdout.strip()
        if out == "unsat":
            print("z3_check: unsat — decomposition exact")
            return 0
        print(f"z3_check: NOT exact (z3 said: {out})", file=sys.stderr)
        return 1
    finally:
        smt2.unlink(missing_ok=True)


if __name__ == "__main__":
    sys.exit(main())
