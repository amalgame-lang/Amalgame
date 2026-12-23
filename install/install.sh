#!/usr/bin/env bash
# ═══════════════════════════════════════════════════════════
#  Amalgame Language — Universal Installer
#  https://github.com/amalgame-lang/Amalgame
#
#  Downloads the prebuilt release tarball for your OS/arch and
#  unpacks it under AMC_PREFIX, matching the XDG-style layout
#  amc itself looks for:
#
#    <prefix>/bin/amc(.exe)
#    <prefix>/share/amalgame/runtime/    _runtime.h + Amalgame_*.h
#    <prefix>/share/amalgame/lib/        libamalgame.a
#    <prefix>/share/amalgame/stdlib/     bundled-stdlib .am facades
#    <prefix>/share/amalgame/docs/       grammar + language tour
#
#  amc resolves these paths via Program.ResolveRuntimeDir /
#  ResolveLibAmalgameA (since v0.8.1) — no environment override
#  needed for the standard layout.
#
#  Usage:
#    curl -sSL https://amalgame.me/install.sh | bash
#
#  Served by amalgame.me: copy of install/install.sh from
#  amalgame-lang/Amalgame (main, 2bbb544), with these fixes:
#    - mkdir of share/amalgame/* after the .bak moves (cp failed on
#      every install: the fresh dirs were moved away first);
#    - STDLIB_DIR follows the ~/.local fallback and the Homebrew
#      prefix (stdlib went to /usr/local/share/amalgame/stdlib);
#    - clear error when the release has no archive for this system
#      (Intel Mac, FreeBSD) and when run by sh instead of bash;
#    - the PATH test uses [[ ]] (the pattern never matched, so the
#      rc files were edited even when bin was already on PATH).
#
#  Env vars:
#    AMC_VERSION    — version to install             (default: latest)
#    AMC_PREFIX     — install prefix                 (default: /usr/local)
#    AMC_NO_GCC     — skip GCC check                 (set to 1 to skip)
#    AMC_NO_DEPS    — skip runtime dep install       (set to 1 to skip)
#    AMC_NO_EDITORS — skip editor extension install  (set to 1 to skip)
#    AMC_NO_SAMPLE  — skip sample-project scaffold   (set to 1 to skip)
#    AMC_NO_TELEMETRY — keep the daily usage ping off (set to 1); the
#                     install sends one install ping either way
# ═══════════════════════════════════════════════════════════

if [ -z "${BASH_VERSION:-}" ]; then
    echo "This installer needs bash:  curl -sSL https://amalgame.me/install.sh | bash" >&2
    exit 1
fi

set -euo pipefail

# ── Config ────────────────────────────────────────────────
REPO="amalgame-lang/Amalgame"
VERSION="${AMC_VERSION:-latest}"
PREFIX="${AMC_PREFIX:-/usr/local}"
BIN_DIR="$PREFIX/bin"
SHARE_DIR="$PREFIX/share/amalgame"
RUNTIME_DIR="$SHARE_DIR/runtime"
LIB_DIR="$SHARE_DIR/lib"
STDLIB_DIR="$SHARE_DIR/stdlib"
DOCS_DIR="$SHARE_DIR/docs"
TMP_DIR="$(mktemp -d)"
trap 'rm -rf "$TMP_DIR"' EXIT

# ── Colors ────────────────────────────────────────────────
if [ -t 1 ]; then
    RED='\033[0;31m'; GREEN='\033[0;32m'; YELLOW='\033[0;33m'
    CYAN='\033[0;36m'; BOLD='\033[1m'; NC='\033[0m'
else
    RED=''; GREEN=''; YELLOW=''; CYAN=''; BOLD=''; NC=''
fi

info()    { echo -e "${CYAN}  →${NC} $*"; }
success() { echo -e "${GREEN}  ✓${NC} $*"; }
warn()    { echo -e "${YELLOW}  !${NC} $*"; }
error()   { echo -e "${RED}  ✗${NC} $*" >&2; exit 1; }
header()  { echo -e "\n${BOLD}$*${NC}"; }

