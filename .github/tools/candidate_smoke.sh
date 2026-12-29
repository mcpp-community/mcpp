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
# it and it answers the version, and placed in an xlings store it reads its channel as xlings. With
# CANDIDATE_NETWORK_DIR, a directory on a network volume, a project there builds and runs, and the
# bundle installed there builds it as well. A dependency from a git repository is read by the image
# itself. The okb runs under the earliest runner a home may have, to its end. On Windows a toolchain
# named by a path outside every store is probed to its end (mcpp#1120), and on ARM64 llvm builds a
# program that imports std for the MSVC ABI (mcpp#1027, UP-18), and an ok image is built and run.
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
machine=$(uname -m)
# Git Bash on Windows 11 Arm is an x86_64 program, and `uname -m` names the architecture it is
# translated to (measured: PROCESSOR_ARCHITECTURE=AMD64 there); the machine's is the system's.
# Not RuntimeInformation.OSArchitecture: the PowerShell started from that shell runs translated
# too and answered X64 on windows-11-arm, and the okb was run by the x86_64 runner. The system's
# environment in the registry names the machine's architecture to every process.
if [[ "$os" == windows ]]; then
  machine=$(powershell.exe -NoProfile -NonInteractive -Command \
    "(Get-ItemProperty 'HKLM:\\SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment').PROCESSOR_ARCHITECTURE" \
    | tr -d '\r')
fi
case "$machine" in
  x86_64|amd64|AMD64|X64)    arch=x86_64 ;;
  aarch64|arm64|ARM64|Arm64) arch=aarch64 ;;
  *) fail "unsupported architecture $machine" ;;
esac

# The hosts that build (docs/21): every runner of the bundle starts mcpp, and Intel macOS has no
# toolchain, ninja or okrun in the package index, so there the bundle is started and the okb run,
# and no project is built.
builds=1
[[ "$os-$arch" == macos-x86_64 ]] && builds=0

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

if [[ -n "$previous" && "$os" != windows && $builds == 1 ]]; then
  MCPP_VERSION="$previous" MCPP_PREFIX="$prefix" MCPP_NO_PATH=1 bash "$(dirname "$0")/../../install.sh"
  build_project "the previous release $previous"
fi

install_bundle "$bundle"
got=$(env -u MCPP_HOME "$prefix/bin/mcpp$exe" --version)
[[ "$got" == "mcpp $version" ]] || fail "the bundle's launcher answers '$got', not 'mcpp $version'"
# Read whole, not through a reader that stops early: a closed pipe ends the writer.
env -u MCPP_HOME "$prefix/bin/mcpp$exe" self env > "$work/self-env.txt"
home=$(awk -F'= *' '/^ *MCPP_HOME/ {print $2; exit}' "$work/self-env.txt")
if [[ "$os" != windows ]]; then
  # And it ends it as the system ends a program (141 to a shell), with nothing to say: the image of
  # 2026.12.29.1 answered `mcpp cache list | head` with an internal error, 70.
  mkfifo "$work/reader"
  true < "$work/reader" & reader=$!
  exec 3> "$work/reader"
  wait "$reader"
  code=0
  env -u MCPP_HOME "$prefix/bin/mcpp$exe" cache list >&3 2> "$work/reader.err" || code=$?
  exec 3>&-
  [[ "$code" == 141 && ! -s "$work/reader.err" ]] \
    || { cat "$work/reader.err"; fail "a command whose reader is gone ended with $code, not 141"; }
  echo "candidate: a command ends quietly when its reader is gone"
fi
[[ -d "$home" ]] || fail "self env names no home: '$home'"
[[ "$(cd "$home" && pwd -P)" == "$(cd "$prefix" && pwd -P)" ]] || fail "the home is $home, not the unpacked tree $prefix"
if [[ $builds == 0 ]]; then
  echo "candidate: $os-$arch starts the bundle and runs the okb; it builds no project (docs/21: not a build host)"
