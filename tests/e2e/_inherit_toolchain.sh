#!/usr/bin/env bash
# Tests that override $MCPP_HOME for isolation (fresh BMI cache / git cache /
# etc.) but still need a working toolchain should source this. It names the
# user's homes as upstreams, links the indices and copies the config so the
# default toolchain pin resolves.
#
# Usage:    source "$(dirname "$0")/_inherit_toolchain.sh"
#           # ($MCPP_HOME must be set before sourcing)

if [[ -z "${MCPP_HOME:-}" ]]; then
    echo "FATAL: _inherit_toolchain.sh: MCPP_HOME must be set" >&2
    return 1 2>/dev/null || exit 1
fi
mkdir -p "$MCPP_HOME"

# On Windows, HOME may differ from USERPROFILE; try both.
USER_MCPP="${HOME}/.mcpp"
if [[ ! -d "$USER_MCPP" && -n "${USERPROFILE:-}" ]]; then
    USER_MCPP="$USERPROFILE/.mcpp"
fi

# THE DEVELOPER'S HOMES ARE UPSTREAMS OF THE TEST'S HOME, NEVER LINKS INTO IT
# (mcpp#293, design 2026-11-20 §5.10). Each payload linked into the test's home
# made the developer's store part of it: a hook the test's home ran again (gcc's
# specs, an ELF patch) wrote through the link into the developer's toolchain,
# with paths of the test's temporary home, and an install landed in the
# developer's registry. An upstream is read by link at install and never written
# (docs/25 §3); the test's home installs what it needs from it, and registers
# the programs in its own subos, so no subos is copied either.
name_upstreams() {
    local ups=() u list="" config="$MCPP_HOME/config.toml"
    for u in "$USER_MCPP" "$HOME/.xlings" ${USERPROFILE:+"$USERPROFILE/.xlings"}; do
        [[ -d "$u" ]] && ups+=("\"$(cd "$u" && pwd -P)\"")
    done
    [[ ${#ups[@]} -gt 0 ]] || return 0
    list="upstream = [$(IFS=,; echo "${ups[*]}" | sed 's/,/, /g')]"
    touch "$config"
    # The line goes into the [xlings] table, replacing an upstream it had.
    awk -v line="$list" '
        /^\[/ { if (inx && !done) { print line; done = 1 } inx = ($0 ~ /^\[xlings\]/) }
        inx && /^upstream[ \t]*=/ { next }
        { print }
        END { if (inx && !done) { print line; done = 1 } if (!done) { print ""; print "[xlings]"; print line } }
    ' "$config" > "$config.tmp" && mv "$config.tmp" "$config"
}

# An index is a directory of the test's own whose directories are links: the provider keeps what it read of an
# index in the index's directory, and through a link to the whole of it that was the developer's file.
link_index() {   # <the developer's> <the test's>
    [[ -d "$1" && ! -e "$2" ]] || return 0
    mkdir -p "$2"
    local entry
    for entry in "$1"/* "$1"/.[!.]*; do
        [[ -e "$entry" && "${entry##*/}" != .xlings-index-cache.json ]] || continue
        if [[ -d "$entry" ]]; then ln -s "$entry" "$2/" 2>/dev/null || cp -r "$entry" "$2/"
        else cp "$entry" "$2/"; fi
    done
}
link_index "$USER_MCPP/registry/data/xim-pkgindex" "$MCPP_HOME/registry/data/xim-pkgindex"
for repo in "$USER_MCPP/registry/data/xim-index-repos"/*; do
    [[ -e "$repo" ]] || continue
    mkdir -p "$MCPP_HOME/registry/data/xim-index-repos"
    if [[ -d "$repo" ]]; then link_index "$repo" "$MCPP_HOME/registry/data/xim-index-repos/${repo##*/}"
    else cp -n "$repo" "$MCPP_HOME/registry/data/xim-index-repos/"; fi
done
if [[ "${MCPP_INHERIT_CONFIG:-1}" != "0" && -f "$USER_MCPP/config.toml" ]]; then
    cp -f "$USER_MCPP/config.toml" "$MCPP_HOME/config.toml" 2>/dev/null || true
fi
name_upstreams
if [[ -d "$USER_MCPP/bin" ]]; then
    mkdir -p "$MCPP_HOME"
    [[ -e "$MCPP_HOME/bin" ]] \
        || ln -sf "$USER_MCPP/bin" "$MCPP_HOME/bin" 2>/dev/null \
        || cp -r "$USER_MCPP/bin" "$MCPP_HOME/bin"
fi
# A case's project is a fixture, not a repository: `mcpp new` in this home makes
# none (design 2026-11-27 §3.8); a case of that feature states `--vcs` itself.
# A home with no config.toml is a fresh one, whose first run writes it: left so.
if [[ -f "$MCPP_HOME/config.toml" ]] && ! grep -q '^\[new\]' "$MCPP_HOME/config.toml"; then
    printf '\n[new]\nvcs = "none"\n' >> "$MCPP_HOME/config.toml"
fi
