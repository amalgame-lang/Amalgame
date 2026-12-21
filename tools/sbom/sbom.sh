#!/usr/bin/env bash
# ─────────────────────────────────────────────────────
#  tools/sbom/sbom.sh — CycloneDX 1.5 SBOM for an amc release
# ─────────────────────────────────────────────────────
#
# Writes a CycloneDX 1.5 JSON document listing the C libraries that
# the amc release artifacts bundle or link against. It does not build
# anything and does not run the test suite: it reads the repository
# (version constant, release workflow pins) and, where it can, asks
# the local system for the version of a library (pkg-config, dpkg,
# brew, pacman).
#
# What ends up in the release archives (see .github/workflows/release.yml):
#
#   Linux / macOS tarballs
#     amc links libgc (Boehm GC, "bdwgc") + libc + libm. libgc is
#     SYSTEM-LINKED: install.sh / Homebrew install it from the OS
#     package manager, so its version is the one on the user's system.
#
#   Windows zip (amc.exe)
#     amc.exe + every MSYS2 UCRT64 DLL it transitively needs (libgc and
#     its deps) is BUNDLED next to amc.exe.
#
#   Windows installer (.msi)
#     Additionally BUNDLES a winlibs MinGW-w64 GCC toolchain, a static
#     bdwgc built from the upstream source tarball, and the MSYS2 UCRT64
#     OpenSSL + zlib DLLs / import libraries, so `amc build` links out of
#     the box.
#
# Libraries used only by optional packages (for example the vendored
# SQLite amalgamation of amalgame-database-sqlite, or the system libpq
# of the PostgreSQL package) are not part of an amc release. Pass
# `--scan <package-dir>` to add them for a given set of installed
# packages.
#
# Usage:
#   tools/sbom/sbom.sh [options]
#
# Options:
#   -o, --output FILE        Write the SBOM to FILE (default: stdout).
#   --version X.Y.Z          amc version (default: read from
#                            src/package_registry.am).
#   --bundled-list FILE      A `pacman -Q` style list ("name version" per
#                            line) of MSYS2 packages bundled in the Windows
#                            artifacts. Repeatable. Written by the release
#                            workflow; missing files are ignored.
#   --scan DIR               Look for package manifests (amalgame.toml) and
#                            a vendored sqlite3.h under DIR. Repeatable.
#   -h, --help               Show this help.
#
# Requirements: bash, sed, grep, date, od (all standard). No python.

set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
OUT=""
AMC_VERSION=""
BUNDLED_LISTS=()
SCAN_DIRS=()

while [ $# -gt 0 ]; do
    case "$1" in
        -o|--output)     OUT="$2"; shift 2 ;;
        --version)       AMC_VERSION="${2#v}"; shift 2 ;;
        --bundled-list)  BUNDLED_LISTS+=("$2"); shift 2 ;;
        --scan)          SCAN_DIRS+=("$2"); shift 2 ;;
        -h|--help)       sed -n '2,50p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *) echo "sbom.sh: unknown argument '$1' (try --help)" >&2; exit 2 ;;
    esac
done

# ── helpers ──────────────────────────────────────────

json_escape() {
    # Escape backslash, double quote and control characters for JSON.
    printf '%s' "$1" | sed -e 's/\\/\\\\/g' -e 's/"/\\"/g' -e 's/\t/\\t/g' | tr -d '\r\n'
}

uuid_v4() {
    if [ -r /proc/sys/kernel/random/uuid ]; then
        cat /proc/sys/kernel/random/uuid
        return
    fi
    local h
    h=$(od -An -N16 -tx1 /dev/urandom | tr -d ' \n')
    # Set version (4) and variant (10xx) bits.
    local v="4${h:13:3}"
    local var
    var=$(printf '%x' $(( (0x${h:16:1} & 0x3) | 0x8 )))
    printf '%s-%s-%s-%s%s-%s\n' "${h:0:8}" "${h:8:4}" "$v" "$var" "${h:17:3}" "${h:20:12}"
}

# Version of a system library on the machine running this script, or "".
# $1 = pkg-config name, $2 = Debian package, $3 = Homebrew formula,
# $4 = MSYS2 / Arch package.
detect_system_version() {
    local v=""
    if [ -n "$1" ] && command -v pkg-config >/dev/null 2>&1; then
        v=$(pkg-config --modversion "$1" 2>/dev/null || true)
    fi
    if [ -z "$v" ] && [ -n "$2" ] && command -v dpkg-query >/dev/null 2>&1; then
        v=$(dpkg-query -W -f='${Version}' "$2" 2>/dev/null || true)
    fi
    if [ -z "$v" ] && [ -n "$3" ] && command -v brew >/dev/null 2>&1; then
        v=$(brew list --versions "$3" 2>/dev/null | awk '{print $2}' || true)
    fi
    if [ -z "$v" ] && [ -n "$4" ] && command -v pacman >/dev/null 2>&1; then
        v=$(pacman -Q "$4" 2>/dev/null | awk '{print $2}' || true)
    fi
    printf '%s' "$v"
}

