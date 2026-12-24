#!/bin/bash
# AMM phase 5: build the reference server with an amc of the feature/amm
# branch, as is (gc) and with `@amm` on its main.am (amm, request-region
# units), plus `ammd` (= amm with -DAMC_REGION_DEBUG everywhere, through a
# gcc wrapper and its own package cache). Unlike build.sh (phase 2) nothing
# is force-included: the generated C allocates in the request region only
# what the escape check proved safe (docs/memory-management/amm-phase5.md).
#
# usage: build5.sh            outputs $W/{gc,amm,ammd}/app/refapp
# env:   W (default ~/ammphase5-bench), AMC (amc of the branch, default
#        ~/ammphase5/amc), APP_SRC (refapp app dir with amalgame.toml/.lock/
#        src, default ~/ammphase2/gc/app), GC_PKGS (fetched package cache for
#        that lock file, default ~/ammphase2/gc/pkgs), NETHTTP_H (net-http
#        runtime header of the feature/amm-proto branch: request region
#        provider).
# Benchmark and checks: bench.sh, check.sh, battery.sh of this directory
# with W set to the same work dir (variants gc, amm, ammd).
set -e
W=${W:-$HOME/ammphase5-bench}
AMC=${AMC:-$HOME/ammphase5/amc}
APP_SRC=${APP_SRC:-$HOME/ammphase2/gc/app}
GC_PKGS=${GC_PKGS:-$HOME/ammphase2/gc/pkgs}
: ${NETHTTP_H:?set NETHTTP_H to runtime/Amalgame_Net_Http.h of amalgame-net-http feature/amm-proto}
export LIBRARY_PATH=${LIBRARY_PATH:-$HOME/local/usr/lib/x86_64-linux-gnu}
export LD_LIBRARY_PATH=${LD_LIBRARY_PATH:-$HOME/local/usr/lib/x86_64-linux-gnu}
rm -rf $W; mkdir -p $W
fresh_pkgs() {   # $1 = destination: package cache without prebuilt objects, patched net-http
    cp -r $GC_PKGS $1
    find $1 -maxdepth 6 -name build -type d -prune -exec rm -rf {} +
    local nh=$(ls -d $1/github.com/amalgame-lang/amalgame-net-http/v*/)
    tr -d '\r' < $NETHTTP_H > $nh/runtime/Amalgame_Net_Http.h
    grep -q amalgame_h1_amm_provider $nh/runtime/Amalgame_Net_Http.h || { echo "net-http header without provider"; exit 1; }
}
fresh_pkgs $W/pkgs
for v in gc amm ammd; do
    mkdir -p $W/$v/app
    cp -r $APP_SRC/{amalgame.toml,amalgame.lock,src} $W/$v/app/
    [ $v != gc ] && sed -i '1i @amm' $W/$v/app/src/main.am
    if [ $v = ammd ]; then
        fresh_pkgs $W/ammd/pkgs
        mkdir -p $W/ammd/bin
        printf '#!/bin/bash\nexec %s -DAMC_REGION_DEBUG "$@"\n' "$(command -v gcc)" > $W/ammd/bin/gcc
        chmod +x $W/ammd/bin/gcc
        (cd $W/$v/app && PATH=$W/ammd/bin:$PATH AMALGAME_PACKAGES_DIR=$W/ammd/pkgs $AMC build src/main.am -o ./refapp > build.log 2>&1) \
            || { tail -30 $W/$v/app/build.log; exit 1; }
    else
        (cd $W/$v/app && AMALGAME_PACKAGES_DIR=$W/pkgs $AMC build src/main.am -o ./refapp > build.log 2>&1) \
            || { tail -30 $W/$v/app/build.log; exit 1; }
    fi
    echo "$v: $W/$v/app/refapp, units allocating in the request region: $(grep -c 'amc_region_request()' $W/$v/app/refapp.c || true)"
done
