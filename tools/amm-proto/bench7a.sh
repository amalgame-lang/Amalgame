#!/bin/bash
# AMM phase 7a micro-benchmark: bench7a.am built gc / amm5 / amm7 (see the
# header of bench7a.am), runs alternated. Run from the root of an amc tree
# of the branch (./amc). env: AMC5 (phase 5 amc), N (requests, 300000),
# RUNS (5), O (work dir, ~/ammphase7-micro).
set -e
AMC5=${AMC5:-$HOME/ammphase5/amc}; N=${N:-300000}; RUNS=${RUNS:-5}
O=${O:-$HOME/ammphase7-micro}; rm -rf $O; mkdir -p $O
tr -d '\r' < tools/amm-proto/bench7a.am > $O/amm.am
sed '1s/^@amm$//' $O/amm.am > $O/gc.am
./amc $O/gc.am -o $O/gc --quiet
$AMC5 $O/amm.am -o $O/amm5 --quiet
./amc $O/amm.am -o $O/amm7 --quiet
for v in gc amm5 amm7; do
    INC=""; [ $v = gc ] && INC="-include runtime/_runtime.h -include runtime/amc_region.h"
    gcc -O2 -w -Iruntime $INC $O/$v.c -lgc -lm -lz -ldl -lpthread -o $O/$v.bin
done
for r in $(seq $RUNS); do
    for v in gc amm5 amm7; do echo "$v run$r $($O/$v.bin $N)"; done
done
