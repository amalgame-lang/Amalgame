#!/bin/bash
# AMM phase 9 (amm-phase9.md): the reference server built as in phase 7b
# (build7b.sh: gc, amm, ammc, ammcd) plus
#   ammcj    ammc + json parse path in the request region (phase9_app_patch.sh j)
#   ammcjp   ammcj + PostgreSQL query results and argument lists in the region (jp)
#   ammcjpd  ammcjp with -DAMC_REGION_DEBUG -DAMM_PROTO_COUNT (0xDD, counters)
#   ammcjp4  ammcjp with 4 KiB region blocks (2 KiB large threshold) and a pool
#            window of 8192 releases (step 4: RSS under high concurrency)
# Same environment as build7b.sh; VARIANTS picks the builds (default all).
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
export W=${W:-$HOME/ammphase9-bench}
AMC_TREE=${AMC_TREE:-$HOME/ammphase9}
APP_SRC_DIR=${APP_SRC_DIR:-$HOME/ammphase2/gc/app}
: ${NETHTTP_H:?} ${PG_H:?} ${MOSAIC_DIR:?}
export GC_PKGS NETHTTP_H PG_H MOSAIC_DIR
VS=${VARIANTS:-gc amm ammc ammcd ammcj ammcjp ammcjpd ammcjp4}
B7=""; for v in $VS; do case $v in gc|amm|ammc|ammcd) B7="$B7 $v";; esac; done
[ -n "$B7" ] && VARIANTS="$B7" bash $HERE/build7b.sh
for v in $VS; do
    case $v in ammcj|ammcjp|ammcjpd|ammcjp4) ;; *) continue;; esac
    LV=jp; [ $v = ammcj ] && LV=j
    F=""; [ $v = ammcjpd ] && F="-DAMC_REGION_DEBUG -DAMM_PROTO_COUNT"
    [ $v = ammcjp4 ] && F="-DAMC_REGION_BLOCK_SIZE=4096 -DAMC_REGION_LARGE_THRESHOLD=2048 -DAMC_REGION_TRIM_PERIOD=8192"
    rm -rf $W/appamm; mkdir -p $W/appamm
    cp -r $APP_SRC_DIR/{amalgame.toml,amalgame.lock,src} $W/appamm/
    sed -i '1i @amm' $W/appamm/src/main.am
    tr -d '\r' < $HERE/contract_app_patch.sh > $W/contract_app_patch.sh
    tr -d '\r' < $HERE/phase9_app_patch.sh > $W/phase9_app_patch.sh
    printf '#!/bin/bash\nset -e\nbash %s "$1"\nbash %s "$1" %s\n' $W/contract_app_patch.sh $W/phase9_app_patch.sh $LV > $W/patch_$v.sh
    APP_SRC=$W/appamm AMC_SRC=$AMC_TREE AMM_TREE=$AMC_TREE APP_PATCH=$W/patch_$v.sh \
        bash $HERE/build.sh $v $F
    echo "$v: $W/$v/app/refapp"
done
