#!/usr/bin/env bash
# AMM non-regression: the C generated for every tests/samples/*.am without
# @amm must be byte-identical between a reference amc (a release) and ./amc.
#   REF_AMC=~/.local/bin/amc tools/amm-check/cdiff.sh [--target=cortex-m3]
# Samples the reference cannot compile (newer syntax) are reported apart.
set -u
cd "$(dirname "$0")/../.." || exit 2
REF_AMC=${REF_AMC:-amc}
EXTRA=${1:-}
OUT=${OUT:-$(mktemp -d)}
mkdir -p "$OUT/ref" "$OUT/new"
same=0; diff=0; refonly=0; newonly=0; none=0; amm=0
for f in tests/samples/*.am; do
    n=$(basename "$f" .am)
    if head -5 "$f" | grep -q "^@amm"; then amm=$((amm+1)); continue; fi
    timeout 60 "$REF_AMC" $EXTRA "$f" -o "$OUT/ref/$n" --quiet > /dev/null 2>&1
    timeout 60 ./amc $EXTRA "$f" -o "$OUT/new/$n" --quiet > /dev/null 2>&1
    a="$OUT/ref/$n.c"; b="$OUT/new/$n.c"
    if [ -f "$a" ] && [ -f "$b" ]; then
        if cmp -s "$a" "$b"; then same=$((same+1)); else diff=$((diff+1)); echo "DIFF $n"; fi
    elif [ -f "$b" ]; then newonly=$((newonly+1)); echo "new amc only: $n"
    elif [ -f "$a" ]; then refonly=$((refonly+1)); echo "REFERENCE ONLY: $n"
    else none=$((none+1)); fi
done
echo "identical=$same different=$diff new-only=$newonly reference-only=$refonly neither=$none @amm-skipped=$amm"
[ $diff = 0 ] && [ $refonly = 0 ]