# ── Banner ────────────────────────────────────────────────
echo -e "${BOLD}"
echo "  ╔═══════════════════════════════════════╗"
echo "  ║   Amalgame Language Installer         ║"
echo "  ║   https://github.com/$REPO  ║"
echo "  ╚═══════════════════════════════════════╝"
echo -e "${NC}"

# ── Detect OS and architecture ────────────────────────────
header "Detecting system..."

OS="$(uname -s)"
ARCH="$(uname -m)"

case "$OS" in
    Linux)
        case "$ARCH" in
            x86_64)  TARGET="linux-x86_64"  ;;
            aarch64) TARGET="linux-arm64"   ;;
            # 32-bit ARM (older Pis / Raspberry Pi OS 32-bit). No
            # prebuilt tarball is published yet — fail with an honest
            # message instead of a confusing 404 on the download. Use
            # a 64-bit OS on Pi 3/4/5, or build from source. Tracked in
            # ROADMAP "Distribution".
            armv7l|armv6l|arm)
                error "32-bit ARM ($ARCH) has no prebuilt release yet. On a Pi 3/4/5 install a 64-bit OS (uname -m → aarch64), or build from source: https://github.com/$REPO" ;;
            *)       error "Unsupported architecture: $ARCH" ;;
        esac
        PKG_MGR=""
        if command -v apt-get &>/dev/null; then PKG_MGR="apt";
        elif command -v dnf &>/dev/null;   then PKG_MGR="dnf";
        elif command -v pacman &>/dev/null; then PKG_MGR="pacman";
        elif command -v zypper &>/dev/null; then PKG_MGR="zypper";
        fi
        ;;
    Darwin)
        case "$ARCH" in
            x86_64)  TARGET="macos-x86_64" ;;
            arm64)   TARGET="macos-arm64"  ;;
            *)       error "Unsupported architecture: $ARCH" ;;
        esac
        PKG_MGR="brew"
        # macOS Homebrew layout: ARM lives at /opt/homebrew, Intel at
        # /usr/local. Pick the active prefix if the user didn't pin
        # AMC_PREFIX explicitly — that way `amc` lands next to the
        # rest of Homebrew without an extra PATH entry.
        if [ "${AMC_PREFIX:-}" = "" ] && command -v brew &>/dev/null; then
            PREFIX="$(brew --prefix)"
            BIN_DIR="$PREFIX/bin"
            SHARE_DIR="$PREFIX/share/amalgame"
            RUNTIME_DIR="$SHARE_DIR/runtime"
            LIB_DIR="$SHARE_DIR/lib"
            STDLIB_DIR="$SHARE_DIR/stdlib"
            DOCS_DIR="$SHARE_DIR/docs"
        fi
        ;;
    FreeBSD)
        TARGET="freebsd-x86_64"
        PKG_MGR="pkg"
        ;;
    *)
        error "Unsupported OS: $OS (on Windows, use the .msi installer: https://amalgame.me/en/install)"
        ;;
esac

# Default to user-local install when running unprivileged outside the
# standard prefixes — saves users from hitting "permission denied" on
# /usr/local when they didn't think to sudo. They can still pass
# AMC_PREFIX=/usr/local explicitly with sudo if they want system-wide.
if [ "${AMC_PREFIX:-}" = "" ] && [ "$EUID" -ne 0 ] && [ ! -w "$PREFIX" ]; then
    warn "Not root and $PREFIX not writable — falling back to user-local install."
    PREFIX="$HOME/.local"
    BIN_DIR="$PREFIX/bin"
    SHARE_DIR="$PREFIX/share/amalgame"
    RUNTIME_DIR="$SHARE_DIR/runtime"
    LIB_DIR="$SHARE_DIR/lib"
    STDLIB_DIR="$SHARE_DIR/stdlib"
    DOCS_DIR="$SHARE_DIR/docs"
fi

info "OS       : $OS"
info "Arch     : $ARCH"
info "Target   : $TARGET"
info "Prefix   : $PREFIX"

# Decide once whether file ops need sudo. User-local prefix (e.g.
# $HOME/.local) never does; system prefix (/usr/local) does unless
# we're already root.
if [ -w "$(dirname "$PREFIX")" ] || [ "$EUID" -eq 0 ]; then
    SUDO=""
