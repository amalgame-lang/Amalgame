#!/usr/bin/env bash
# ─────────────────────────────────────────────────────
#  tools/bench/json_bench.sh — Json.Parse time and allocation
#
#  Usage: tools/bench/json_bench.sh [amc ...]     (default: ./amc)
#
#  Builds tools/bench/json_bench.am with each compiler given (each one
#  links its own stdlib) and runs it. Give two compilers to compare,
#  e.g. an installed release and this checkout:
#      tools/bench/json_bench.sh ~/.local/bin/amc ./amc
# ─────────────────────────────────────────────────────
set -e
cd "$(dirname "$0")/../.."
. tests/lib/tmp.sh   # amc_mktemp_dir (portable scratch dir)
OUT=$(amc_mktemp_dir amc-json-bench)
trap 'rm -rf "$OUT"' EXIT

[ $# -gt 0 ] || set -- ./amc
i=0
for AMC in "$@"; do
    i=$((i + 1))
    echo "── $AMC ($("$AMC" --version | head -1)) ──"
    "$AMC" build tools/bench/json_bench.am -o "$OUT/json_bench_$i" > "$OUT/build_$i.log" 2>&1 \
        || { cat "$OUT/build_$i.log"; exit 1; }
    "$OUT/json_bench_$i"
done
