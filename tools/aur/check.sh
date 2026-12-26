#!/usr/bin/env bash
# The check of mcpp-bin and mcpp-m, run by .github/workflows/aur-publish.yml on
# the package installed under $1: "/" after pacman -U, or the package's tree
# where nothing is installed (an architecture without an Arch image). The action
# names the package in AUR_PKGNAME and its version in AUR_PKGVER.
#
#   1. a normal user creates, builds and runs a project;
#   2. the image and the runner mcpp-m built from source are those of the
#      release, byte for byte. (The launcher bin/mcpp states the architectures
#      its package holds, so the source package's names this one only.)
set -euo pipefail
root="${1:?usage: check.sh <root of the installed package>}"
root="${root%/}"
name="${AUR_PKGNAME:?}"
ver="${AUR_PKGVER:?}"
arch=$(uname -m)
work=$(mktemp -d)
fail() { echo "FAIL: $*" >&2; exit 1; }

# A home of its own, as a user's first run has.
home="$work/home"
mkdir "$home"
if [[ -z "$root" ]]; then
    # Installed: the command on PATH, which sets MCPP_HOME itself.
    user=(env -u MCPP_HOME HOME="$home" PATH=/usr/bin:/bin)
    mcpp=/usr/bin/mcpp
else
    user=(env HOME="$home" MCPP_HOME="$home/.mcpp")
    mcpp="$root/opt/mcpp/bin/mcpp"
fi
if [[ $(id -u) == 0 ]]; then
    id tester >/dev/null 2>&1 || useradd -m tester
    chmod 755 "$work"
    chown tester "$home"
    user=(runuser -u tester -- "${user[@]}")
fi
(
    cd "$home"
    said=$("${user[@]}" "$mcpp" --version)
    echo "$said"
    grep -qF "$ver" <<<"$said" || fail "the package of $ver reports: $said"
    "${user[@]}" "$mcpp" new hello
    cd hello
    "${user[@]}" "$mcpp" run
)

if [[ "$name" == mcpp-m ]]; then
    asset="mcpp-$ver-openkal-bundle.tar.gz"
    release="https://github.com/mcpp-community/mcpp/releases/download/v$ver"
    (
        cd "$work"
        curl -fsSL --retry 3 -O "$release/$asset" -O "$release/$asset.sha256"
        sha256sum -c "$asset.sha256" >/dev/null
        tar -xzf "$asset"
    )
    differ=()
    for file in "lib/$arch/mcpp.oke" "libexec/okrun/linux-$arch/okrun"; do
        cmp -s "$root/opt/mcpp/$file" "$work/mcpp-$ver-openkal-bundle/$file" || differ+=("/opt/mcpp/$file")
    done
    ((${#differ[@]} == 0)) || fail "not the release's bytes: ${differ[*]}"
fi
echo "PASS: $name $ver"
