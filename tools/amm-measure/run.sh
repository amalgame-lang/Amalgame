#!/bin/bash
# AMM step 0: per-request allocation survival on the reference server (refapp).
#   run.sh survive read|write    boundary tracking (allocsurv.so), one keep-alive client
#   run.sh time    read|write    GC time share under wrk load (no tracking)
#   run.sh plain   read|write    same wrk load without the preload (throughput baseline)
# Requires: refapp binary (REFAPP_BIN), local PostgreSQL with the refapp schema
# (PG* env), wrk (WRK) for the time mode. Results go to $OUT.
set -u
MODE=${1:-survive}; ROUTE=${2:-read}
HERE=$(cd "$(dirname "$0")" && pwd)
OUT=${OUT:-$HOME/ammmeasure/out}; mkdir -p "$OUT"
BIN=${REFAPP_BIN:-$HOME/refapp/refapp/refapp}
WRK=${WRK:-$HOME/tools/wrk/wrk}
P=${PORT:-18099}; U=http://127.0.0.1:$P
SKIP=${SKIP:-200}; MEASURE=${MEASURE:-2000}; AGE=${AGE:-16}
export LD_LIBRARY_PATH=${LD_LIBRARY_PATH:-$HOME/local/usr/lib/x86_64-linux-gnu}
export PGHOST=${PGHOST:-127.0.0.1} PGPORT=${PGPORT:-5432} PGDATABASE=${PGDATABASE:-refapp}

gcc -O2 -g -shared -fPIC -o "$OUT/allocsurv.so" "$HERE/allocsurv.c" -ldl -lgc || exit 1
gcc -O2 -o "$OUT/reqloop" "$HERE/reqloop.c" || exit 1

R=$OUT/${MODE}_${ROUTE}.txt; rm -f "$R"
cd "$(dirname "$BIN")"
PRE=$OUT/allocsurv.so; [ "$MODE" = plain ] && PRE=   # plain: no preload, throughput baseline
LD_PRELOAD=$PRE ALLOCSURV_MODE=$MODE ALLOCSURV_PORT=$P ALLOCSURV_OUT=$R \
  ALLOCSURV_SKIP=$SKIP ALLOCSURV_MEASURE=$MEASURE ALLOCSURV_AGE=$AGE \
  REFAPP_PORT=$P REFAPP_WORKERS=1 "$BIN" > "$OUT/srv_${MODE}_${ROUTE}.log" 2>&1 &
SPID=$!
for i in $(seq 100); do curl -s -o /dev/null $U/healthz && break; sleep 0.1; done

SID=""
if [ "$ROUTE" = write ]; then
  curl -s -o /dev/null -H 'Content-Type: application/json' -d '{"name":"bench","password":"bench-password"}' $U/api/register
  SID=$(curl -s -D - -o /dev/null -H 'Content-Type: application/json' -d '{"name":"bench","password":"bench-password"}' $U/api/login \
        | grep -i '^set-cookie:' | sed 's/^[^:]*: *//; s/;.*//' | tr -d '\r')
  [ -n "$SID" ] || { echo "login failed"; kill $SPID; exit 1; }
fi

if [ "$MODE" = survive ]; then
  # +8 boundaries after the aging window so the last measured request is fully aged
  N=$((SKIP + MEASURE + AGE + 8))
  "$OUT/reqloop" $P $N $ROUTE "$SID"
else
  if [ "$ROUTE" = write ]; then
    printf 'wrk.method = "POST"\nwrk.body = %s\nwrk.headers["Content-Type"] = "application/json"\nwrk.headers["Cookie"] = "%s"\n' \
      "'{\"body\":\"written by the benchmark\"}'" "$SID" > "$OUT/write.lua"
    "$WRK" -t4 -c128 -d5s -s "$OUT/write.lua" $U/api/notes > /dev/null   # warm-up
    [ "$MODE" = time ] && { kill -USR1 $SPID; sleep 0.2; curl -s -o /dev/null $U/healthz; }   # snapshot at the next allocation
    "$WRK" -t4 -c128 -d${DURATION:-15}s --latency -s "$OUT/write.lua" $U/api/notes > "$OUT/wrk_${ROUTE}.txt"
    [ "$MODE" = time ] && { kill -USR1 $SPID; sleep 0.2; curl -s -o /dev/null $U/healthz; }   # snapshot at the next allocation
  else
    printf 'math.randomseed(42)\nrequest = function() return wrk.format("GET", "/bench/note/" .. math.random(1, 10000)) end\n' > "$OUT/read.lua"
    "$WRK" -t4 -c128 -d5s -s "$OUT/read.lua" $U > /dev/null
    [ "$MODE" = time ] && { kill -USR1 $SPID; sleep 0.2; curl -s -o /dev/null $U/healthz; }   # snapshot at the next allocation
    "$WRK" -t4 -c128 -d${DURATION:-15}s --latency -s "$OUT/read.lua" $U > "$OUT/wrk_${ROUTE}.txt"
    [ "$MODE" = time ] && { kill -USR1 $SPID; sleep 0.2; curl -s -o /dev/null $U/healthz; }   # snapshot at the next allocation
  fi
fi
sleep 0.5
kill -INT $SPID; for i in $(seq 30); do kill -0 $SPID 2>/dev/null || break; sleep 0.1; done; kill -KILL $SPID 2>/dev/null
if [ "$MODE" = plain ]; then grep -E "Requests/sec|requests in|Latency|99%" "$OUT/wrk_${ROUTE}.txt"; exit 0; fi
[ -f "$R" ] || { echo "no result file"; tail "$OUT/srv_${MODE}_${ROUTE}.log"; exit 1; }
if [ "$MODE" = survive ]; then
  python3 "$HERE/report.py" "$R" "$BIN" > "$OUT/report_${ROUTE}.md"
  cat "$OUT/report_${ROUTE}.md"
else
  # deltas between the two snapshots taken around the measured wrk run
  awk 'FNR==NR{a[$1]=$2;next}{b[$1]=$2}END{
    w=b["wall_ms"]-a["wall_ms"]; c=b["cpu_ms"]-a["cpu_ms"]; g=b["gc_ms"]-a["gc_ms"]; n=b["total_allocs"]-a["total_allocs"]; al=b["alloc_ms"]-a["alloc_ms"];
    printf "window_wall_ms %.0f\nwindow_cpu_ms %.0f\nwindow_gc_ms %.0f\ngc_cycles %d\nallocs %d\ngc_share_of_wall %.1f%%\ngc_share_of_cpu %.1f%%\nalloc_ms_incl_gc %.0f\nallocator_share_of_cpu %.1f%%\nparallel_markers %s\nheap_size %s\n",
      w, c, g, b["gc_cycles"]-a["gc_cycles"], n, 100*g/w, 100*g/c, al, 100*al/c, b["parallel_markers"], b["heap_size"] }' "$R.0" "$R.1"
  grep -E "Requests/sec|requests in|Latency|99%" "$OUT/wrk_${ROUTE}.txt"
fi
