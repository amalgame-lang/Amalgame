#!/bin/bash
# AMM phase 7a: the reference server built three ways, as build5.sh:
#   gc    the app as is, amc of the branch (AMC)
#   amm5  `@amm` on main.am, amc of phase 5 (AMC5, f6c11fa): request units
#   amm7  `@amm` on main.am, amc of the branch: request units + region
#         variants of the app's methods (amm-phase7a-validation.md)
# Each amc gets its own package cache (net-http header with the request
# region provider of feature/amm-proto). Prints, per build, the units that
# read the request region and the calls of region variants.
# env: W (default ~/ammphase7-bench), AMC, AMC5, APP_SRC, GC_PKGS, NETHTTP_H
#      (see build5.sh). bench.sh / check.sh / battery.sh with W set.
set -e
W=${W:-$HOME/ammphase7-bench}
AMC=${AMC:-$HOME/ammphase7/amc}
AMC5=${AMC5:-$HOME/ammphase5/amc}
APP_SRC=${APP_SRC:-$HOME/ammphase2/gc/app}
GC_PKGS=${GC_PKGS:-$HOME/ammphase2/gc/pkgs}
: ${NETHTTP_H:?set NETHTTP_H to runtime/Amalgame_Net_Http.h of amalgame-net-http feature/amm-proto}
export LIBRARY_PATH=${LIBRARY_PATH:-$HOME/local/usr/lib/x86_64-linux-gnu}
export LD_LIBRARY_PATH=${LD_LIBRARY_PATH:-$HOME/local/usr/lib/x86_64-linux-gnu}
rm -rf $W; mkdir -p $W
fresh_pkgs() {
    cp -r $GC_PKGS $1
    find $1 -maxdepth 6 -name build -type d -prune -exec rm -rf {} +
    local nh=$(ls -d $1/github.com/amalgame-lang/amalgame-net-http/v*/)
    tr -d '\r' < $NETHTTP_H > $nh/runtime/Amalgame_Net_Http.h
    grep -q amalgame_h1_amm_provider $nh/runtime/Amalgame_Net_Http.h || { echo "net-http header without provider"; exit 1; }
}
fresh_pkgs $W/pkgs; fresh_pkgs $W/pkgs5
for v in gc amm5 amm7; do
    mkdir -p $W/$v/app
    cp -r $APP_SRC/{amalgame.toml,amalgame.lock,src} $W/$v/app/
    [ $v != gc ] && sed -i '1i @amm' $W/$v/app/src/main.am
    A=$AMC; P=$W/pkgs
    [ $v = amm5 ] && { A=$AMC5; P=$W/pkgs5; }
    (cd $W/$v/app && AMALGAME_PACKAGES_DIR=$P AMC_AMM_UNITS=1 $A build src/main.am -o ./refapp > build.log 2>&1) \
        || { tail -30 $W/$v/app/build.log; exit 1; }
    echo "$v: $W/$v/app/refapp, units reading the request region: $(grep -c 'amc_region_request()' $W/$v/app/refapp.c || true), region-variant calls: $(grep -c '__amm(_amm_q' $W/$v/app/refapp.c || true)"
done
