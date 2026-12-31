#!/bin/bash
# usage: check.sh <variant dir> <db> <AMM_REGIONS 0|1> <secs> <conns> <pipeline depth> [wrk threads]
# Mixed 80/20 load whose every response is validated (check.lua.in: a read
# must return note N for id N, a write {"id":n}); prints good/bad counts and
# whether the server is still alive. PGUSER / PGPASSWORD from the env.
export PGHOST=${PGHOST:-127.0.0.1} PGPORT=${PGPORT:-5432} PGDATABASE=$2
export LD_LIBRARY_PATH=${LD_LIBRARY_PATH:-$HOME/local/usr/lib/x86_64-linux-gnu}
S=$(cd "$(dirname "$0")" && pwd)
V=$1; P=${PORT:-$((18200 + RANDOM % 50))}; U=http://127.0.0.1:$P
O=${W:-$HOME/ammphase2}/load; mkdir -p $O; L=${V}_r$3_c$5_p$6
cd ${W:-$HOME/ammphase2}/$V/app
env AMM_REPORT=1 AMM_REGIONS=$3 REFAPP_PORT=$P REFAPP_WORKERS=1 ./refapp > srv.log 2>&1 &
SPID=$!
for i in $(seq 100); do curl -s -o /dev/null $U/healthz && break; sleep 0.1; done
curl -s -o /dev/null -H 'Content-Type: application/json' -d '{"name":"chk","password":"check-password"}' $U/api/register
SID=$(curl -s -D - -o /dev/null -H 'Content-Type: application/json' -d '{"name":"chk","password":"check-password"}' $U/api/login | grep -i '^set-cookie:' | sed 's/^[^:]*: *//; s/;.*//' | tr -d '\r')
[ -n "$SID" ] || { echo login failed; cat srv.log; kill $SPID; exit 1; }
sed "s/__SID__/$SID/; s/__PIPE__/$6/" $S/check.lua.in > $O/check_$L.lua
~/tools/wrk/wrk -t${7:-2} -c$5 -d$4s --latency -s $O/check_$L.lua $U > $O/wrk_$L.txt 2>&1
ALIVE=$(curl -s -o /dev/null -w '%{http_code}' $U/bench/note/5)
kill -INT $SPID; sleep 0.5; kill -KILL $SPID 2>/dev/null
echo "== $L alive=$ALIVE $(grep -E 'Requests/sec' $O/wrk_$L.txt) $(grep -E 'CHECK|BAD|Non-2xx|Socket errors' $O/wrk_$L.txt | tr '\n' ' ')"
grep -v NOTICE srv.log | grep -v "listening\|graceful" | head -20