else
    SUDO="sudo"
fi

# ── Check dependencies ────────────────────────────────────
header "Checking dependencies..."

check_dep() {
    if command -v "$1" &>/dev/null; then
        success "$1 found ($(command -v $1))"
        return 0
    else
        return 1
    fi
}

install_dep_linux() {
    local pkg="$1"
    info "Installing $pkg..."
    case "$PKG_MGR" in
        apt)    sudo apt-get install -y "$pkg" ;;
        dnf)    sudo dnf install -y "$pkg" ;;
        pacman) sudo pacman -S --noconfirm "$pkg" ;;
        zypper) sudo zypper install -y "$pkg" ;;
        *)      warn "Cannot auto-install $pkg — please install it manually" ;;
    esac
}

# GCC — required to compile the .c amc emits.
if [ "${AMC_NO_GCC:-0}" != "1" ]; then
    if ! check_dep gcc; then
        warn "GCC not found — attempting to install..."
        case "$OS" in
            Linux)   install_dep_linux gcc ;;
            Darwin)
                # `xcode-select --install` opens an Apple GUI dialog
                # the user must click through; we can't script around
                # that. Block here with a clear actionable message
                # rather than continuing and failing later at `amc build`.
                if xcode-select -p &>/dev/null; then
                    success "Xcode Command Line Tools already installed at $(xcode-select -p)"
                else
                    warn "Xcode Command Line Tools needed for gcc."
                    warn "1. In another terminal, run:  xcode-select --install"
                    warn "2. Accept Apple's GUI dialog and wait for completion (~5 min)"
                    warn "3. Re-run this installer."
                    error "Re-run after Xcode CLT install completes"
                fi
                ;;
            FreeBSD) sudo pkg install -y gcc ;;
        esac
    fi
fi

# Runtime libraries — libgc (Boehm GC), libcurl, zlib (libm is part
# of glibc / libSystem so it never needs explicit install). SDL2 +
# SDL2_ttf are pulled in for the `amc new --template forms` GUI
# workflow — set AMC_NO_GUI=1 to skip them on minimal installs.
INSTALL_GUI="${AMC_NO_GUI:-0}"
if [ "${AMC_NO_DEPS:-0}" != "1" ]; then
    header "Checking runtime dependencies..."
    case "$OS" in
        Linux)
            case "$PKG_MGR" in
                apt)
                    missing=()
                    dpkg -s libgc-dev &>/dev/null || missing+=("libgc-dev")
                    dpkg -s libcurl4-openssl-dev &>/dev/null || missing+=("libcurl4-openssl-dev")
                    dpkg -s zlib1g-dev &>/dev/null || missing+=("zlib1g-dev")
                    if [ "$INSTALL_GUI" != "1" ]; then
                        dpkg -s libsdl2-dev     &>/dev/null || missing+=("libsdl2-dev")
                        dpkg -s libsdl2-ttf-dev &>/dev/null || missing+=("libsdl2-ttf-dev")
                    fi
                    if [ ${#missing[@]} -gt 0 ]; then
                        info "Installing: ${missing[*]}"
                        sudo apt-get install -y "${missing[@]}"
                    fi
                    ;;
                dnf)
                    sudo dnf install -y gc-devel libcurl-devel zlib-devel 2>/dev/null || true
                    if [ "$INSTALL_GUI" != "1" ]; then
                        sudo dnf install -y SDL2-devel SDL2_ttf-devel 2>/dev/null || true
                    fi
                    ;;
                pacman)
                    sudo pacman -S --noconfirm gc curl zlib 2>/dev/null || true
                    if [ "$INSTALL_GUI" != "1" ]; then
                        sudo pacman -S --noconfirm sdl2 sdl2_ttf 2>/dev/null || true
                    fi
                    ;;
                zypper)
                    sudo zypper install -y libgc-devel libcurl-devel zlib-devel 2>/dev/null || true
                    if [ "$INSTALL_GUI" != "1" ]; then
                        sudo zypper install -y libSDL2-devel libSDL2_ttf-devel 2>/dev/null || true
                    fi
                    ;;
                *)
                    warn "Unknown package manager — install manually:"
                    warn "  libgc-dev libcurl4-openssl-dev zlib1g-dev (Debian names)"
                    if [ "$INSTALL_GUI" != "1" ]; then
                        warn "  libsdl2-dev libsdl2-ttf-dev (for the forms template)"
                    fi
                    ;;
            esac
            success "Runtime dependencies ready"
            ;;
        Darwin)
            if command -v brew &>/dev/null; then
                brew list bdw-gc &>/dev/null || brew install bdw-gc
                brew list curl   &>/dev/null || brew install curl
                if [ "$INSTALL_GUI" != "1" ]; then
                    brew list sdl2     &>/dev/null || brew install sdl2
                    brew list sdl2_ttf &>/dev/null || brew install sdl2_ttf
                fi
            else
                warn "Homebrew not found — install it at https://brew.sh then run:"
                if [ "$INSTALL_GUI" != "1" ]; then
                    warn "  brew install bdw-gc curl sdl2 sdl2_ttf"
                else
                    warn "  brew install bdw-gc curl"
                fi
            fi
            success "Runtime dependencies ready"
            ;;
        FreeBSD)
            sudo pkg install -y boehm-gc curl 2>/dev/null || true
            if [ "$INSTALL_GUI" != "1" ]; then
                sudo pkg install -y sdl2 sdl2_ttf 2>/dev/null || true
            fi
            ;;
    esac
