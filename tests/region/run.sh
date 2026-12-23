#!/usr/bin/env bash
# Tests and micro-benchmark for runtime/amc_region.h (AMM phase 1).
# Not part of run_all_tests.sh: the header is not wired into the runtime yet.
#
#   tests/region/run.sh            plain, debug + UBSan, ASan + UBSan builds
#   tests/region/run.sh --bench    also run the micro-benchmark (-O2)
#
# Needs gcc and libgc-dev (bdwgc). The ASan build uses the calloc shim in
# tests/region/shim instead of bdwgc (see shim/gc.h).
set -u
cd "$(dirname "$0")/../.." || exit 2
OUT=${OUT:-$(mktemp -d)}
CC=${CC:-gcc}
W="-Wall -Wextra -Wno-unused-parameter -Werror"
SRC="tests/region/test_region.c tests/region/test_region_tu2.c"
fail=0

build_and_run() {   # name, cflags..., -- libs...
    local name=$1; shift
    local cflags=() libs=()
    while [ $# -gt 0 ] && [ "$1" != -- ]; do cflags+=("$1"); shift; done
    [ $# -gt 0 ] && shift
    libs=("$@")
    echo "== $name"
    if ! $CC $W "${cflags[@]}" -Iruntime $SRC -o "$OUT/test_$name" "${libs[@]}" -lpthread; then
        echo "   BUILD FAILED"; fail=1; return
    fi
    if ! "$OUT/test_$name"; then echo "   FAILED"; fail=1; fi
}

build_and_run plain -O2 -- -lgc
UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 \
build_and_run debug_ubsan -O1 -g -DAMC_REGION_DEBUG -fsanitize=undefined -fno-sanitize-recover=all -- -lgc
export ASAN_OPTIONS=detect_leaks=1:abort_on_error=0 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1
build_and_run asan_ubsan -O1 -g -Itests/region/shim -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer --
build_and_run asan_ubsan_debug -O1 -g -DAMC_REGION_DEBUG -Itests/region/shim -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer --

# The ASan build must catch a read of released region memory and a write
# past the end of a region object (amc_region.h poisons both).
if [ -x "$OUT/test_asan_ubsan" ]; then
    for mode in uaf overflow; do
        echo "== asan: $mode is reported"
        if "$OUT/test_asan_ubsan" $mode > "$OUT/$mode.log" 2>&1; then
            echo "   NOT DETECTED"; fail=1
        elif grep -q "use-after-poison" "$OUT/$mode.log"; then
            echo "   ok (use-after-poison)"
        else
            echo "   unexpected failure:"; head -5 "$OUT/$mode.log"; fail=1
        fi
    done
fi

if [ "${1:-}" = --bench ]; then
    echo "== bench"
    $CC -O2 -Iruntime tests/region/bench_region.c -o "$OUT/bench_region" -lgc -lpthread && "$OUT/bench_region" "${BENCH_ALLOCS:-20000000}" || fail=1
fi

[ $fail = 0 ] && echo "region tests: PASS" || echo "region tests: FAIL"
exit $fail