# Version of an MSYS2 package from the --bundled-list files, or "".
bundled_version() {
    local name="$1" f
    for f in "${BUNDLED_LISTS[@]+"${BUNDLED_LISTS[@]}"}"; do
        [ -f "$f" ] || continue
        awk -v n="$name" '$1 == n { print $2; exit }' "$f" | tr -d '\r'
    done | head -n1
}

COMPONENTS=()

# add_component <bom-ref> <name> <version> <spdx-license> <purl> <url> <linkage> <artifacts> <note>
#   linkage: bundled | system | vendored-in-package
add_component() {
    local ref="$1" name="$2" ver="$3" lic="$4" purl="$5" url="$6" link="$7" arts="$8" note="$9"
    local scope="required"
    if [ "$link" = "system" ] && [ -n "$ver" ]; then
        note="${note:+$note }The version shown is the one found on the machine that generated this SBOM."
    fi
    local j="{\"type\":\"library\",\"bom-ref\":\"$(json_escape "$ref")\",\"name\":\"$(json_escape "$name")\""
    if [ -n "$ver" ]; then j+=",\"version\":\"$(json_escape "$ver")\""; fi
    j+=",\"scope\":\"$scope\""
    if [ -n "$lic" ]; then
        if [[ "$lic" == *" "* ]]; then
            j+=",\"licenses\":[{\"expression\":\"$(json_escape "$lic")\"}]"
        else
            j+=",\"licenses\":[{\"license\":{\"id\":\"$(json_escape "$lic")\"}}]"
        fi
    fi
    if [ -n "$purl" ]; then j+=",\"purl\":\"$(json_escape "$purl")\""; fi
    if [ -n "$url" ]; then
        j+=",\"externalReferences\":[{\"type\":\"website\",\"url\":\"$(json_escape "$url")\"}]"
    fi
    j+=",\"properties\":[{\"name\":\"amalgame:linkage\",\"value\":\"$(json_escape "$link")\"}"
    j+=",{\"name\":\"amalgame:artifacts\",\"value\":\"$(json_escape "$arts")\"}"
    if [ -n "$note" ]; then
        j+=",{\"name\":\"amalgame:note\",\"value\":\"$(json_escape "$note")\"}"
    fi
    j+="]}"
    COMPONENTS+=("$j")
}

# ── amc version ──────────────────────────────────────

if [ -z "$AMC_VERSION" ]; then
    AMC_VERSION=$(grep -oE 'return "[0-9]+\.[0-9]+\.[0-9]+"' "$ROOT/src/package_registry.am" 2>/dev/null \
        | head -n1 | grep -oE '[0-9]+\.[0-9]+\.[0-9]+' || true)
fi
[ -n "$AMC_VERSION" ] || AMC_VERSION="0.0.0-unknown"

RELEASE_YML="$ROOT/.github/workflows/release.yml"

# ── bdwgc (Boehm GC) ─────────────────────────────────
GC_SYS=$(detect_system_version "bdw-gc" "libgc-dev" "bdw-gc" "mingw-w64-ucrt-x86_64-gc")
GC_NOTE="Linked with -lgc; the version is the one on the user's system."
add_component "bdwgc-system" "bdwgc" "$GC_SYS" "Boehm-GC" \
    "pkg:generic/bdwgc${GC_SYS:+@$GC_SYS}" "https://github.com/ivmai/bdwgc" \
    "system" "linux-x86_64,linux-arm64,macos-arm64 tarballs" "$GC_NOTE"

GC_ZIP=$(bundled_version "mingw-w64-ucrt-x86_64-gc")
add_component "bdwgc-msys2-dll" "bdwgc" "$GC_ZIP" "Boehm-GC" \
    "pkg:generic/mingw-w64-ucrt-x86_64-gc${GC_ZIP:+@$GC_ZIP}" "https://packages.msys2.org/base/mingw-w64-gc" \
    "bundled" "windows-x86_64 zip and installer (DLL next to amc.exe)" \
    "MSYS2 UCRT64 build, copied by the release workflow."