fi

# curl or wget — for downloading the tarball.
HAS_CURL=0; HAS_WGET=0
check_dep curl && HAS_CURL=1 || true
check_dep wget && HAS_WGET=1 || true
[ $HAS_CURL -eq 0 ] && [ $HAS_WGET -eq 0 ] && error "Neither curl nor wget found"

fetch_url() {
    local url="$1"
    if [ $HAS_CURL -eq 1 ]; then curl -sSL "$url"
    else                          wget -qO- "$url"
    fi
}
download() {
    local url="$1" dest="$2"
    info "Downloading $(basename "$dest")..."
    if [ $HAS_CURL -eq 1 ]; then curl -sSL -o "$dest" "$url"
    else                          wget -qO "$dest" "$url"
    fi
}
# Release assets are pulled through get.amalgame.me first — the sovereign
# cache+stream mirror, where every download is counted in Amalgame's own
# analytics — with a transparent fall back to GitHub Releases if the mirror
# is unreachable. `-f` makes curl fail on HTTP errors so the fallback fires.
# GET_BASE / GH_BASE are assigned below, once VTAG/REPO are resolved.
dl_asset() {   # dl_asset <asset> <dest> — download an asset to a file
    local asset="$1" dest="$2"
    info "Downloading $asset..."
    if [ $HAS_CURL -eq 1 ]; then
        curl -fsSL -o "$dest" "$GET_BASE/$asset" || curl -fsSL -o "$dest" "$GH_BASE/$asset"
    else
        wget -qO "$dest" "$GET_BASE/$asset" || wget -qO "$dest" "$GH_BASE/$asset"
    fi
}
fetch_asset() {   # fetch_asset <asset> — download an asset to stdout
    local asset="$1"
    if [ $HAS_CURL -eq 1 ]; then
        curl -fsSL "$GET_BASE/$asset" || curl -fsSL "$GH_BASE/$asset"
    else
        wget -qO- "$GET_BASE/$asset" || wget -qO- "$GH_BASE/$asset"
    fi
}

