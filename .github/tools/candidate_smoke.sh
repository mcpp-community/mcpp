#!/usr/bin/env bash
# candidate_smoke.sh — a release candidate, installed by its two entries, runs on this host (design
# 2026-12-18 §5.6, M13).
#
#   candidate_smoke.sh <version> <assets dir> [<previous version>]
#
# The bundle: install.sh unpacks it (on Windows it is unpacked as install.sh would), its launcher
# answers the version, the unpacked tree is the home, and a new project builds and runs -- the
# build's steps start the engine through the build directory's runner and launch record (D9). With
# a previous version, that release is installed first into the same prefix and builds the project,
# and the candidate then builds it over that home. The okb: this host's runner of the bundle runs
# it and it answers the version, and placed in an xlings store it reads its channel as xlings.
set -euo pipefail
fail() { echo "candidate: $*" >&2; exit 1; }

version=${1:?version required}
assets=${2:?assets directory required}
previous=${3:-}
bundle="$assets/mcpp-$version-openkal-bundle.tar.gz"
okb="$assets/mcpp-$version.okb"
[[ -f "$bundle" && -f "$okb" ]] || fail "the assets hold no bundle and okb of $version"

case "$(uname -s)" in
  MINGW*|MSYS*|CYGWIN*) os=windows; exe=.exe ;;
  Darwin*)              os=macos;   exe=    ;;
  *)                    os=linux;   exe=    ;;
esac
case "$(uname -m)" in
  x86_64|amd64|AMD64)  arch=x86_64 ;;
  aarch64|arm64|ARM64) arch=aarch64 ;;
  *) fail "unsupported architecture $(uname -m)" ;;
esac

work=$(mktemp -d)
prefix="$work/mcpp"
project="$work/hello"

install_bundle() {   # install_bundle <archive>
  if [[ "$os" == windows ]]; then
    mkdir -p "$prefix"
    tar -xzf "$1" -C "$prefix" --strip-components=1
  else
    MCPP_BUNDLE="$1" MCPP_PREFIX="$prefix" MCPP_NO_PATH=1 bash "$(dirname "$0")/../../install.sh"
  fi
}

build_project() {   # build_project <label>
  ( cd "$project" && env -u MCPP_HOME "$prefix/bin/mcpp$exe" run ) > "$work/run.log" 2>&1 \
    || { cat "$work/run.log"; fail "$1: the project did not build and run"; }
  grep -q 'hello from the candidate' "$work/run.log" || { cat "$work/run.log"; fail "$1: the program's output is missing"; }
  echo "candidate: $1 built and ran the project"
}

mkdir -p "$project/src"
printf '[package]\nname = "hello"\nversion = "0.1.0"\n\n[targets.hello]\nkind = "bin"\nmain = "src/main.cpp"\n' > "$project/mcpp.toml"
printf 'import std;\nint main() { std::println("hello from the candidate"); }\n' > "$project/src/main.cpp"

if [[ -n "$previous" && "$os" != windows ]]; then
  MCPP_VERSION="$previous" MCPP_PREFIX="$prefix" MCPP_NO_PATH=1 bash "$(dirname "$0")/../../install.sh"
  build_project "the previous release $previous"
fi

install_bundle "$bundle"
got=$(env -u MCPP_HOME "$prefix/bin/mcpp$exe" --version)
[[ "$got" == "mcpp $version" ]] || fail "the bundle's launcher answers '$got', not 'mcpp $version'"
# Read whole, not through a reader that stops early: a closed pipe ends the writer.
env -u MCPP_HOME "$prefix/bin/mcpp$exe" self env > "$work/self-env.txt"
home=$(awk -F'= *' '/^ *MCPP_HOME/ {print $2; exit}' "$work/self-env.txt")
[[ -d "$home" ]] || fail "self env names no home: '$home'"
[[ "$(cd "$home" && pwd -P)" == "$(cd "$prefix" && pwd -P)" ]] || fail "the home is $home, not the unpacked tree $prefix"
build_project "the candidate's bundle"

runner="$prefix/libexec/okrun/$os-$arch/okrun$exe"
[[ -x "$runner" ]] || fail "the bundle holds no runner for $os-$arch"
got=$("$runner" "$okb" --version)
[[ "$got" == "mcpp $version" ]] || fail "the okb answers '$got', not 'mcpp $version'"
echo "candidate: the okb runs on $os-$arch"

# The okb where xlings places it: `self update` and the notice of a newer release read the channel
# from the program's own path (design 2026-12-18 §5.15), which for an image is the file the runner
# was given. With no xlings to run, the answer is the refusal that names the channel.
store="$work/xlings-home/data/xpkgs/xim-x-mcpp/$version"
mkdir -p "$store"
cp "$okb" "$store/"
got=$(env PATH=/usr/bin:/bin MCPP_HOME="$work/update-home" "$runner" "$store/$(basename "$okb")" self update --format json 2>/dev/null || true)
grep -q '"channel": "xlings"' <<<"$got" && grep -q '"reason": "self-update-no-xlings"' <<<"$got" \
  || fail "the okb in an xlings store does not read its channel as xlings: $got"
echo "candidate: the okb in an xlings store reads its channel as xlings"
rm -rf "$work"