GC_SRC=$(grep -oE '\$gcVer = "[0-9.]+"' "$RELEASE_YML" 2>/dev/null | grep -oE '[0-9.]+' | head -n1 || true)
add_component "bdwgc-static" "bdwgc" "$GC_SRC" "Boehm-GC" \
    "pkg:github/ivmai/bdwgc${GC_SRC:+@v$GC_SRC}" "https://github.com/ivmai/bdwgc" \
    "bundled" "windows installer (static libgc.a in the bundled toolchain)" \
    "Built from the upstream source tarball; version pinned in release.yml."

# ── Windows installer toolchain: winlibs GCC ─────────

WL_URL=$(grep -oE 'https://github.com/brechtsanders/winlibs_mingw/releases/download/[^ '"'"'"]+' "$RELEASE_YML" 2>/dev/null | head -n1 || true)
WL_TAG=""; GCC_VER=""
if [ -n "$WL_URL" ]; then
    WL_TAG=$(printf '%s' "$WL_URL" | sed -E 's|.*/download/([^/]+)/.*|\1|')
    GCC_VER=$(printf '%s' "$WL_TAG" | grep -oE '^[0-9]+\.[0-9]+\.[0-9]+' || true)
fi
add_component "winlibs-gcc" "winlibs MinGW-w64 GCC" "$GCC_VER" \
    "GPL-3.0-or-later WITH GCC-exception-3.1" \
    "pkg:github/brechtsanders/winlibs_mingw${WL_TAG:+@$WL_TAG}" "https://winlibs.com/" \
    "bundled" "windows installer (share/amalgame/gcc)" \
    "${WL_TAG:+winlibs release $WL_TAG; }trimmed to the C compiler by the release workflow."

# ── OpenSSL + zlib ───────────────────────────────────

SSL_WIN=$(bundled_version "mingw-w64-ucrt-x86_64-openssl")
add_component "openssl-msys2" "OpenSSL" "$SSL_WIN" "Apache-2.0" \
    "pkg:generic/mingw-w64-ucrt-x86_64-openssl${SSL_WIN:+@$SSL_WIN}" "https://www.openssl.org/" \
    "bundled" "windows installer (headers, import libs and DLLs in the bundled toolchain)" \
    "MSYS2 UCRT64 build. Not linked by amc itself; used by the crypto, tls and net-http packages."

Z_WIN=$(bundled_version "mingw-w64-ucrt-x86_64-zlib")
add_component "zlib-msys2" "zlib" "$Z_WIN" "Zlib" \
    "pkg:generic/mingw-w64-ucrt-x86_64-zlib${Z_WIN:+@$Z_WIN}" "https://zlib.net/" \
    "bundled" "windows installer (headers, import lib and DLL in the bundled toolchain)" \
    "MSYS2 UCRT64 build. Not linked by amc itself; used by the compress package."

SSL_SYS=$(detect_system_version "openssl" "libssl-dev" "openssl@3" "")
add_component "openssl-system" "OpenSSL" "$SSL_SYS" "Apache-2.0" \
    "pkg:generic/openssl${SSL_SYS:+@$SSL_SYS}" "https://www.openssl.org/" \
    "system" "none (Linux/macOS: linked by packages that need it)" \
    "Not shipped. Packages that use it link the user's system copy."

Z_SYS=$(detect_system_version "zlib" "zlib1g-dev" "zlib" "")
add_component "zlib-system" "zlib" "$Z_SYS" "Zlib" \
    "pkg:generic/zlib${Z_SYS:+@$Z_SYS}" "https://zlib.net/" \
    "system" "none (Linux/macOS: linked by packages that need it)" \
    "Not shipped. Packages that use it link the user's system copy."

# ── Any other MSYS2 package from the bundled lists ───

KNOWN=" mingw-w64-ucrt-x86_64-gc mingw-w64-ucrt-x86_64-openssl mingw-w64-ucrt-x86_64-zlib "
for f in "${BUNDLED_LISTS[@]+"${BUNDLED_LISTS[@]}"}"; do
    [ -f "$f" ] || continue
    while read -r name ver _; do
        name=$(printf '%s' "$name" | tr -d '\r'); ver=$(printf '%s' "${ver:-}" | tr -d '\r')
        [ -n "$name" ] || continue
        case "$KNOWN" in *" $name "*) continue ;; esac
        KNOWN+="$name "
        add_component "msys2-$name" "$name" "$ver" "" \
            "pkg:generic/$name${ver:+@$ver}" "https://packages.msys2.org/" \
            "bundled" "windows-x86_64 zip and installer (DLL next to amc.exe)" \
            "MSYS2 UCRT64 runtime dependency of amc.exe."
    done < "$f"
done

# ── Optional: scan installed packages ────────────────

