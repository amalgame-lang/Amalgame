#!/usr/bin/env bash
# AMM phase 4: run the @amm samples with region checks on.
#   1. gcc, real bdwgc, -DAMC_REGION_DEBUG (released memory = 0xDD), UBSan
#   2. clang (or $CLANG), ASan + UBSan + -DAMC_REGION_DEBUG, GC shim
#      (tools/amm-check/shim): any read of a released region is reported
# Each run must print no [FAIL] and exit 0. Run from the repo root after
# building ./amc.   CLANG=~/tools/llvm/bin/clang tools/amm-check/asan.sh
set -u
cd "$(dirname "$0")/../.." || exit 2
CLANG=${CLANG:-clang}
OUT=${OUT:-$(mktemp -d)}
SAMPLES=${SAMPLES:-"amm_codegen amm_region_exits amm_lifetime amm_request amm_variant fmt_amm"}
LIBS="-lgc -lm -lz -ldl -lpthread"
fail=0
for s in $SAMPLES; do
    if ! ./amc "tests/samples/$s.am" -o "$OUT/$s" --quiet > "$OUT/$s.amc.log" 2>&1; then
        echo "!! $s: amc failed"; cat "$OUT/$s.amc.log"; fail=1; continue
    fi
    echo "== $s (gcc, bdwgc, debug + UBSan)"
    if gcc -O1 -g -DAMC_REGION_DEBUG -fsanitize=undefined -fno-sanitize-recover=all -w -Iruntime "$OUT/$s.c" $LIBS -o "$OUT/$s.ubsan"; then
        UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 "$OUT/$s.ubsan" > "$OUT/$s.ubsan.log" 2>&1
        rc=$?
        if [ $rc != 0 ] || grep -q "\[FAIL\]" "$OUT/$s.ubsan.log"; then echo "   FAILED (exit $rc)"; tail -20 "$OUT/$s.ubsan.log"; fail=1; else echo "   ok ($(grep -c '\[PASS\]' "$OUT/$s.ubsan.log") PASS)"; fi
    else
        echo "   BUILD FAILED"; fail=1
    fi
    echo "== $s ($CLANG, ASan + UBSan + debug, GC shim)"
    if $CLANG -O1 -g -DAMC_REGION_DEBUG -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -w \
            -Itools/amm-check/shim -Iruntime "$OUT/$s.c" $LIBS -o "$OUT/$s.asan"; then
        ASAN_OPTIONS=detect_leaks=0:abort_on_error=0 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 "$OUT/$s.asan" > "$OUT/$s.asan.log" 2>&1
        rc=$?
        if [ $rc != 0 ] || grep -q "\[FAIL\]" "$OUT/$s.asan.log"; then echo "   FAILED (exit $rc)"; tail -30 "$OUT/$s.asan.log"; fail=1; else echo "   ok ($(grep -c '\[PASS\]' "$OUT/$s.asan.log") PASS)"; fi
    else
        echo "   BUILD FAILED"; fail=1
    fi
done
# Negative control: a read after release (through raw C) must be caught.
echo "== uaf control (ASan must report it)"
if ./amc tools/amm-check/uaf.am -o "$OUT/uaf" --quiet > "$OUT/uaf.amc.log" 2>&1 \
   && $CLANG -O1 -g -fsanitize=address -fno-omit-frame-pointer -w -Itools/amm-check/shim -Iruntime "$OUT/uaf.c" $LIBS -o "$OUT/uaf.asan"; then
    if ASAN_OPTIONS=detect_leaks=0 "$OUT/uaf.asan" > "$OUT/uaf.log" 2>&1; then echo "   NOT DETECTED"; fail=1
    elif grep -q "use-after-poison" "$OUT/uaf.log"; then echo "   ok (use-after-poison)"
    else echo "   unexpected:"; head -5 "$OUT/uaf.log"; fail=1; fi
else
    echo "   BUILD FAILED"; cat "$OUT/uaf.amc.log"; fail=1
fi

[ $fail = 0 ] && echo "amm-check: PASS" || echo "amm-check: FAIL"
exit $fail
