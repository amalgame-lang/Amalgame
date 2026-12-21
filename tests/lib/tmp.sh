# shellcheck shell=bash
# ─────────────────────────────────────────────────────
#  tests/lib/tmp.sh — shared scratch-dir helper for the shell
#  runners and tools (source it, don't execute it):
#
#      . "$(dirname "$0")/../tests/lib/tmp.sh"
#      work=$(amc_mktemp_dir amc-stdlib)
#
#  amc_tmp_root       prints the scratch root: $TMPDIR, then
#                     $RUNNER_TEMP, $TEMP, $TMP, falling back to /tmp.
#  amc_mktemp_dir P   creates a fresh <root>/P-XXXXXX dir, prints it.
#
#  On Windows (MSYS2 / Git Bash / Cygwin) paths are printed in mixed
#  form (C:/Users/…) via cygpath -m, so the same string works in sh
#  and in native programs (amc.exe, gcc) — "/tmp" means C:\tmp to
#  those. Never hardcode /tmp or call a bare `mktemp` in a runner.
# ─────────────────────────────────────────────────────

amc_tmp_root() {
    local root=""
    for root in "${TMPDIR:-}" "${RUNNER_TEMP:-}" "${TEMP:-}" "${TMP:-}" /tmp; do
        [ -n "$root" ] && [ -d "$root" ] && break
        root=""
    done
    [ -n "$root" ] || root=/tmp
    case "$(uname -s 2>/dev/null)" in
        MINGW*|MSYS*|CYGWIN*)
            if command -v cygpath >/dev/null 2>&1; then
                root=$(cygpath -m "$root")
            fi
            ;;
    esac
    printf '%s\n' "${root%/}"
}

amc_mktemp_dir() {
    local prefix="${1:-amc}"
    mktemp -d "$(amc_tmp_root)/${prefix}-XXXXXX"
}
