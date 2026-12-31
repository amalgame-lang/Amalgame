#!/bin/bash
# usage: battery.sh <variant dir> <db> <AMM_REGIONS 0|1>
# Functional sequence against $W/<variant>/app/refapp (all routes, errors,
# keep-alive, pipelining). Output without Date headers and with masked
# timestamps in $W/battery/<variant>_<db>.txt, for a diff against the GC
# build run on a copy of the same database. PGUSER / PGPASSWORD from the env.
export PGHOST=${PGHOST:-127.0.0.1} PGPORT=${PGPORT:-5432} PGDATABASE=$2
export LD_LIBRARY_PATH=~/local/usr/lib/x86_64-linux-gnu
V=$1; P=${PORT:-$((18120 + RANDOM % 50))}; U=http://127.0.0.1:$P
OUT=${W:-$HOME/ammphase2}/battery; mkdir -p $OUT; O=$OUT/${V}_$2.txt; : > $O
cd ${W:-$HOME/ammphase2}/$V/app
env AMM_REGIONS=${3:-1} REFAPP_PORT=$P REFAPP_WORKERS=1 ./refapp > srv.log 2>&1 &
SPID=$!
for i in $(seq 100); do curl -s -o /dev/null $U/healthz && break; sleep 0.1; done
c() { curl -s -i "$@" | tr -d '\r' | grep -v '^Date:' >> $O; echo "--" >> $O; }
J='Content-Type: application/json'
c $U/healthz
c $U/readyz
# keep-alive: 60 reads on one connection
curl -s -i $(for i in $(seq 1 60); do echo $U/bench/note/$((i*137 % 10000 + 1)); done) | tr -d '\r' | grep -v '^Date:' >> $O
c $U/bench/note/999999
c $U/nope
c -X POST -H "$J" -d '{"name":"amm2user","password":"pw-amm2user"}' $U/api/register
c -X POST -H "$J" -d '{"name":"amm2user","password":"pw-amm2user"}' $U/api/register
c -X POST -H "$J" -d '{"name":"x","password":"short"}' $U/api/register
c -X POST -H "$J" -d '{"name":"amm2user","password":"wrong-password"}' $U/api/login
SID=$(curl -s -D - -o /dev/null -H "$J" -d '{"name":"amm2user","password":"pw-amm2user"}' $U/api/login | grep -i '^set-cookie:' | sed 's/^[^:]*: *//; s/;.*//' | tr -d '\r')
echo "cookie: $SID" >> $O
c $U/api/notes
for i in 1 2 3 4 5; do c -X POST -H "$J" -H "Cookie: $SID" -d "{\"body\":\"amm note $i \\\"quoted\\\" \\u00e9\"}" $U/api/notes; done
c -X POST -H "$J" -H "Cookie: $SID" -d '{"nobody":1}' $U/api/notes
c -X POST -H "$J" -H "Cookie: $SID" -d 'not json' $U/api/notes
c -H "Cookie: $SID" $U/api/notes
N=$(psql -tAc "select min(id) from notes where user_id=(select id from users where name='amm2user')")
c -H "Cookie: $SID" $U/api/notes/$N
c -X PUT -H "$J" -H "Cookie: $SID" -d '{"body":"updated"}' $U/api/notes/$N
c -H "Cookie: $SID" $U/api/notes/$N
c -X DELETE -H "Cookie: $SID" $U/api/notes/$N
c -H "Cookie: $SID" $U/api/notes/$N
c -X POST -H "Cookie: $SID" $U/api/logout
c $U/metrics
# pipelining: 3 requests in one segment, twice on one connection
exec 3<>/dev/tcp/127.0.0.1/$P; printf 'GET /bench/note/7 HTTP/1.1\r\nHost: x\r\n\r\nGET /bench/note/8 HTTP/1.1\r\nHost: x\r\n\r\nPOST /api/login HTTP/1.1\r\nHost: x\r\nContent-Type: application/json\r\nContent-Length: 44\r\n\r\n{"name":"amm2user","password":"pw-amm2user"}GET /bench/note/9 HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n' >&3; timeout 5 cat <&3 | tr -d '\r' | grep -v '^Date:' >> $O; exec 3<&-
echo "-- end" >> $O
sleep 0.3
kill -INT $SPID; sleep 0.5; kill -KILL $SPID 2>/dev/null
grep -v NOTICE srv.log | head -30
# mask the timestamps of new notes
sed -i -E 's/"created_at":"[^"]*"/"created_at":"T"/g' $O
echo "$O: $(wc -l < $O) lines, statuses: $(grep -c '^HTTP/1.1' $O)"
