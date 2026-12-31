#!/bin/bash
# AMM phase 9: alternated bench.sh series over several builds.
# usage: series9.sh <out dir> <rounds> "<variants>" ["<routes>"] ["<conns>"]
# The variant order rotates by one position every round, so over
# len(variants) rounds each build runs once in every position: on the
# measuring laptop the first run after a light period is faster (clock
# boost), and a fixed order favours the first build. Results: one RESULT
# line per run in <out dir>/results.txt (median9.sh summarizes).
# env: W (build dir of build9.sh), PGDATABASE, PORT (default 19140), PGUSER / PGPASSWORD.
HERE=$(cd "$(dirname "$0")" && pwd)
O=$1; N=$2; VS=($3); RS=${4:-read write}; CS=${5:-128 1}
W=${W:-$HOME/ammphase9-bench}; mkdir -p $O; R=$O/results.txt
NV=${#VS[@]}
for i in $(seq $N); do for c in $CS; do for r in $RS; do for j in $(seq 0 $((NV - 1))); do
  v=${VS[$(( (j + i - 1) % NV ))]}
  reg=1; [ $v = gc ] || [ $v = amm ] && reg=0
  LA=$(cut -d" " -f1 /proc/loadavg)
  line=$(CONNS=$c PORT=${PORT:-19140} OUT=$O DURATION=${DURATION:-15} bash $HERE/bench.sh ${v}_${r}_c${c}_$i $W/$v/app/refapp $r $reg | grep RESULT)
  echo "$line conns=$c load=$LA pos=$j" | tee -a $R
done; done; done; done