else
  build_project "the candidate's bundle"

  # The image's command lines (design 2026-12-18 V2): a project in a directory whose name has a space,
  # with a build program, builds and runs -- every compiler, linker and program the image starts is
  # given that path.
  spaced="$work/with space/hello"
  mkdir -p "$spaced/src"
  cp "$project/mcpp.toml" "$spaced/"; cp "$project/src/main.cpp" "$spaced/src/"
  printf '#include <cstdio>\nint main(int argc, char** argv) { std::puts("mcpp:rerun-if-changed=build.mcpp"); return argc > 0 ? 0 : 1; }\n' > "$spaced/build.mcpp"
  ( cd "$spaced" && env -u MCPP_HOME "$prefix/bin/mcpp$exe" run ) > "$work/spaced.log" 2>&1 \
    || { cat "$work/spaced.log"; fail "a project under a path with a space did not build and run"; }
  grep -q 'hello from the candidate' "$work/spaced.log" || { cat "$work/spaced.log"; fail "the spaced project's output is missing"; }
  echo "candidate: a project under a path with a space built and ran"

  # A git dependency, which the image reads without a git: a repository of this machine by its URL, and on
  # Windows through the user's git configuration as well, which is read and never written. The image is a POSIX
  # program to libgit2 there: a directory of a drive was none to it, and that configuration was not found
  # (2026-12-23; every clone failed).
  lib="$work/remote/greeting"
  mkdir -p "$lib/src" "$work/uses/src" "$work/user"
  printf '[package]\nname = "greeting"\nversion = "0.1.0"\n\n[targets.greeting]\nkind = "lib"\n' > "$lib/mcpp.toml"
  printf 'export module greeting;\nexport int answer() { return 42; }\n' > "$lib/src/greeting.cppm"
  ( cd "$lib" && git init -q . && git checkout -q -B main && git add -A \
      && git -c user.name=candidate -c user.email=candidate@example.invalid commit -q -m first )
  url="file://$lib"
  as_user=()
  if [[ "$os" == windows ]]; then
    url="https://mirrored.invalid/greeting"
    printf '[url "file:///%s/"]\n\tinsteadOf = https://mirrored.invalid/\n' "$(cygpath -m "$work/remote")" > "$work/user/.gitconfig"
    cp "$work/user/.gitconfig" "$work/gitconfig"
    as_user=("HOME=$(cygpath -w "$work/user")" "USERPROFILE=$(cygpath -w "$work/user")")
  fi
  printf '[package]\nname = "uses"\nversion = "0.1.0"\n\n[dependencies]\ngreeting = { git = "%s", branch = "main" }\n\n[targets.uses]\nkind = "bin"\nmain = "src/main.cpp"\n' "$url" > "$work/uses/mcpp.toml"
  printf 'import std;\nimport greeting;\nint main() { std::println("the repository answers {}", answer()); }\n' > "$work/uses/src/main.cpp"
  ( cd "$work/uses" && env -u MCPP_HOME ${as_user[@]+"${as_user[@]}"} "$prefix/bin/mcpp$exe" run ) > "$work/git.log" 2>&1 \
    || { cat "$work/git.log"; fail "a project with a git dependency did not build and run"; }
  grep -q 'the repository answers 42' "$work/git.log" || { cat "$work/git.log"; fail "the program with a git dependency printed nothing"; }
  [[ "$os" != windows ]] || cmp "$work/user/.gitconfig" "$work/gitconfig" || fail "the user's git configuration was written"
  echo "candidate: a git dependency is read by the image"

  # A toolchain named by a path outside every store, spelled with `/` after its drive (mcpp#1120):
  # the plan walks the compiler's ancestors to the drive's root and goes on. The image's walk ended
  # where a name equalled its `root_path`, which beneath `D:/` it never did, and the plan spun
  # without end. The driver here is a program that is no compiler, so the plan ends refusing it.
  if [[ "$os" == windows ]]; then
    named="$work/named-by-path"
    mkdir -p "$named/bin"
    cp "$(cygpath -u "$SYSTEMROOT")/System32/hostname.exe" "$named/bin/g++.exe"
    set +e
    ( cd "$project" && MCPP_TOOLCHAIN="path:$(cygpath -m "$named")" timeout 180 env -u MCPP_HOME "$prefix/bin/mcpp$exe" build ) \
      > "$work/named.log" 2>&1
    rc=$?
    set -e
    [[ $rc -ne 124 ]] || { cat "$work/named.log"; fail "a toolchain named by a path outside every store: the plan did not end in 180 s"; }
    [[ $rc -ne 0 ]] || { cat "$work/named.log"; fail "a driver that is no compiler was accepted"; }
    echo "candidate: a toolchain named by a path outside every store is probed to its end (exit $rc)"
  fi

  # Windows on ARM64 builds with Visual Studio's compiler unless told otherwise, and llvm builds for the same ABI:
  # both std modules of Visual Studio 2026 precompile with it (mcpp#1027, UP-18).
  if [[ "$os-$arch" == windows-aarch64 ]]; then
    byllvm="$work/by-llvm"
    mkdir -p "$byllvm/src"
    cp "$project/mcpp.toml" "$byllvm/"
    printf 'import std.compat;\nint main() { try { throw std::runtime_error("one"); } catch (std::exception const& e) { std::println("llvm built this, {} thrown, {}", e.what(), ::strlen("four")); } }\n' > "$byllvm/src/main.cpp"
    ( cd "$byllvm" && env -u MCPP_HOME "$prefix/bin/mcpp$exe" run --toolchain llvm@23.1.3 --target aarch64-windows-msvc ) > "$work/by-llvm.log" 2>&1 \
      || { cat "$work/by-llvm.log"; fail "llvm did not build and run a program that imports std for aarch64-windows-msvc"; }
    grep -q 'llvm built this, one thrown, 4' "$work/by-llvm.log" || { cat "$work/by-llvm.log"; fail "the program llvm built printed nothing"; }
    echo "candidate: llvm builds import std and std.compat for aarch64-windows-msvc"
    # The default there is cl.exe, which does not compile the tools of the openkal platform (mcpp#1152). The build
    # program is compiled with it, and what it defines is spelled for the image's compiler (SPEC-007 R2.1).
    cp "$project/src/main.cpp" "$work/main.cpp"
    printf 'import mcpp;\nint main() { mcpp::define("FROM_PROGRAM=1"); mcpp::link_search("src"); }\n' > "$project/build.mcpp"
    printf 'static_assert(FROM_PROGRAM == 1);\n' >> "$project/src/main.cpp"
    ( cd "$project" && env -u MCPP_HOME "$prefix/bin/mcpp$exe" run --target aarch64-openkal ) > "$work/image.log" 2>&1 \
      || { cat "$work/image.log"; fail "the project did not build and run as an ok image beside cl.exe"; }
    grep -q 'hello from the candidate' "$work/image.log" || { cat "$work/image.log"; fail "the image printed nothing"; }
    ( cd "$project" && env -u MCPP_HOME "$prefix/bin/mcpp$exe" pack --target aarch64-openkal --pkg-format okb -o "$work/hello.okb" ) > "$work/okb.log" 2>&1 \
      || { cat "$work/okb.log"; fail "the project was not packed as an okb beside cl.exe"; }
    "$prefix/libexec/okrun/$os-$arch/okrun$exe" "$work/hello.okb" | grep -q 'hello from the candidate' || fail "the okb packed beside cl.exe printed nothing"
    rm "$project/build.mcpp"; mv "$work/main.cpp" "$project/src/main.cpp"
    echo "candidate: an ok image is built, run and packed where the default compiler is cl.exe"
  fi

  # The image and the end of a run (V4): Ctrl-C reaches the program the image started, and a
  # termination of mcpp alone does not leave it behind. POSIX hosts; a job of its own process group,
  # as a shell runs it.
  if [[ "$os" != windows ]]; then
    sleeper="$work/sleeper"
    mkdir -p "$sleeper/src"
    printf '[package]\nname = "sleeper"\nversion = "0.1.0"\n\n[targets.sleeper]\nkind = "bin"\nmain = "src/main.cpp"\n' > "$sleeper/mcpp.toml"
    printf '#include <cstdio>\n#include <unistd.h>\nint main() { if (std::FILE* f = std::fopen("pid.tmp", "w")) { std::fprintf(f, "%%d\\n", (int)getpid()); std::fclose(f); std::rename("pid.tmp", "pid"); } sleep(120); }\n' > "$sleeper/src/main.cpp"
    ( cd "$sleeper" && env -u MCPP_HOME "$prefix/bin/mcpp" build ) > "$work/sleeper.log" 2>&1 \
      || { cat "$work/sleeper.log"; fail "the sleeping program did not build"; }
    interrupt() {   # interrupt <label> <signal> <group|leader>
      rm -f "$sleeper/pid"
      set -m
      ( cd "$sleeper" && exec env -u MCPP_HOME "$prefix/bin/mcpp" run ) > "$work/sleeper-$1.log" 2>&1 &
      local leader=$! child="" i
      set +m
      for i in $(seq 1 300); do [[ -s "$sleeper/pid" ]] && break; sleep 0.1; done
      child=$(cat "$sleeper/pid" 2>/dev/null || true)
      [[ -n "$child" ]] || { cat "$work/sleeper-$1.log"; kill -KILL -"$leader" 2>/dev/null; fail "$1: the program never started"; }
      if [[ "$3" == group ]]; then kill -"$2" -- -"$leader"; else kill -"$2" "$leader"; fi
      for i in $(seq 1 100); do kill -0 "$child" 2>/dev/null || break; sleep 0.1; done
      if kill -0 "$child" 2>/dev/null; then
        kill -KILL "$child" 2>/dev/null
        fail "$1: the program mcpp started is still running ten seconds after SIG$2"
      fi
      wait "$leader" 2>/dev/null || true
      echo "candidate: $1 leaves no process behind"
    }
    interrupt "Ctrl-C" INT group
    interrupt "a termination of mcpp alone" TERM leader
  fi

  # The image on a network volume (CANDIDATE_NETWORK_DIR, a directory on NFS): a project there
  # builds and runs, the build directory's runner copied onto the volume and marked as a program;
  # the bundle installed there builds it too, every payload unpacked onto the volume. The image
  # marks a file through its runner's openkal, which claimed nothing on NFS before openkal-linux
  # 0.28.4 (a copied program was refused at its start).
  if [[ -n "${CANDIDATE_NETWORK_DIR:-}" ]]; then
    net=$(mktemp -d "$CANDIDATE_NETWORK_DIR/candidate.XXXXXX")
    mkdir -p "$net/hello/src"
    cp "$project/mcpp.toml" "$net/hello/"; cp "$project/src/main.cpp" "$net/hello/src/"
    ( cd "$net/hello" && env -u MCPP_HOME "$prefix/bin/mcpp$exe" run ) > "$work/net.log" 2>&1 \
      || { cat "$work/net.log"; fail "a project on the network volume did not build and run"; }
    grep -q 'hello from the candidate' "$work/net.log" || { cat "$work/net.log"; fail "the network volume's project printed nothing"; }
    echo "candidate: a project on the network volume built and ran"
    MCPP_BUNDLE="$bundle" MCPP_PREFIX="$net/mcpp" MCPP_NO_PATH=1 bash "$(dirname "$0")/../../install.sh"
    rm -rf "$net/hello/target"
    ( cd "$net/hello" && env -u MCPP_HOME "$net/mcpp/bin/mcpp$exe" run ) > "$work/net-home.log" 2>&1 \
      || { cat "$work/net-home.log"; fail "the bundle installed on the network volume did not build and run the project"; }
    grep -q 'hello from the candidate' "$work/net-home.log" || { cat "$work/net-home.log"; fail "the network volume's home printed nothing"; }
    echo "candidate: the bundle installed on the network volume built and ran the project there"
    rm -rf "$net"
  fi
