#!/bin/sh
set -e
BDEC=$1
BRIDGE=$2
OUT=$(mktemp -d)
trap 'rm -rf $OUT' EXIT

# dump-blif works without abc:
$BDEC gen-test $OUT/F.dddmp
$BDEC dump-blif $OUT/F.dddmp -o $OUT/F.blif
grep -q "\.model" $OUT/F.blif
grep -q "\.names" $OUT/F.blif
# inputs are synthesized v<idx> names (bare numerals are not SVA identifiers)
grep -q "^\.inputs v0" $OUT/F.blif

# escalate path requires abc:
command -v abc >/dev/null 2>&1 || { echo "skip: no abc"; exit 0; }
$BDEC decompose $OUT/F.dddmp -o $OUT/d --max-support 2 --no-pattern
if [ -f $OUT/d/residual.dddmp ]; then
  python3 $BRIDGE/abc_cutenum.py $OUT/d --bdec $BDEC
  test -f $OUT/d/escalate.sva
  grep -q "assume property" $OUT/d/escalate.sva
fi
echo ok