# ── Resolve version ───────────────────────────────────────
header "Fetching release info..."
if [ "$VERSION" = "latest" ]; then
    # The GitHub API allows 60 unauthenticated calls per hour and per IP:
    # behind a shared IP (CI runners, a company NAT) it answers 403, and
    # under `set -euo pipefail` the script used to stop here without a
    # word. Fall back to the redirect of the releases/latest page, which
    # has no such limit.
    API_URL="https://api.github.com/repos/$REPO/releases/latest"
    VERSION="$(fetch_url "$API_URL" 2>/dev/null | grep '"tag_name"' | head -n1 | sed 's/.*"tag_name": "\(.*\)".*/\1/' || true)"
    if [ -z "$VERSION" ]; then
        LATEST_URL="https://github.com/$REPO/releases/latest"
        if [ $HAS_CURL -eq 1 ]; then
            VERSION="$(curl -sSL -o /dev/null -w '%{url_effective}' "$LATEST_URL" 2>/dev/null || true)"
        else
            VERSION="$(wget -O /dev/null "$LATEST_URL" 2>&1 | grep -o 'releases/tag/[^ ]*' | tail -n1 || true)"
        fi
        VERSION="${VERSION##*/tag/}"
        case "$VERSION" in v[0-9]*|[0-9]*) ;; *) VERSION="" ;; esac
    fi
    [ -z "$VERSION" ] && error "Could not find the latest Amalgame release (GitHub API and release page both unreachable). Pick a version with AMC_VERSION, e.g. AMC_VERSION=0.9.2"
fi
# Normalise "v0.8.1" → "0.8.1" so the URL stays consistent whether
# the user pinned with or without the leading v.
VTAG="$VERSION"
[ "${VTAG#v}" = "$VTAG" ] && VTAG="v$VTAG"
VNUM="${VTAG#v}"
info "Version  : $VTAG"

GET_BASE="https://get.amalgame.me/amc/$VTAG"
GH_BASE="https://github.com/$REPO/releases/download/$VTAG"
ARCHIVE="amc-$VNUM-$TARGET.tar.gz"

# ── Download & verify ─────────────────────────────────────
header "Downloading Amalgame $VTAG..."
ARCHIVE_PATH="$TMP_DIR/$ARCHIVE"
dl_asset "$ARCHIVE" "$ARCHIVE_PATH" || error "No $ARCHIVE in release $VTAG: no prebuilt amc for $TARGET. Build from source: https://amalgame.me/en/install#source"

# Verify checksum if the release ships one. Releases since v0.8.32
# bundle every per-OS artifact in a single `checksums.sha256` (one
# line per asset), not a per-archive `.sha256`. Extract our row out
# of it before feeding `sha256sum -c`.
CHECKSUM_ALL="$TMP_DIR/checksums.sha256"
CHECKSUM_FILE="$TMP_DIR/$ARCHIVE.sha256"
if fetch_asset "checksums.sha256" > "$CHECKSUM_ALL" 2>/dev/null && \
   grep -qE "[[:space:]]\*?$ARCHIVE\$" "$CHECKSUM_ALL"; then
    grep -E "[[:space:]]\*?$ARCHIVE\$" "$CHECKSUM_ALL" > "$CHECKSUM_FILE"
    info "Verifying checksum..."
    if command -v sha256sum &>/dev/null; then
        (cd "$TMP_DIR" && sha256sum -c "$ARCHIVE.sha256")
        success "Checksum verified"
    elif command -v shasum &>/dev/null; then
        (cd "$TMP_DIR" && shasum -a 256 -c "$ARCHIVE.sha256")
        success "Checksum verified"
    else
        warn "sha256sum / shasum not found — skipping checksum verification"
    fi
else
    warn "checksums.sha256 missing or no entry for $ARCHIVE — skipping verification"
fi

# ── Install ───────────────────────────────────────────────
header "Installing to $PREFIX..."

info "Extracting archive..."
tar -xzf "$ARCHIVE_PATH" -C "$TMP_DIR"
EXTRACT_DIR="$TMP_DIR/amc-$VNUM-$TARGET"
[ -d "$EXTRACT_DIR" ] || error "Unexpected archive layout — missing $EXTRACT_DIR"

# The tarball is already laid out the way amc expects (bin/ +
# share/amalgame/{runtime,lib,docs}), produced by release.yml since
# v0.8.1. We just copy the tree into $PREFIX — no per-file rewiring.
# Back up an existing share/amalgame/ install so users can roll back
# without re-downloading. Skipped for bin/amc (atomic replace via cp).
backup_dir() {
    local target="$1"
    if [ -d "$target" ] && [ ! -L "$target" ]; then
        $SUDO rm -rf "$target.bak"
        $SUDO mv "$target" "$target.bak"
        info "moved old $target to $target.bak"
    fi
}
backup_dir "$RUNTIME_DIR"
backup_dir "$LIB_DIR"
backup_dir "$STDLIB_DIR"
backup_dir "$DOCS_DIR"
$SUDO mkdir -p "$BIN_DIR" "$RUNTIME_DIR" "$LIB_DIR" "$STDLIB_DIR" "$DOCS_DIR"

