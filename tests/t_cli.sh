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
# --max-shared 4 is the default and --timeout-ms 60000 never fires here:
# both only exercise option plumbing (incl. CUDD time-limit set/unset)
$BDEC gen-test $OUT/F.dddmp
$BDEC decompose $OUT/F.dddmp -o $OUT/d --max-support 4 --max-shared 4 --timeout-ms 60000
test -f $OUT/d/manifest.json
test -f $OUT/d/blocks.txt
test -f $OUT/d/F.dddmp
head -1 $OUT/d/blocks.txt | grep -q '^# count=' || {
  echo "FAIL: blocks.txt missing count header"; exit 1; }
$BDEC check $OUT/d
cp $OUT/d/blocks.txt $OUT/d/blocks_full.txt

# tamper 1: drop last block line, keep stale header -> count mismatch (exit 1)
sed '$d' $OUT/d/blocks_full.txt > $OUT/d/blocks.txt
rc=0; $BDEC check $OUT/d 2>/dev/null || rc=$?
if [ "$rc" -ne 1 ]; then
  echo "FAIL: expected exit 1 on count mismatch, got $rc"; exit 1
fi

# tamper 2: truncate to one block but fix up the header -> count guard
# passes, conjunction check itself catches it (exit 2)
printf '# count=1\n' > $OUT/d/blocks.txt
sed -n '2p' $OUT/d/blocks_full.txt >> $OUT/d/blocks.txt
rc=0; $BDEC check $OUT/d 2>/dev/null || rc=$?
if [ "$rc" -ne 2 ]; then
  echo "FAIL: expected exit 2 on truncated conjunction, got $rc"; exit 1
fi

cp $OUT/d/blocks_full.txt $OUT/d/blocks.txt
$BDEC check $OUT/d
echo ok
