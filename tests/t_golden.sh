#!/bin/sh
# Golden end-to-end: gen-test -> decompose -> emit-sva must byte-match
# the checked-in golden file. Regenerate (after an intentional output
# change) by re-running this pipeline and copying c.sva over $2.
set -e
BDEC=$1
GOLDEN=$2
OUT=$(mktemp -d)
trap 'rm -rf $OUT' EXIT
$BDEC gen-test $OUT/F.dddmp
$BDEC decompose $OUT/F.dddmp -o $OUT/d --max-support 4
$BDEC emit-sva $OUT/d -o $OUT/c.sva
diff -u $GOLDEN $OUT/c.sva
echo ok