fi

runner="$prefix/libexec/okrun/$os-$arch/okrun$exe"
[[ -x "$runner" ]] || fail "the bundle holds no runner for $os-$arch"
got=$("$runner" "$okb" --version)
[[ "$got" == "mcpp $version" ]] || fail "the okb answers '$got', not 'mcpp $version'"
echo "candidate: the okb runs on $os-$arch"

# A START THAT KEEPS NOTHING. A runner keeps a snapshot of an image after its first start; where it
# can keep none (a service without a home, a read-only cache, a confined run) the image's data is mapped
# from the okb itself, and what follows the image in the archive reached the start of its .bss: xlings
# 2026.12.28.2 ended there with SIGSEGV while every start with a cache answered. The cache named here lies
# beneath a file, so no system can make it.
: > "$work/no-directory"
got=$(env -u HOME -u USERPROFILE -u LOCALAPPDATA -u XDG_CACHE_HOME OKRUN_CACHE="$work/no-directory/cache" \
      "$runner" "$okb" --version 2>&1 | tr -d '\r') || true
[[ "$got" == "mcpp $version" ]] || fail "the okb started without a snapshot answers '$got', not 'mcpp $version'"
echo "candidate: the okb starts where the runner can keep nothing"

# THE RUNNER A HOME HAS IS NOT THE ONE THE BUNDLE CARRIES. The entry a package manager placed runs the next
# release's okb too, and stays while it is no older than the engine accepts (`floor` of okrun in its data).
# Under that one the okb answers, ENDS, and builds a project. An image of this release asked for a later runner
# through a library that names `dlopen`, and did not end under any before 0.10.0 (openkal-musl 0.32.0): the
# bundle's own runner shows neither.
within() {   # within <seconds> <log> <command...>: the command's status, 124 where it did not end
  local limit=$1 log=$2 at i; shift 2
  "$@" > "$log" 2>&1 < /dev/null & at=$!
  for ((i = 0; i < limit * 10; ++i)); do kill -0 "$at" 2>/dev/null || break; sleep 0.1; done
  if kill -0 "$at" 2>/dev/null; then kill -KILL "$at"; wait "$at" 2>/dev/null; return 124; fi
  wait "$at"
}
floor=$(awk '/^\[\[/ { of = "" } /^of *=/ { of = $3 } of == "\"okrun\"" && /^floor *=/ { gsub(/"/, "", $3); print $3 }' \
        "$(dirname "$0")/../../modules/toolchain-model/data/builtin.toml")
