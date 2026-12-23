#!/bin/bash
# AMM phase 2: RSS of the reference server under a long fixed-rate mixed
# load (same load as tools/amm-measure/rss.sh: one worker, wrk -t2 -c20,
# 10 ms between requests per connection, 80 % GET /bench/note/:id, 20 %
# POST /api/notes with a session cookie). Several servers can run at once
# on different ports.
# usage: rss.sh <label> <refapp binary> <AMM_REGIONS 0|1> <port>
#   env: SECS (600), GCENV (extra GC settings, e.g. "GC_INITIAL_HEAP_SIZE=16M"),
#        PGUSER / PGPASSWORD, OUT
L=$1; BIN=$2; REG=$3; P=$4; SECS=${SECS:-600}; U=http://127.0.0.1:$P
OUT=${OUT:-$HOME/ammphase2/rss}; mkdir -p $OUT
export LD_LIBRARY_PATH=${LD_LIBRARY_PATH:-$HOME/local/usr/lib/x86_64-linux-gnu}
export PGHOST=${PGHOST:-127.0.0.1} PGPORT=${PGPORT:-5432} PGDATABASE=${PGDATABASE:-ammrefapp2}
cd "$(dirname "$BIN")"
env $GCENV GC_PRINT_STATS=1 AMM_REGIONS=$REG AMM_REPORT=1 REFAPP_PORT=$P REFAPP_WORKERS=1 "$BIN" > $OUT/srv_$L.log 2>&1 &
SPID=$!
for i in $(seq 100); do curl -s -o /dev/null $U/healthz && break; sleep 0.1; done
curl -s -o /dev/null -H 'Content-Type: application/json' -d '{"name":"rss","password":"bench-password"}' $U/api/register
SID=$(curl -s -D - -o /dev/null -H 'Content-Type: application/json' -d '{"name":"rss","password":"bench-password"}' $U/api/login | grep -i '^set-cookie:' | sed 's/^[^:]*: *//; s/;.*//' | tr -d '\r')
[ -n "$SID" ] || { echo login failed; kill $SPID; exit 1; }
cat > $OUT/mixed_$L.lua <<LUA
math.randomseed(7)
local cookie = "$SID"
request = function()
  if math.random(1, 5) == 1 then
    return wrk.format("POST", "/api/notes", {["Content-Type"]="application/json", ["Cookie"]=cookie}, '{"body":"written by the rss run"}')
  end
  return wrk.format("GET", "/bench/note/" .. math.random(1, 10000))
end
delay = function() return 10 end
LUA
echo "t_s rss_kb" > $OUT/rss_$L.txt
echo "0 $(awk '/VmRSS/{print $2}' /proc/$SPID/status)" >> $OUT/rss_$L.txt
~/tools/wrk/wrk -t2 -c20 -d${SECS}s --latency -s $OUT/mixed_$L.lua $U > $OUT/wrk_$L.txt &
WPID=$!
for t in $(seq 10 10 $SECS); do sleep 10; echo "$t $(awk '/VmRSS/{print $2}' /proc/$SPID/status)" >> $OUT/rss_$L.txt; done
wait $WPID
sleep 30; echo "idle+30 $(awk '/VmRSS/{print $2}' /proc/$SPID/status)" >> $OUT/rss_$L.txt
kill -INT $SPID; for i in $(seq 30); do kill -0 $SPID 2>/dev/null || break; sleep 0.1; done; kill -KILL $SPID 2>/dev/null
RS=$(awk 'NR>2 && $1 != "idle+30" { if (min == "" || $2 < min) min = $2; if ($2 > max) max = $2 } END { print "rss_min_kb=" min " rss_max_kb=" max }' $OUT/rss_$L.txt)
echo "RESULT label=$L regions=$REG gcenv=${GCENV:-default} $(awk '/Requests\/sec/{print "rps=" $2} $1=="99%"{print "p99=" $2} /requests in/{print "requests=" $1}' $OUT/wrk_$L.txt | tr '\n' ' ') $RS rss_idle_kb=$(awk '$1=="idle+30"{print $2}' $OUT/rss_$L.txt) collections=$(grep -c '^Complete collection' $OUT/srv_$L.log) heap_kib=$(grep -E '^GC #' $OUT/srv_$L.log | tail -1 | grep -oE 'heap [0-9]+ KiB' | grep -oE '[0-9]+') inuse=$(grep -E '^In-use heap' $OUT/srv_$L.log | tail -1 | sed -E 's/.*\(([0-9]+) KiB pointers \+ ([0-9]+) KiB other\).*/\1+\2KiB/')"
