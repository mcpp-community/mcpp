#!/usr/bin/env bash
# mcpp/install.sh — one-line installer.
#
# Usage:
#   curl -fsSL https://github.com/mcpp-community/mcpp/releases/latest/download/install.sh | bash
#
# Optional env knobs:
#   MCPP_VERSION   — pin a specific version (default: latest)
#   MCPP_PREFIX    — install root (default: $HOME/.mcpp)
#   MCPP_MIRROR    — CN to try the GitCode mirror first
#   MCPP_BUNDLE    — install this local bundle instead of downloading one (its
#                    `.sha256` beside it is checked when present)
#   MCPP_NO_PATH   — set to skip shell-rc PATH editing
#
# What is installed: the openkal bundle (design 2026-12-18 §5.6), one archive
# for every supported system. Its launcher `bin/mcpp` starts the runner of this
# machine (`libexec/okrun/<os>-<arch>/okrun`) with the image of its
# architecture (`lib/<arch>/mcpp.oke`). A version released before the bundle
# has no such asset; it is installed from its platform archive, as before.
#
# mcpp resolves MCPP_HOME from where it was unpacked, so $PREFIX IS the home —
# no env var is required after install.

set -euo pipefail

REPO="mcpp-community/mcpp"
VERSION="${MCPP_VERSION:-latest}"
PREFIX="${MCPP_PREFIX:-$HOME/.mcpp}"

# ---- platform detection ---------------------------------------------------
# The bundle's runners: Linux and macOS on x86_64 and aarch64. PLAT names the
# platform archive of a version released before the bundle.
uname_s=$(uname -s)
uname_m=$(uname -m)
case "${uname_s}-${uname_m}" in
    Linux-x86_64)                 PLAT="linux-x86_64"  ;;
    Linux-aarch64 | Linux-arm64)  PLAT="linux-aarch64" ;;   # aarch64 / arm64 alias
    Darwin-arm64)                 PLAT="macosx-arm64"  ;;
    Darwin-x86_64)                PLAT="macosx-x86_64" ;;   # the bundle only
    *)
        echo "error: unsupported platform ${uname_s}-${uname_m}." >&2
        echo "       Supported: Linux x86_64 and aarch64, macOS arm64 and x86_64; Windows installs through xlings." >&2
        echo "       Build from source instead: https://github.com/${REPO}/blob/main/docs/90-build-from-source.md" >&2
        exit 1
        ;;
esac

WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT

GH_REL="https://github.com/${REPO}/releases"
GTC_API="https://api.gitcode.com/api/v5/repos/xlings-res/mcpp"
GTC_DL="https://gitcode.com/xlings-res/mcpp/releases/download"

# A transfer that stalls (under 1 byte/s for 30 s) or a connection that does not
# open in 8 s fails, so a dead mirror hands over to the next one; the bundle has
# a generous ceiling, a metadata request a short one.
CURL_TRANSFER=(--connect-timeout 8 --speed-limit 1 --speed-time 30)
CURL_ARCHIVE=("${CURL_TRANSFER[@]}" --max-time 10800)
CURL_METADATA=("${CURL_TRANSFER[@]}" --max-time 120)

# ---- download: the bundle, else a version's platform archive ---------------
get() {   # get <url> <label>: the archive into $WORK/mcpp.tar.gz
    echo ":: Trying $2: $1"
    curl --fail --location --silent --show-error "${CURL_ARCHIVE[@]}" -o "$WORK/mcpp.tar.gz" "$1"
}

fetch_github() {
    local base names name
    if [[ "$VERSION" == "latest" ]]; then
        base="${GH_REL}/latest/download"
        names=("mcpp-openkal-bundle.tar.gz" "mcpp-${PLAT}.tar.gz")         # versionless aliases
    else
        base="${GH_REL}/download/v${VERSION}"
        names=("mcpp-${VERSION}-openkal-bundle.tar.gz" "mcpp-${VERSION}-${PLAT}.tar.gz")
    fi
    for name in "${names[@]}"; do
        if get "${base}/${name}" GitHub; then SHA_URL="${base}/${name}.sha256"; SOURCE="GitHub"; return 0; fi
    done
    return 1
}

