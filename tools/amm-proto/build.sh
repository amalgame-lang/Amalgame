#!/bin/bash
# AMM phase 2 prototype: build the reference server in AMM mode.
#
# usage: build.sh <variant> [extra gcc flags...]
#   variant names the output: $W/<variant>/app/refapp
#   e.g.  build.sh amm                          normal regions
#         build.sh ammd -DAMC_REGION_DEBUG -DAMM_PROTO_COUNT   0xDD poisoning + counters
#         build.sh ammq -DAMM_PROTO_QUARANTINE -g -fno-omit-frame-pointer   escape finder
#
# How: a `gcc` wrapper first on PATH adds `-include amm_proto.h` (and the
# extra flags) to every compilation amc runs: the generated C, the package
# facades and amc's stdlib archive (rebuilt in a private copy of the amc
# tree). Packages come from a private package cache (AMALGAME_PACKAGES_DIR)
# so no precompiled object is shared with a GC build. The net-http and
# postgresql runtime headers are replaced by their feature/amm-proto
# branches (request hooks, persist around pool connections).
#
# env: W (work dir, default ~/ammphase2), AMC_SRC (amc tree to copy,
#      default ~/ammmeasure2/amalgame), GC_PKGS (an already fetched package
#      cache for the same lock file, default $W/gc/pkgs), APP_SRC (refapp
#      app dir with amalgame.toml/.lock/src, default $W/gc/app),
#      NETHTTP_H / PG_H (patched headers), AMM_TREE (amc tree holding
#      tools/amm-proto and runtime/amc_region.h).
set -e
V=$1; shift
EXTRA="$*"
HERE=${AMM_TREE:-$(cd "$(dirname "$0")/../.." && pwd)}/tools/amm-proto   # amc tree holding this prototype
W=${W:-$HOME/ammphase2}
AMC_SRC=${AMC_SRC:-$HOME/ammmeasure2/amalgame}
GC_PKGS=${GC_PKGS:-$W/gc/pkgs}
APP_SRC=${APP_SRC:-$W/gc/app}
: ${NETHTTP_H:?set NETHTTP_H to runtime/Amalgame_Net_Http.h of amalgame-net-http feature/amm-proto}
: ${PG_H:?set PG_H to runtime/Amalgame_Database_PostgreSQL.h of amalgame-database-postgresql feature/amm-proto}
D=$W/$V; rm -rf $D; mkdir -p $D/bin $D/app
tr -d '\r' < $HERE/amm_proto.h > $D/amm_proto_flat.h.tmp
# amm_proto.h includes ../../runtime/amc_region.h: keep that layout.
mkdir -p $D/proto/tools/amm-proto $D/proto/runtime
mv $D/amm_proto_flat.h.tmp $D/proto/tools/amm-proto/amm_proto.h
tr -d '\r' < $HERE/../../runtime/amc_region.h > $D/proto/runtime/amc_region.h
PROTO=$D/proto/tools/amm-proto/amm_proto.h
REAL_GCC=$(command -v gcc)
cat > $D/bin/gcc <<WRAP
#!/bin/bash
echo "\$*" >> $D/gcc.log
exec $REAL_GCC -include $PROTO $EXTRA "\$@"
WRAP
chmod +x $D/bin/gcc
export PATH=$D/bin:$PATH
# private amc tree with the stdlib archive rebuilt through the wrapper
mkdir -p $D/amc
(cd $AMC_SRC && tar --exclude=./tmp --exclude=./experiments --exclude=./tests/samples -cf - .) | tar -xf - -C $D/amc
# Escape found by the quarantine build: the runtime's table of the 256
# one-character strings is filled on first use, i.e. inside the first
# request's region. Its strings must come from the GC (persist).
sed -i 's/char\* s = (char\*) GC_MALLOC_ATOMIC(2);/char* s = (char*) AMM_GC_ONLY_MALLOC_ATOMIC(2);  \/* AMM proto: persist *\//' $D/amc/runtime/_runtime.h
grep -q AMM_GC_ONLY_MALLOC_ATOMIC $D/amc/runtime/_runtime.h || { echo "runtime patch failed"; exit 1; }
(cd $D/amc && ./tools/build-stdlib.sh > $D/stdlib.log 2>&1) || { tail -20 $D/stdlib.log; exit 1; }
# private package cache, patched headers, no prebuilt objects
cp -r $GC_PKGS $D/pkgs
find $D/pkgs -maxdepth 5 -name build -type d -prune -exec rm -rf {} +
NH=$(ls -d $D/pkgs/github.com/amalgame-lang/amalgame-net-http/v*/)
PG=$(ls -d $D/pkgs/github.com/amalgame-lang/amalgame-database-postgresql/v*/)
tr -d '\r' < $NETHTTP_H > $NH/runtime/Amalgame_Net_Http.h
tr -d '\r' < $PG_H > $PG/runtime/Amalgame_Database_PostgreSQL.h
echo "net-http hooks: $(grep -c AMM_REQUEST_BEGIN $NH/runtime/Amalgame_Net_Http.h || true)"
echo "postgresql persist: $(grep -c AMM_PERSIST_BEGIN $PG/runtime/Amalgame_Database_PostgreSQL.h || true)"
# Phase 7b (request-lifetime contract): MOSAIC_DIR replaces the Mosaic sources
# (amalgame-web feature/amm-proto: the request region is suspended around
# the code that may keep a value beyond the request).
if [ -n "${MOSAIC_DIR:-}" ]; then
    WEB=$(ls -d $D/pkgs/github.com/amalgame-lang/amalgame-web/v*/)
    for f in $MOSAIC_DIR/*.am $MOSAIC_DIR/runtime/*.h; do
        tr -d '\r' < $f > $WEB/${f#$MOSAIC_DIR/}
    done
    echo "mosaic suspend points: $(grep -c AMM_FW_SUSPEND $WEB/web_app.am || true)"
fi
cp -r $APP_SRC/{amalgame.toml,amalgame.lock,src} $D/app/
cd $D/app
export AMALGAME_PACKAGES_DIR=$D/pkgs
export LIBRARY_PATH=~/local/usr/lib/x86_64-linux-gnu LD_LIBRARY_PATH=~/local/usr/lib/x86_64-linux-gnu
$D/amc/amc build src/main.am -o ./refapp > build.log 2>&1 || { tail -40 build.log; exit 1; }
# Phase 7b: APP_PATCH edits the generated C by hand (what the compiler would
# generate under the contract), then the last compile + link is replayed.
if [ -n "${APP_PATCH:-}" ]; then
    bash $APP_PATCH refapp.c
    LAST=$(tail -1 $D/gcc.log)
    $D/bin/gcc $LAST > relink.log 2>&1 || { tail -20 relink.log; exit 1; }
fi
grep -iE "error|warning: (incompat|implicit|redefined)" build.log | head -20 || true
ls -la refapp
echo "gcc calls: $(wc -l < $D/gcc.log)"
