#!/usr/bin/env bash
# build_amc.sh — Fast rebuild of amc compiler (~10s total)
# Usage: ./build_amc.sh
set -e
cd "$(dirname "$0")"

# diagnostics.am defines SourceMap/SourceSnippet, used by resolver+typechecker.
# Order matters: dependents come AFTER diagnostics in the source list.
#
# main.am is intentionally excluded: it defines its own Program.Main (the
# amc CLI entry point), which would clash with gen_test.am's Program.Main
# when bundled into the gen_test binary. main.am is only needed for the
# final amc binary (Step 3), and gen_test.am injects it into amc_lib.c
# via gen6 anyway.
AMC_SOURCES="src/lexer/token.am \
             src/lexer/lexer.am \
             src/parser/ast.am \
             src/parser/parser.am \
             src/stdlib/toml.am \
             src/package_registry.am \
             src/generator/c_gen.am \
             src/formatter/formatter.am \
             src/diagnostics.am \
             src/resolver/symbol.am \
             src/resolver/resolver.am \
             src/typechecker.am \
             src/linter.am \
             src/stdlib/json.am \
             src/stdlib/msgpack.am \
             src/stdlib/amc_buildinfo.am \
             src/lsp.am \
             src/dap/mi_parser.am \
             src/dap.am \
             src/migrate.am \
             src/generate.am \
             src/explain.am \
             src/new_cmd.am \
             src/mcu_cmd.am \
             src/doc_cmd.am \
             src/argparser.am \
             src/add_cmd.am"

# Self-host: 2-rung fallback chain.
#   ./amc                ← current self-hosted (may be broken mid-development)
#   ./snapshot/amc       ← last known-good Amalgame (tools/save-snapshot.sh)
#
# If neither exists, build snapshot/amc from the tracked snapshot/amc_lib.c:
#   gcc -O2 -Iruntime snapshot/amc_lib.c -lgc -lm -lz -o snapshot/amc
# Pre-flight: warn early if libgc-dev headers are missing. It's the
# only runtime dep amc still links against (libcurl was dropped in
# v0.8.31 when HTTP moved to the amalgame-net-http external package).
# Without <gc.h> the snapshot-bootstrap recovery step below fails
# with "fatal error: gc.h", which is the single most common bootstrap
# failure on a fresh machine.
# C compiler: gcc when present, else the system `cc` (FreeBSD ships
# only clang as cc, #755).
if command -v gcc >/dev/null 2>&1; then AMC_CC=gcc; else AMC_CC=cc; fi
export AMC_CC
if ! echo '#include <gc.h>' | "$AMC_CC" -E -x c - >/dev/null 2>&1; then
    echo "WARNING: <gc.h> not found — libgc-dev / bdw-gc may be missing." >&2
    echo "         Debian/Ubuntu: apt install libgc-dev" >&2
    echo "         macOS:         brew install bdw-gc" >&2
    echo "         MSYS2 UCRT64:  pacman -S mingw-w64-ucrt-x86_64-gc" >&2
fi

# ── Step 0: Substitute build provenance into amc_buildinfo.am.
#    The template lives at src/stdlib/amc_buildinfo.am.in with
#    `__GIT_REV__` / `__BUILD_DATE__` placeholders; sed replaces
#    them with the real values (or empty strings when unavailable)
#    and emits the generated .am next to the template. Both values
#    flow as literal AM strings — no `-D` preprocessor mechanism,
#    no `@c { }`, pure Amalgame for `amc --version`.
echo "=== Step 0: Stamp build provenance into amc_buildinfo.am ==="
BI_GIT_REV=$(git rev-parse --short=8 HEAD 2>/dev/null || echo "")
BI_BUILD_DATE=$(date -u +%Y-%m-%dT%H:%M:%SZ 2>/dev/null || echo "")
sed -e "s|__GIT_REV__|$BI_GIT_REV|g" \
    -e "s|__BUILD_DATE__|$BI_BUILD_DATE|g" \
    src/stdlib/amc_buildinfo.am.in > src/stdlib/amc_buildinfo.am
echo "  rev:  $BI_GIT_REV"
echo "  date: $BI_BUILD_DATE"

if [ -x ./amc ]; then
    AMC=./amc
    echo "=== Step 1: Build gen_test (self-hosted via ./amc) ==="
elif [ -x ./snapshot/amc ]; then
    AMC=./snapshot/amc
    echo "=== Step 1: Build gen_test (recovery via ./snapshot/amc) ==="
else
    echo "ERROR: no amc binary found (./amc nor ./snapshot/amc)." >&2
    echo "" >&2
    echo "Bootstrap from the tracked C snapshot. Requires:" >&2
    echo "  • libgc-dev   (Debian/Ubuntu: apt install libgc-dev)" >&2
    echo "                (Fedora:        dnf install gc-devel)" >&2
    echo "                (macOS Homebrew: brew install bdw-gc)" >&2
    echo "                (MSYS2 UCRT64:  pacman -S mingw-w64-ucrt-x86_64-gc)" >&2
    echo "" >&2
    echo "Then:" >&2
    echo "  gcc -O2 -Iruntime \\" >&2
    echo "      -Wno-unused-variable -Wno-unused-parameter -Wno-unused-but-set-variable \\" >&2
    echo "      snapshot/amc_lib.c \\" >&2
    echo "      -lgc -lm -lz -o snapshot/amc" >&2
    echo "" >&2
    echo "If gcc reports 'fatal error: gc.h: No such file or directory'," >&2
    echo "libgc-dev isn't installed. If it reports 'cannot find -lgc' at link" >&2
    echo "time, the shared library is missing — same package installs both." >&2
    exit 1
