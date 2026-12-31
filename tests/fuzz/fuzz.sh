#!/usr/bin/env bash
# ─────────────────────────────────────────────────────────────────
#  Fuzzing of src/stdlib/json.am (Json.Parse / Json.Encode)
#
#  Usage: tests/fuzz/fuzz.sh [seconds]      (from anywhere; needs ./amc)
#
#  gcc has no libFuzzer, so the harness links tests/fuzz/amfuzz.c, a small
#  coverage-guided fuzzer driven by gcc's -fsanitize-coverage=trace-pc,
#  under ASan + UBSan. The harness keeps the libFuzzer entry points, so it
#  also builds with `clang -fsanitize=fuzzer` where that exists.
#  Steps: build, replay every seed and regression input (and a generated
#  200 000-level nesting document) — none may crash — then fuzz for N
#  seconds (default 90; 0 = replay only). Exit 1 on any crash, oracle
#  failure (encoded output that does not parse back to the same text) or
#  hang; the input is left in $FUZZ_OUT (default: a temp dir).
#  A long local run: FUZZ_OUT=~/fz tests/fuzz/fuzz.sh 14400
# ─────────────────────────────────────────────────────────────────
set -u
FZ="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$FZ/../.." && pwd)"
SECS="${1:-90}"
AMC="$ROOT/amc"; [ -x "$AMC" ] || AMC="$ROOT/amc.exe"
[ -x "$AMC" ] || { echo "error: no ./amc (run ./build_amc.sh)"; exit 2; }

OUT="${FUZZ_OUT:-$(mktemp -d -t amc-fuzz-XXXXXX)}"
B="$OUT/build"; mkdir -p "$B" "$OUT/corpus" "$OUT/art"
SAN="-fsanitize=address,undefined -fno-sanitize-recover=all"

echo "── building the Json harness ($B) ──"
set -e
(cd "$ROOT" && "$AMC" -o "$B/gen" src/stdlib/json.am "$FZ/json/fuzz_json.am" --quiet > "$B/amc.log" 2>&1) \
    || { cat "$B/amc.log"; exit 1; }
gcc -g -O2 $SAN -c "$FZ/amfuzz.c" -o "$B/amfuzz.o"
gcc -g -O2 $SAN -c "$FZ/gcarena.c" -o "$B/gcarena.o"
# gcshim first: GC_MALLOC → calloc in a per-execution arena that ASan sees.
gcc -g -O1 -fno-omit-frame-pointer -DAMFUZZ_GC_ARENA -w -I"$FZ/gcshim" -I"$ROOT/runtime" -I"$B" \
    $SAN -fsanitize-coverage=trace-pc,trace-cmp -c "$FZ/json/fuzz_json.c" -o "$B/fuzz_json.o"
gcc $SAN "$B/fuzz_json.o" "$B/amfuzz.o" "$B/gcarena.o" -lgc -lm -lpthread -ldl -o "$B/fuzz_json"
set +e

fail=0
head -c 200000 /dev/zero | tr '\0' '[' > "$B/nesting-200000"
if "$B/fuzz_json" "$FZ"/json/regressions/* "$FZ"/json/seeds/* "$B/nesting-200000" > "$OUT/replay.log" 2>&1; then
    echo "PASS replay ($(ls "$FZ"/json/regressions "$FZ"/json/seeds | wc -l) inputs + 200 000-level nesting)"
else
    echo "FAIL replay"; tail -40 "$OUT/replay.log"; fail=1
fi

if [ "$SECS" -gt 0 ] && [ $fail -eq 0 ]; then
    echo "── fuzzing Json.Parse for ${SECS}s ──"
    "$B/fuzz_json" -max_len=16384 -max_total_time="$SECS" -timeout=10 -rss_limit_mb=3072 \
        -dict="$FZ/json/json.dict" -artifact_prefix="$OUT/art/" \
        "$OUT/corpus" "$FZ/json/seeds" "$FZ/json/regressions" > "$OUT/fuzz.log" 2>&1
    if [ -n "$(ls "$OUT/art")" ]; then
        echo "FAIL fuzz: $(ls "$OUT/art" | tr '\n' ' ')"
        tail -40 "$OUT/fuzz.log"
        fail=1
    else
        echo "PASS fuzz: $(grep -o 'amfuzz-stat done execs=[0-9]*' "$OUT/fuzz.log" | sed 's/.*=//') execs, $(grep '^#DONE' "$OUT/fuzz.log" | cut -f2)"
    fi
fi
[ $fail -eq 0 ] && echo "fuzz: clean" || echo "fuzz: FAILED (inputs in $OUT)"
exit $fail
