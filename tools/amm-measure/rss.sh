#!/bin/bash
# RSS under a long fixed-rate mixed load (AMM baseline for phase 2).
#   rss.sh <label> [refapp binary]
# 80 % GET /bench/note/:id, 20 % POST /api/notes (session cookie), wrk with
# CONNS connections, each waiting DELAY_MS between requests (~1 800 req/s
# with the defaults). VmRSS is sampled every 10 s, then once more 30 s after
# the load stops. Results: $OUT/rss_<label>.txt, $OUT/wrk_<label>.txt.
# Env: SECS (600), CONNS (20), DELAY_MS (10), PORT (18098), WRK, PG* (libpq).
set -u
L=${1:?label}; BIN=${2:-${REFAPP_BIN:-$HOME/refapp/refapp/refapp}}
SECS=${SECS:-600}; P=${PORT:-18098}; U=http://127.0.0.1:$P
WRK=${WRK:-$HOME/tools/wrk/wrk}
OUT=${OUT:-$HOME/ammmeasure/rss}; mkdir -p "$OUT"
export PGHOST=${PGHOST:-127.0.0.1} PGPORT=${PGPORT:-5432} PGDATABASE=${PGDATABASE:-refapp}
cd "$(dirname "$BIN")"
REFAPP_PORT=$P REFAPP_WORKERS=1 "$BIN" > "$OUT/srv_$L.log" 2>&1 &
SPID=$!
for i in $(seq 100); do curl -s -o /dev/null $U/healthz && break; sleep 0.1; done
curl -s -o /dev/null -H 'Content-Type: application/json' -d '{"name":"rss","password":"bench-password"}' $U/api/register
SID=$(curl -s -D - -o /dev/null -H 'Content-Type: application/json' -d '{"name":"rss","password":"bench-password"}' $U/api/login \
      | grep -i '^set-cookie:' | sed 's/^[^:]*: *//; s/;.*//' | tr -d '\r')
[ -n "$SID" ] || { echo "login failed"; kill $SPID; exit 1; }
cat > "$OUT/mixed.lua" <<LUA
math.randomseed(7)
local cookie = "$SID"
request = function()
  if math.random(1, 5) == 1 then
    return wrk.format("POST", "/api/notes", {["Content-Type"]="application/json", ["Cookie"]=cookie}, '{"body":"written by the rss run"}')
  end
  return wrk.format("GET", "/bench/note/" .. math.random(1, 10000))
end
delay = function() return ${DELAY_MS:-10} end
LUA
rss() { awk '/VmRSS/{print $2}' /proc/$SPID/status; }
echo "t_s rss_kb" > "$OUT/rss_$L.txt"
echo "0 $(rss)" >> "$OUT/rss_$L.txt"
"$WRK" -t2 -c${CONNS:-20} -d${SECS}s --latency -s "$OUT/mixed.lua" $U > "$OUT/wrk_$L.txt" &
WPID=$!
for t in $(seq 10 10 $SECS); do sleep 10; echo "$t $(rss)" >> "$OUT/rss_$L.txt"; done
wait $WPID
sleep 30; echo "idle+30 $(rss)" >> "$OUT/rss_$L.txt"
kill -INT $SPID; sleep 1; kill -KILL $SPID 2>/dev/null
grep -E "Requests/sec|requests in|99%|Non-2xx|Socket" "$OUT/wrk_$L.txt"
awk 'NR>1' "$OUT/rss_$L.txt" | awk 'NR==1||NR%6==1||/idle/'