[[ -n "$floor" ]] || fail "the engine's data states no floor for okrun"
archive="okrun-$floor-$os-$arch.zip"
if [[ "$os-$arch" == macos-x86_64 ]]; then
  echo "candidate: okrun $floor was not published for $os-$arch"
else
  curl -fsSL --retry 5 --retry-all-errors -o "$work/$archive" \
    "https://github.com/openkal-org/openkal-image/releases/download/$floor/$archive" || fail "$archive cannot be fetched"
  mkdir -p "$work/earliest"
  if [[ "$os" == windows ]]; then
    powershell.exe -NoProfile -NonInteractive -Command \
      "Expand-Archive -LiteralPath '$(cygpath -w "$work/$archive")' -DestinationPath '$(cygpath -w "$work/earliest")'"
  else
    unzip -q "$work/$archive" -d "$work/earliest"
  fi
  earliest=$(find "$work/earliest" -type f -name "okrun$exe" | head -1)
  [[ -n "$earliest" ]] || fail "$archive holds no okrun"
  chmod +x "$earliest"
  image="$(cd "$assets" && pwd)/mcpp-$version.okb"
  rc=0; within 60 "$work/earliest.log" "$earliest" "$image" --version || rc=$?
  [[ $rc == 0 && "$(tr -d '\r' < "$work/earliest.log")" == "mcpp $version" ]] \
    || { cat "$work/earliest.log"; fail "okrun $floor, which a home may have, does not run the okb to its end (exit $rc)"; }
  if [[ $builds == 1 ]]; then
    rm -rf "$project/target"
    rc=0; ( cd "$project" && within 900 "$work/earliest-run.log" env MCPP_HOME="$home" "$earliest" "$image" run ) || rc=$?
    [[ $rc == 0 ]] && grep -q 'hello from the candidate' "$work/earliest-run.log" \
      || { cat "$work/earliest-run.log"; fail "the okb under okrun $floor did not build and run the project (exit $rc)"; }
  fi
  echo "candidate: the okb runs to its end under okrun $floor, the earliest a home may have"
fi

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
