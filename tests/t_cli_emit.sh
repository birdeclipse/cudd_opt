#!/bin/sh
set -e
BDEC=$1
OUT=$(mktemp -d)
trap 'rm -rf $OUT' EXIT

$BDEC gen-test $OUT/F.dddmp
$BDEC decompose $OUT/F.dddmp -o $OUT/d --max-support 4

$BDEC emit-sva $OUT/d -o $OUT/c.sva
grep -q "assume property" $OUT/c.sva

$BDEC emit-smt2 $OUT/d -o $OUT/c.smt2
grep -q "(check-sat)" $OUT/c.smt2

# names file: map var indices to names, check substitution
printf '0 alpha\n4 beta\n' > $OUT/names.txt
$BDEC emit-sva $OUT/d -o $OUT/c2.sva -n $OUT/names.txt
grep -q "alpha" $OUT/c2.sva
grep -q "beta" $OUT/c2.sva

# residual: inexact-leaf decomposition keeps an exact residual block;
# emit-sva must mark it, emit-smt2 must still produce a full check
$BDEC decompose $OUT/F.dddmp -o $OUT/dr --max-support 2 --no-pattern
test -f $OUT/dr/residual.dddmp
$BDEC emit-sva $OUT/dr -o $OUT/cr.sva
grep -q "// residual" $OUT/cr.sva
$BDEC emit-smt2 $OUT/dr -o $OUT/cr.smt2
grep -q "(check-sat)" $OUT/cr.smt2

# z3 cross-check only when z3 on PATH
if command -v z3 >/dev/null 2>&1; then
  test "$(z3 $OUT/c.smt2)" = "unsat"
fi
echo ok
