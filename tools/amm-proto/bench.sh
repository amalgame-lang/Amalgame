#!/bin/bash
# AMM phase 2: one benchmark run of the reference server.
# usage: bench.sh <label> <refapp binary> <read|write> <AMM_REGIONS 0|1> [perf]
# Load: wrk -t4 -c128 (CONNS overrides the connection count), 5 s warm-up then DURATION (15) s measured, as in
# tools/amm-measure/run.sh. The server runs with GC_PRINT_STATS=1; the
# collections of the measured window are read from its log. With `perf`,
# the window is also sampled (perf record -e cpu-clock) and the share of
# samples per shared object is reported (libgc = allocator + collector).
# Extra GC settings (GC_INITIAL_HEAP_SIZE, ...) pass through the environment.
# PostgreSQL: PGUSER / PGPASSWORD from the environment.
# Output: one line "RESULT label=... key=value ..." on stdout, logs in $OUT.
L=$1; BIN=$2; ROUTE=$3; REG=$4; PERF=${5:-}
OUT=${OUT:-$HOME/ammphase2/bench}; mkdir -p $OUT
WRK=${WRK:-$HOME/tools/wrk/wrk}; PERFBIN=${PERFBIN:-$HOME/local/usr/bin/perf}
export LD_LIBRARY_PATH=${LD_LIBRARY_PATH:-$HOME/local/usr/lib/x86_64-linux-gnu}
export PGHOST=${PGHOST:-127.0.0.1} PGPORT=${PGPORT:-5432} PGDATABASE=${PGDATABASE:-ammrefapp2}
P=${PORT:-18099}; U=http://127.0.0.1:$P; D=${DURATION:-15}
cd "$(dirname "$BIN")"
env GC_PRINT_STATS=1 AMM_REGIONS=$REG AMM_REPORT=1 REFAPP_PORT=$P REFAPP_WORKERS=1 "$BIN" > $OUT/srv_$L.log 2>&1 &
SPID=$!
for i in $(seq 100); do curl -s -o /dev/null $U/healthz && break; sleep 0.1; done
if [ "$ROUTE" = write ]; then
  curl -s -o /dev/null -H 'Content-Type: application/json' -d '{"name":"bench","password":"bench-password"}' $U/api/register
  SID=$(curl -s -D - -o /dev/null -H 'Content-Type: application/json' -d '{"name":"bench","password":"bench-password"}' $U/api/login \
        | grep -i '^set-cookie:' | sed 's/^[^:]*: *//; s/;.*//' | tr -d '\r')
  [ -n "$SID" ] || { echo "login failed"; kill $SPID; exit 1; }
  printf 'wrk.method = "POST"\nwrk.body = %s\nwrk.headers["Content-Type"] = "application/json"\nwrk.headers["Cookie"] = "%s"\n' \
    "'{\"body\":\"written by the benchmark\"}'" "$SID" > $OUT/write_$L.lua
  S=$OUT/write_$L.lua; URL=$U/api/notes
else
  printf 'math.randomseed(42)\nrequest = function() return wrk.format("GET", "/bench/note/" .. math.random(1, 10000)) end\n' > $OUT/read_$L.lua
  S=$OUT/read_$L.lua; URL=$U
fi
C=${CONNS:-128}; T=4; [ $C -lt 4 ] && T=$C
$WRK -t$T -c$C -d5s -s $S $URL > /dev/null
ticks() { awk '{print $14 + $15}' /proc/$SPID/stat; }
L0=$(wc -l < $OUT/srv_$L.log); C0=$(ticks); T0=$(date +%s.%N)
[ -n "$PERF" ] && { $PERFBIN record -q -e cpu-clock -F 1999 -p $SPID -o $OUT/perf_$L.data -- sleep $D > /dev/null 2>&1 & PPID2=$!; }
$WRK -t$T -c$C -d${D}s --latency -s $S $URL > $OUT/wrk_$L.txt
C1=$(ticks); T1=$(date +%s.%N)
[ -n "$PERF" ] && wait $PPID2
RSS=$(awk '/VmRSS/{print $2}' /proc/$SPID/status); HWM=$(awk '/VmHWM/{print $2}' /proc/$SPID/status)
kill -INT $SPID; for i in $(seq 30); do kill -0 $SPID 2>/dev/null || break; sleep 0.1; done; kill -KILL $SPID 2>/dev/null
tail -n +$((L0 + 1)) $OUT/srv_$L.log > $OUT/win_$L.log
GC=$(awk '/^Complete collection took/ { n++; ms += $4 + $6 / 1e6 } END { printf "gc_n=%d gc_ms=%.1f", n, ms }' $OUT/win_$L.log)
HEAP=$(grep -E '^GC #' $OUT/srv_$L.log | tail -1 | grep -oE 'heap [0-9]+ KiB' | grep -oE '[0-9]+')
INUSE=$(grep -E '^In-use heap' $OUT/srv_$L.log | tail -1 | sed -E 's/.*\(([0-9]+) KiB pointers \+ ([0-9]+) KiB other\).*/\1+\2/')
RPS=$(awk '/Requests\/sec/{print $2}' $OUT/wrk_$L.txt)
P99=$(awk '$1=="99%"{print $2}' $OUT/wrk_$L.txt)
P50=$(awk '$1=="50%"{print $2}' $OUT/wrk_$L.txt)
ERR=$(grep -E 'Non-2xx|Socket errors' $OUT/wrk_$L.txt | tr -s ' ' | tr '\n' ';')
CPU=$(awk -v a=$C0 -v b=$C1 -v t0=$T0 -v t1=$T1 'BEGIN { printf "cpu_ms=%.0f wall_ms=%.0f", (b - a) * 10, (t1 - t0) * 1000 }')
PS=""
if [ -n "$PERF" ]; then
  $PERFBIN report -q -i $OUT/perf_$L.data --sort dso --stdio 2>/dev/null > $OUT/perfdso_$L.txt
  $PERFBIN report -q -i $OUT/perf_$L.data --sort sym --stdio 2>/dev/null | head -40 > $OUT/perfsym_$L.txt
  PS=$(awk '/libgc/ { g += $1 } /libc\.so/ { c += $1 } /\[kernel/ { k += $1 } END { printf "libgc=%.1f%% libc=%.1f%% kernel=%.1f%%", g, c, k }' $OUT/perfdso_$L.txt)
fi
echo "RESULT label=$L route=$ROUTE regions=$REG rps=$RPS p50=$P50 p99=$P99 $GC $CPU heap_kib=$HEAP inuse_kib=$INUSE rss_kb=$RSS hwm_kb=$HWM $PS $ERR $(grep '^\[amm\] requests' $OUT/srv_$L.log | grep -oE 'requests=[0-9]+')"