# Binary (and Windows DLLs if any landed in bin/).
$SUDO install -m 755 "$EXTRACT_DIR/bin/amc" "$BIN_DIR/amc"
success "Binary → $BIN_DIR/amc"
for extra in "$EXTRACT_DIR/bin/"*; do
    [ "$(basename "$extra")" = "amc" ] && continue
    [ -e "$extra" ] || continue
    $SUDO install -m 755 "$extra" "$BIN_DIR/"
done

# Runtime headers + libamalgame.a + bundled-stdlib facades + LLM docs.
$SUDO cp -r "$EXTRACT_DIR/share/amalgame/runtime"/* "$RUNTIME_DIR/"
success "Runtime headers → $RUNTIME_DIR/"
if [ -d "$EXTRACT_DIR/share/amalgame/lib" ]; then
    $SUDO cp -r "$EXTRACT_DIR/share/amalgame/lib"/* "$LIB_DIR/"
    success "libamalgame.a → $LIB_DIR/"
fi
# Bug 6 fix (v0.8.26+): ship the bundled-stdlib .am facades so
# `amc build` can auto-attach them as `--external` when user code
# imports the matching namespace (Amalgame.Formats.Json etc.).
if [ -d "$EXTRACT_DIR/share/amalgame/stdlib" ]; then
    $SUDO cp -r "$EXTRACT_DIR/share/amalgame/stdlib"/* "$STDLIB_DIR/"
    success "Stdlib facades → $STDLIB_DIR/"
fi
if [ -d "$EXTRACT_DIR/share/amalgame/docs" ]; then
    $SUDO cp -r "$EXTRACT_DIR/share/amalgame/docs"/* "$DOCS_DIR/"
    success "User guide + LLM docs → $DOCS_DIR/ (offline: $DOCS_DIR/guide/)"
fi

# Clean up the legacy <prefix>/lib/amalgame layout produced by
# pre-v0.8.1 installers, if present — those files would shadow the
# new share/amalgame/runtime if a user re-runs the installer.
if [ -d "$PREFIX/lib/amalgame" ]; then
    $SUDO rm -rf "$PREFIX/lib/amalgame.bak"
    $SUDO mv "$PREFIX/lib/amalgame" "$PREFIX/lib/amalgame.bak"
    info "moved legacy $PREFIX/lib/amalgame to .bak (no longer used)"
fi

# ── Shell configuration ───────────────────────────────────
header "Configuring shell..."
add_to_path() {
    local shell_rc="$1"
    [ ! -f "$shell_rc" ] && return
    if grep -q "Amalgame" "$shell_rc" 2>/dev/null; then
        info "$shell_rc already configured"
        return
    fi
    {
        echo ""
        echo "# Amalgame Language"
        echo "export PATH=\"$BIN_DIR:\$PATH\""
    } >> "$shell_rc"
    success "Added to $shell_rc"
}

# Only edit shell rcs when the install prefix isn't already on PATH.
# amc no longer needs AMC_RUNTIME — its built-in lookup chain finds
# share/amalgame/{runtime,lib} relative to the resolved binary path.
if [[ ":$PATH:" != *":$BIN_DIR:"* ]]; then
    SHELL_NAME="$(basename "${SHELL:-/bin/sh}")"
    case "$SHELL_NAME" in
        bash) add_to_path "$HOME/.bashrc"; add_to_path "$HOME/.bash_profile" ;;
        zsh)  add_to_path "$HOME/.zshrc" ;;
        fish) command -v fish &>/dev/null && fish -c "fish_add_path $BIN_DIR" 2>/dev/null || true ;;
        *)    warn "Unknown shell $SHELL_NAME — add $BIN_DIR to your PATH manually" ;;
    esac
fi

# ── Verification ──────────────────────────────────────────
header "Verifying installation..."
if "$BIN_DIR/amc" --version &>/dev/null; then
    success "amc installed successfully!"
    echo ""
    "$BIN_DIR/amc" --version
else
    error "Installation failed — $BIN_DIR/amc did not run cleanly"
fi

# ── Telemetry ─────────────────────────────────────────────
# One install ping (amc version, OS, CPU architecture), then the daily
# usage ping is on unless AMC_NO_TELEMETRY=1; an earlier choice is kept
# on upgrade. AMALGAME_NO_TELEMETRY=1 / DO_NOT_TRACK=1 turn everything
# off. Never fails the install.
header "Telemetry..."
"$BIN_DIR/amc" telemetry install 2>/dev/null | sed 's/^/  /' || true

# ── Editor integration ────────────────────────────────────
# Goal: a user who runs install.sh ends up with a working LSP +
# debug + syntax-highlight setup in whatever editor they already use.
# Auto-detect editors on PATH, never edit a config they didn't already
# have. Opt out wholesale with AMC_NO_EDITORS=1.
if [ "${AMC_NO_EDITORS:-0}" != "1" ]; then
    header "Wiring editor integrations..."

    # ── VS Code family ─────────────────────────────────────
    # Bundled .vsix lives under share/amalgame/editors/vscode/.
    # `--install-extension` is idempotent (updates if already present).
    VSIX_DIR="$SHARE_DIR/editors/vscode"
    VSIX_FILE=""
    if [ -d "$VSIX_DIR" ]; then
        # `sort -V` for semver: amalgame-0.10.0 > amalgame-0.3.0,
        # which plain alphabetic glob would get wrong.
        VSIX_FILE="$(ls -1 "$VSIX_DIR"/amalgame-*.vsix 2>/dev/null | sort -V | tail -n1)"
    fi

    if [ -n "$VSIX_FILE" ]; then
        vscode_any=0
        for cli in code code-insiders codium code-oss; do
            if command -v "$cli" &>/dev/null; then
                if "$cli" --install-extension "$VSIX_FILE" --force &>/dev/null; then
                    success "$cli: Amalgame extension installed"
                    vscode_any=1
                else
                    warn "$cli: --install-extension failed (try: $cli --install-extension $VSIX_FILE)"
                fi
            fi
        done
        [ "$vscode_any" -eq 0 ] && info "VS Code: not detected — skipping (.vsix at $VSIX_FILE)"
    fi

    # ── Neovim ─────────────────────────────────────────────
    # Drop a self-contained lua module the user opts into from their
    # init.lua with `require('amalgame_lsp')`. Doesn't touch init.lua
    # itself — too many competing setups to safely edit.
    if command -v nvim &>/dev/null; then
        NVIM_DIR="${XDG_CONFIG_HOME:-$HOME/.config}/nvim/lua"
        mkdir -p "$NVIM_DIR"
        cat > "$NVIM_DIR/amalgame_lsp.lua" <<'NVIM_LUA'
-- Amalgame LSP integration. Source from your init.lua with:
--   require('amalgame_lsp')
-- Generated by install.sh — safe to delete or edit.
local ok, lspconfig = pcall(require, 'lspconfig')
if not ok then
  vim.notify('amalgame_lsp: nvim-lspconfig missing', vim.log.levels.WARN)
  return
end

local configs = require('lspconfig.configs')
if not configs.amalgame then
  configs.amalgame = {
    default_config = {
      cmd       = { 'amc', 'lsp' },
      filetypes = { 'amalgame' },
      root_dir  = lspconfig.util.root_pattern('amalgame.toml', '.git'),
      settings  = {},
    },
  }
end

lspconfig.amalgame.setup({})
vim.filetype.add({ extension = { am = 'amalgame' } })
NVIM_LUA
        success "Neovim: $NVIM_DIR/amalgame_lsp.lua written"
        info  "       add  require('amalgame_lsp')  to your init.lua"
    else
        info "Neovim: not detected — skipping"
    fi

    # ── Helix ──────────────────────────────────────────────
    # Append [[language]] + [language-server.amalgame-lsp] to
    # ~/.config/helix/languages.toml — idempotent via grep guard.
    if command -v hx &>/dev/null; then
        HELIX_DIR="${XDG_CONFIG_HOME:-$HOME/.config}/helix"
        HELIX_LANG="$HELIX_DIR/languages.toml"
        mkdir -p "$HELIX_DIR"
        if [ -f "$HELIX_LANG" ] && grep -q '\[language-server\.amalgame-lsp\]' "$HELIX_LANG"; then
            info "Helix: $HELIX_LANG already has Amalgame block — skipping"
        else
            cat >> "$HELIX_LANG" <<'HELIX_TOML'

# ── Amalgame (added by Amalgame installer) ───────────────────
[[language]]
name             = "amalgame"
scope            = "source.amalgame"
injection-regex  = "amalgame"
file-types       = ["am"]
language-servers = ["amalgame-lsp"]
indent           = { tab-width = 4, unit = "    " }

[language-server.amalgame-lsp]
command = "amc"
args    = ["lsp"]
HELIX_TOML
            success "Helix: $HELIX_LANG updated"
        fi
    else
        info "Helix: not detected — skipping"
    fi
fi

# ── Sample project scaffold ───────────────────────────────
# Drop a ready-to-open `MyFirstApp` under ~/Amalgame/samples/ so the
# user has somewhere to F5 into without first remembering `amc new`.
# Idempotent: if the directory already exists we leave it alone.
SAMPLE_PARENT="$HOME/Amalgame/samples"
SAMPLE_DIR="$SAMPLE_PARENT/MyFirstApp"
SAMPLE_CREATED=0
if [ "${AMC_NO_SAMPLE:-0}" != "1" ]; then
    if [ ! -d "$SAMPLE_DIR" ]; then
        header "Scaffolding sample project..."
        mkdir -p "$SAMPLE_PARENT"
        if (cd "$SAMPLE_PARENT" && "$BIN_DIR/amc" new MyFirstApp --vscode >/dev/null 2>&1); then
            success "Sample project → $SAMPLE_DIR"
            SAMPLE_CREATED=1
        else
            warn "amc new MyFirstApp failed (try manually: cd $SAMPLE_PARENT && amc new MyFirstApp --vscode)"
        fi
    else
        info "Sample at $SAMPLE_DIR already exists — leaving it alone"
        SAMPLE_CREATED=1
    fi
fi

# ── Done ──────────────────────────────────────────────────
echo ""
echo -e "${GREEN}${BOLD}  Amalgame is ready!${NC}"
echo ""
if [ "$SAMPLE_CREATED" -eq 1 ]; then
    echo "  Open the sample project:"
    echo -e "    ${CYAN}code $SAMPLE_DIR${NC}"
    echo -e "    ${CYAN}cd $SAMPLE_DIR && ./build.sh && ./MyFirstApp${NC}"
    echo ""
fi
echo "  Or start your own:"
echo -e "    ${CYAN}amc new myapp --vscode${NC}     # scaffold an executable (F5-ready in VS Code)"
echo -e "    ${CYAN}cd myapp && ./build.sh${NC}      # release build"
echo -e "    ${CYAN}./build.sh -g${NC}               # debug build (DWARF, for \`amc dap\`)"
echo ""
echo "  Build a GUI app (SDL2 already installed above):"
echo -e "    ${CYAN}amc new myapp --template forms${NC}"
echo -e "    ${CYAN}cd myapp && amc package add ui-sdl ui-forms && ./build.sh${NC}"
echo ""
echo "  Documentation (full user guide):"
echo -e "    ${CYAN}$DOCS_DIR/guide/${NC}   (offline — shipped with this install; a PDF is on each GitHub Release)"
echo -e "    ${CYAN}https://amalgame.me${NC}    (online — always the latest)"
echo ""
if [[ ":$PATH:" != *":$BIN_DIR:"* ]]; then
    echo -e "  ${YELLOW}Restart your shell or run: source ~/.bashrc${NC}\n"
fi