for d in "${SCAN_DIRS[@]+"${SCAN_DIRS[@]}"}"; do
    [ -d "$d" ] || { echo "sbom.sh: --scan: no such directory '$d'" >&2; continue; }
    # Vendored SQLite amalgamation.
    while IFS= read -r h; do
        v=$(grep -m1 -E '^#define SQLITE_VERSION[[:space:]]+"' "$h" | sed -E 's/.*"([^"]+)".*/\1/' || true)
        [ -n "$v" ] || continue
        add_component "sqlite-$v-$(printf '%s' "$h" | cksum | cut -d' ' -f1)" "SQLite" "$v" "blessing" \
            "pkg:generic/sqlite@$v" "https://sqlite.org/" \
            "vendored-in-package" "package at ${h%/*}" "SQLite amalgamation vendored by an Amalgame package."
    done < <(find "$d" -name sqlite3.h -not -path '*/build/*' 2>/dev/null)
    # System libraries declared by package manifests (`libs = [...]`).
    while IFS= read -r m; do
        pkg=$(grep -m1 -E '^name[[:space:]]*=' "$m" | sed -E 's/.*"([^"]*)".*/\1/' || true)
        libs=$(grep -m1 -E '^libs[[:space:]]*=' "$m" | sed -E 's/.*\[(.*)\].*/\1/' | tr -d '" ' || true)
        [ -n "$libs" ] || continue
        IFS=',' read -r -a arr <<< "$libs"
        for l in "${arr[@]}"; do
            [ -n "$l" ] || continue
            case "$l" in
                pq)     lname="libpq";   lv=$(detect_system_version "libpq" "libpq-dev" "libpq" "");     lic="PostgreSQL" ;;
                ssl|crypto) lname="OpenSSL"; lv=$(detect_system_version "openssl" "libssl-dev" "openssl@3" ""); lic="Apache-2.0" ;;
                z)      lname="zlib";    lv=$(detect_system_version "zlib" "zlib1g-dev" "zlib" "");      lic="Zlib" ;;
                *)      lname="lib$l";   lv=$(detect_system_version "lib$l" "" "" "");                   lic="" ;;
            esac
            add_component "sys-$l-${pkg:-pkg}" "$lname" "$lv" "$lic" \
                "pkg:generic/$lname${lv:+@$lv}" "" \
                "system" "package ${pkg:-$m}" "Linked with -l$l by the package; version on the user's system."
        done
    done < <(find "$d" -name amalgame.toml -not -path '*/build/*' 2>/dev/null)
done

# ── Assemble ─────────────────────────────────────────

TS=$(date -u +%Y-%m-%dT%H:%M:%SZ)
SERIAL=$(uuid_v4)

{
    printf '{\n'
    printf '  "bomFormat": "CycloneDX",\n'
    printf '  "specVersion": "1.5",\n'
    printf '  "serialNumber": "urn:uuid:%s",\n' "$SERIAL"
    printf '  "version": 1,\n'
    printf '  "metadata": {\n'
    printf '    "timestamp": "%s",\n' "$TS"
    printf '    "tools": {"components": [{"type": "application", "name": "amalgame tools/sbom/sbom.sh"}]},\n'
    printf '    "component": {"type": "application", "bom-ref": "amc", "name": "amc", "version": "%s", ' "$(json_escape "$AMC_VERSION")"
    printf '"licenses": [{"license": {"id": "Apache-2.0"}}], '
    printf '"purl": "pkg:github/amalgame-lang/Amalgame@v%s"}\n' "$(json_escape "$AMC_VERSION")"
    printf '  },\n'
    printf '  "components": [\n'
    n=${#COMPONENTS[@]}
    for i in "${!COMPONENTS[@]}"; do
        if [ "$i" -lt $((n - 1)) ]; then
            printf '    %s,\n' "${COMPONENTS[$i]}"
        else
            printf '    %s\n' "${COMPONENTS[$i]}"
        fi
    done
    printf '  ],\n'
    printf '  "dependencies": [{"ref": "amc", "dependsOn": ['
    first=1
    for c in "${COMPONENTS[@]}"; do
        ref=$(printf '%s' "$c" | sed -E 's/^\{"type":"library","bom-ref":"([^"]*)".*/\1/')
        if [ $first -eq 1 ]; then first=0; else printf ', '; fi
        printf '"%s"' "$ref"
    done
    printf ']}]\n'
    printf '}\n'
} > "${OUT:-/dev/stdout}"

if [ -n "$OUT" ]; then
    echo "sbom.sh: wrote $OUT (${#COMPONENTS[@]} components, amc $AMC_VERSION)" >&2
fi