fetch_gitcode() {
    local ver="$VERSION" name
    if [[ "$ver" == "latest" ]]; then
        ver=$(curl --fail --location --silent "${CURL_METADATA[@]}" \
                "${GTC_API}/releases?per_page=100" 2>/dev/null \
              | grep -oE '"tag_name":"[^"]+"' | sed 's/.*:"//; s/"$//' \
              | sort -V | tail -1)
        [[ -z "$ver" ]] && { echo "error: cannot resolve latest from GitCode" >&2; return 1; }
    fi
    for name in "mcpp-${ver}-openkal-bundle.tar.gz" "mcpp-${ver}-${PLAT}.tar.gz"; do
        if get "${GTC_DL}/${ver}/${name}" "GitCode (CN mirror)"; then
            SHA_URL="${GTC_DL}/${ver}/${name}.sha256"; SOURCE="GitCode"; VERSION="$ver"; return 0
        fi
    done
    return 1
}

SOURCE="" SHA_URL=""
if [[ -n "${MCPP_BUNDLE:-}" ]]; then
    cp "$MCPP_BUNDLE" "$WORK/mcpp.tar.gz"
    SOURCE="$MCPP_BUNDLE"
    [[ -f "${MCPP_BUNDLE}.sha256" ]] && cp "${MCPP_BUNDLE}.sha256" "$WORK/mcpp.sha256"
elif [[ "${MCPP_MIRROR:-}" == "CN" ]]; then
    fetch_gitcode || fetch_github || { echo "error: download failed (GitCode + GitHub)" >&2; exit 1; }
else
    fetch_github || { echo ":: GitHub unavailable — falling back to GitCode (CN mirror)"; fetch_gitcode; } \
        || { echo "error: download failed (GitHub + GitCode)" >&2; exit 1; }
fi
echo ":: Using ${SOURCE}"

# ---- sha256 verification ----------------------------------------------------
if [[ -n "$SHA_URL" ]]; then
    curl --fail --location --silent --show-error "${CURL_METADATA[@]}" -o "$WORK/mcpp.sha256" "$SHA_URL" 2>/dev/null || {
        echo "warning: no .sha256 sidecar (${SOURCE}), skipping verification" >&2
    }
fi
if [[ -s "$WORK/mcpp.sha256" ]]; then
    expected=$(awk '{print $1}' "$WORK/mcpp.sha256")
    if command -v sha256sum >/dev/null 2>&1; then
        actual=$(sha256sum "$WORK/mcpp.tar.gz" | awk '{print $1}')
    else
        actual=$(shasum -a 256 "$WORK/mcpp.tar.gz" | awk '{print $1}')
    fi
    if [[ "$expected" != "$actual" ]]; then
        echo "error: sha256 mismatch" >&2
        echo "  expected: $expected" >&2
        echo "  actual:   $actual"   >&2
        exit 1
    fi
    echo ":: sha256 verified"
fi

# ---- install ----------------------------------------------------------------
# Every archive wraps its contents in one directory, stripped here: $PREFIX
# holds bin/, lib/, libexec/ (or a platform archive's tree) directly.
mkdir -p "$PREFIX"
echo ":: Extracting to $PREFIX"
tar -xzf "$WORK/mcpp.tar.gz" -C "$PREFIX" --strip-components=1

# ---- PATH -------------------------------------------------------------------
if [[ -z "${MCPP_NO_PATH:-}" ]]; then
    rc=""
    case "${SHELL##*/}" in
        bash) rc="$HOME/.bashrc" ;;
        zsh)  rc="${ZDOTDIR:-$HOME}/.zshrc" ;;
        fish) rc="$HOME/.config/fish/config.fish" ;;
    esac
    if [[ -n "$rc" ]]; then
        if [[ "${SHELL##*/}" == "fish" ]]; then
            line="set -gx PATH \"$PREFIX/bin\" \$PATH"
        else
            line="export PATH=\"$PREFIX/bin:\$PATH\""
        fi
        mkdir -p "$(dirname "$rc")"
        if ! grep -Fqs "$PREFIX/bin" "$rc" 2>/dev/null; then
            printf '\n# mcpp\n%s\n' "$line" >> "$rc"
            echo ":: Added $PREFIX/bin to PATH via $rc"
        else
            echo ":: $PREFIX/bin already on PATH in $rc"
        fi
    else
        echo ":: Unknown shell — add this to your shell rc manually:"
        echo "     export PATH=\"$PREFIX/bin:\$PATH\""
    fi
fi

echo
"$PREFIX/bin/mcpp" --version
echo
echo "✓ mcpp installed at $PREFIX"
if [[ -n "${rc:-}" ]]; then
    echo "  Open a new shell (or 'source $rc') and run:  mcpp --help"
else
    echo "  Add $PREFIX/bin to your PATH, then run:  mcpp --help"
fi