fi
# amc exits non-zero on resolver warnings (e.g. when a new builtin was just
# added but the running amc was compiled before it was registered). Accept
# that as long as the .c file was produced, then proceed to GCC which is
# the real correctness gate.
# The gen_test.c of an earlier build is removed first: when amc rejected
# its own sources, the check below found that stale file and the build
# went on with the previous stage's C.
rm -f gen_test.c
$AMC $AMC_SOURCES \
     src/generator/gen_test.am \
     -o gen_test || true
if [ ! -f gen_test.c ]; then
    echo "Step 1 failed: gen_test.c was not produced" >&2
    exit 1
fi
# Windows (MSYS2 UCRT64): amc's socket code needs Winsock (-lws2_32)
# and its random bytes BCryptGenRandom (-lbcrypt), as in release.yml.
# Used by both the gen_test and the amc link. Empty elsewhere.
EXTRA_LIBS=""
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*) EXTRA_LIBS="-lws2_32 -lbcrypt" ;;
esac
# v0.8.51: the running amc (`./amc` or `./snapshot/amc`) may still be
# a pre-filter binary that auto-emits #include lines for every cached
# package. To keep `./build_amc.sh` working with both fresh and stale
# snapshots, we still walk the cache for -I flags here. Once the
# snapshot is refreshed to a v0.8.51+ amc whose own source emits no
# pkg includes, this walk becomes a no-op and can be dropped.
PKG_INCLUDES=""
if [ -d "$HOME/.amalgame/packages/github.com/amalgame-lang" ]; then
    for pkg_parent in "$HOME/.amalgame/packages/github.com/amalgame-lang"/*/; do
        latest=$(ls -1 "$pkg_parent" 2>/dev/null | sort -V | tail -1)
        runtime_dir="${pkg_parent}${latest}/runtime"
        if [ -n "$latest" ] && [ -d "$runtime_dir" ]; then
            PKG_INCLUDES="$PKG_INCLUDES -I${runtime_dir}"
        fi
    done
fi
"$AMC_CC" -O2 -Iruntime $PKG_INCLUDES -Wno-unused-variable -Wno-unused-parameter -Wno-unused-but-set-variable gen_test.c -lgc -lm -lz $EXTRA_LIBS -o gen_test

echo "=== Step 2: Generate all bundles + amc_lib.c ==="
time ./gen_test

echo "=== Step 3: Compile amc ==="
# main.am now emits its own int main() — no more amc_main.c wrapper needed.
#
# `-Wno-unused-*` keeps the build silent: v0.6.4 dropped the
# per-variable `__attribute__((unused))` markers + the
# `(void)param;` / `(void)self;` boilerplate the cgen used to emit
# (shrunk amc_lib.c by ~25%). `amc --lint` is the canonical
# "is this variable actually used" check now.
#
# Build provenance (git rev + build date) is no longer threaded
# through `-DAMC_*` macros — Step 0 above stamped the values
# directly into `src/stdlib/amc_buildinfo.am` as AM literal
# strings, which are already baked into the amc_lib.c we're
# about to link.
"$AMC_CC" -Iruntime $PKG_INCLUDES \
    -Wno-unused-variable -Wno-unused-parameter -Wno-unused-but-set-variable \
    src/amc_lib.c \
    -lgc -lm -lz $EXTRA_LIBS -o amc
echo "✅ amc built $(date)"

# ── Step 4: Pre-compile the user-facing stdlib into lib/libamalgame.a
#    (project F, v0.7.5+). User programs that import these modules can
#    then pass `--external src/stdlib/<mod>.am` instead of bundling
#    the .am source — the lib supplies the symbols at link time. ──
echo "=== Step 4: Build lib/libamalgame.a ==="
./tools/build-stdlib.sh

# ── Step 5: Refresh personal prefix (~/.local by default) ───────
#    Makes the freshly-built amc immediately available from anywhere
#    on the contributor's machine — sibling repos, examples, LSP
#    integration, CI dev loops. The layout mirrors install/install.sh
#    (bin/, share/amalgame/{runtime,lib,stdlib}) so the same prefix
#    works whether you got amc via the release installer or built it
#    here.
#
#    Opt out:        AMC_SKIP_LOCAL_INSTALL=1 ./build_amc.sh
#    Other prefix:   AMC_LOCAL_PREFIX=/some/where ./build_amc.sh
#
#    This is NOT the user-facing installer (no checksum dance, no
#    download); it's the dev's own convenience copy. See
#    install/install.sh for the polished release flow.
echo "=== Step 5: Install to personal prefix ==="
./tools/install-local.sh
