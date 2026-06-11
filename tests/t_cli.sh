#!/bin/sh
set -e
BDEC=$1
OUT=$(mktemp -d)
trap 'rm -rf $OUT' EXIT

# no input file -> usage error
if $BDEC decompose /nonexistent.dddmp -o $OUT/d 2>/dev/null; then
  echo "FAIL: expected error on missing input"; exit 1
fi

# gen-test writes fixture: onehot(x0..x3) & (x4<->x5)
$BDEC gen-test $OUT/F.dddmp
$BDEC decompose $OUT/F.dddmp -o $OUT/d --max-support 4
test -f $OUT/d/manifest.json
test -f $OUT/d/blocks.txt
test -f $OUT/d/F.dddmp
$BDEC check $OUT/d
# check must FAIL on corrupted decomposition: remove one block line
head -1 $OUT/d/blocks.txt > $OUT/d/blocks_truncated.txt
mv $OUT/d/blocks.txt $OUT/d/blocks_full.txt
mv $OUT/d/blocks_truncated.txt $OUT/d/blocks.txt
if $BDEC check $OUT/d 2>/dev/null; then
  echo "FAIL: check passed on truncated decomposition"; exit 1
fi
mv $OUT/d/blocks_full.txt $OUT/d/blocks.txt
$BDEC check $OUT/d
echo ok
