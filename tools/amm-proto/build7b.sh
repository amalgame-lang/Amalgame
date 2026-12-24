#!/bin/bash
# AMM phase 7b (amm-phase7b.md): the reference server built three ways
#   gc     the app as is, amc of the branch (AMC)
#   amm    `@amm` on main.am, amc of the branch (phase 5 + 7a)
#   ammc   `@amm` + the request-lifetime contract prototype: build.sh (gcc
#          wrapper, amm_proto.h force-included) with the Mosaic sources of
#          amalgame-web feature/amm-proto (MOSAIC_DIR), the net-http header
#          of feature/amm-proto (NETHTTP_H: the loop's region is the region
#          of @amm code) and the generated C edited by contract_app_patch.sh
#   ammcd  ammc with -DAMC_REGION_DEBUG -DAMM_PROTO_COUNT (0xDD, counters)
# ammc / ammcd need AMM_REGIONS=1 at run time (bench.sh / check.sh /
# battery.sh pass it with their AMM_REGIONS argument = 1).
# env: W (default ~/ammphase7b-bench), AMC_TREE (a built amc tree of the
#      branch, default ~/ammphase7b), APP_SRC_DIR (refapp app dir, default
#      ~/ammphase2/gc/app), GC_PKGS (package cache for its lock file,
#      default ~/ammphase2/gc/pkgs), NETHTTP_H, PG_H, MOSAIC_DIR,
#      VARIANTS (default "gc amm ammc ammcd").
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
export W=${W:-$HOME/ammphase7b-bench}
AMC_TREE=${AMC_TREE:-$HOME/ammphase7b}
APP_SRC_DIR=${APP_SRC_DIR:-$HOME/ammphase2/gc/app}
export GC_PKGS=${GC_PKGS:-$HOME/ammphase2/gc/pkgs}
: ${NETHTTP_H:?set NETHTTP_H to runtime/Amalgame_Net_Http.h of amalgame-net-http feature/amm-proto}
: ${PG_H:?set PG_H to runtime/Amalgame_Database_PostgreSQL.h of amalgame-database-postgresql feature/amm-proto}
: ${MOSAIC_DIR:?set MOSAIC_DIR to an amalgame-web checkout of feature/amm-proto}
export NETHTTP_H PG_H MOSAIC_DIR
export LIBRARY_PATH=${LIBRARY_PATH:-$HOME/local/usr/lib/x86_64-linux-gnu}
export LD_LIBRARY_PATH=${LD_LIBRARY_PATH:-$HOME/local/usr/lib/x86_64-linux-gnu}
mkdir -p $W
for v in ${VARIANTS:-gc amm ammc ammcd}; do
    case $v in
    gc|amm)
        P=$W/pkgs
        if [ ! -d $P ]; then
            cp -r $GC_PKGS $P
            find $P -maxdepth 6 -name build -type d -prune -exec rm -rf {} +
            NH=$(ls -d $P/github.com/amalgame-lang/amalgame-net-http/v*/)
            tr -d '\r' < $NETHTTP_H > $NH/runtime/Amalgame_Net_Http.h
        fi
        rm -rf $W/$v; mkdir -p $W/$v/app
        cp -r $APP_SRC_DIR/{amalgame.toml,amalgame.lock,src} $W/$v/app/
        [ $v = amm ] && sed -i '1i @amm' $W/$v/app/src/main.am
        (cd $W/$v/app && AMALGAME_PACKAGES_DIR=$P $AMC_TREE/amc build src/main.am -o ./refapp > build.log 2>&1) \
            || { tail -30 $W/$v/app/build.log; exit 1; }
        ;;
    ammc|ammcd)
        rm -rf $W/appamm; mkdir -p $W/appamm
        cp -r $APP_SRC_DIR/{amalgame.toml,amalgame.lock,src} $W/appamm/
        sed -i '1i @amm' $W/appamm/src/main.am
        F=""; [ $v = ammcd ] && F="-DAMC_REGION_DEBUG -DAMM_PROTO_COUNT"
        tr -d '\r' < $HERE/contract_app_patch.sh > $W/contract_app_patch.sh
        APP_SRC=$W/appamm AMC_SRC=$AMC_TREE AMM_TREE=$AMC_TREE APP_PATCH=$W/contract_app_patch.sh \
            bash $HERE/build.sh $v $F
        ;;
    esac
    echo "$v: $W/$v/app/refapp"
done
