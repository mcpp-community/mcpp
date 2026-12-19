#!/usr/bin/env bash
# reuse_lane.sh <release artifact dir> <xlings home> <faults: true|false> -- this commit's mcpp, as
# its bundle installs it, on a machine whose xlings a released setup-xlings installed (design
# 2026-12-18 §8, V16, V18, V21).
#
# Every other lane makes its home with mcpp's own registry (the e2e runner states it), so the
# decision to reuse the machine's xlings and everything that follows it ran only against a
# stand-in. Here the xlings is a release:
#
#   the decision  `mcpp self init`, nothing stated, reuses an xlings whose release meets the
#                 requirement table (2026.12.19.1 is the first) and records its home; below it the
#                 home records the builtin registry and one sentence says what that xlings lacks.
#   one store     a new project builds and runs; reused, its toolchain is a payload of the xlings
#                 home, mcpp's registry holds none, and the build's roots are in that home.
#   the selection the ninja the person selected in that home before (1.12.1) is still the one their
#                 shell runs, though mcpp installed its pinned ninja into the same store.
#   faults        (reused, Linux) the toolchain's payload deleted: the next build installs it again;
#                 mcpp's scope state not JSON: xlings keeps it aside, rebuilds it, and the run says
#                 so; the home's configuration damaged: a build that needs an install succeeds, or
#                 ends with provider-home-problem and the two ways out; the xlings program gone:
#                 every run refuses with provider-unavailable, and `mcpp self init --provider
#                 builtin` makes a home that builds without it.
set -uo pipefail
ART="${1:?release artifact directory}"
XH="${2:?xlings home}"
FAULTS="${3:-false}"
FLOOR=2026.12.19.1   # the first xlings release whose handshake meets the requirement table

case "$(uname -s)" in
  MINGW*|MSYS*|CYGWIN*) EXE=.exe; ART=$(cygpath -u "$ART"); XH=$(cygpath -u "$XH") ;;
  *)                    EXE= ;;
esac
W="${RUNNER_TEMP:-/tmp}/reuse-lane"
[[ "$(uname -s)" == MINGW* || "$(uname -s)" == MSYS* ]] && W=$(cygpath -u "$W")
rm -rf "$W"; mkdir -p "$W"
# A neutral directory: the checkout is an xlings project (.xlings.json), where an install would
# select the version for that project and write its xlings.toml, not the home's environment.
cd "$W" || exit 1
FAILED=0
fail() { echo "::error::reuse lane: $*"; FAILED=1; }
die()  { echo "::error::reuse lane: $*"; for f in "${@:2}"; do echo "--- $f"; cat "$f" 2>/dev/null; done; exit 1; }

unset MCPP_XLINGS_PROVIDER MCPP_XLINGS_HOME XLINGS_PROJECT_DIR MCPP MCPP_FRESH
export MCPP_HOME="$W/mcpp-home"

archive=$(find "$ART" -maxdepth 1 -type f -name 'mcpp-[0-9]*-openkal-bundle.tar.gz' | head -1)
[[ -n "$archive" ]] || die "the artifact holds no bundle"
tar -xzf "$archive" -C "$W"
name=$(basename "$archive"); MCPP="$W/${name%.tar.gz}/bin/mcpp$EXE"
"$MCPP" --version || die "the bundle's launcher does not run"

xv=$(xlings --version 2>/dev/null | awk '{print $2}' | tr -d '\r')
[[ -n "$xv" ]] || die "no xlings on PATH"
expect=builtin
[[ "$(printf '%s\n%s\n' "$FLOOR" "$xv" | sort -V | head -1)" == "$FLOOR" ]] && expect=xlings
echo "xlings $xv at $XH: the decision expected is $expect"

config_value() { sed -n "s/^$1 *= *\"\\(.*\\)\".*/\\1/p" "$MCPP_HOME/config.toml" | head -1; }
same_dir() { [[ "$(cd "$1" 2>/dev/null && pwd -P)" == "$(cd "$2" 2>/dev/null && pwd -P)" ]]; }

# The person's own selection, made before mcpp is there.
xlings install ninja@1.12.1 -y > "$W/ninja.log" 2>&1 || die "xlings could not install ninja 1.12.1" "$W/ninja.log"
# The command the person's shell runs: the home's environment's.
user_ninja="$XH/subos/current/bin/ninja$EXE"
before_ninja=$("$user_ninja" --version 2>/dev/null | tr -d '\r')
[[ "$before_ninja" == 1.12.1 ]] || die "the shell runs ninja '$before_ninja' after selecting 1.12.1"
ls "$XH/data/xpkgs" > "$W/store-before.txt" 2>/dev/null || true

# ── the decision ──────────────────────────────────────────────────────────
"$MCPP" self init > "$W/init.log" 2>&1 || die "mcpp self init failed" "$W/init.log"
provider=$(config_value provider)
[[ "$provider" == "$expect" ]] || fail "the home records provider '$provider', expected $expect"
if [[ "$expect" == xlings ]]; then
  same_dir "$(config_value home)" "$XH" || fail "the home records xlings home '$(config_value home)', not $XH"
else
  grep -q "this home uses mcpp's own registry" "$W/init.log" \
    || fail "no sentence says why xlings $xv is not reused: $(cat "$W/init.log")"
fi

# ── one store ─────────────────────────────────────────────────────────────
( cd "$W" && "$MCPP" new hello ) > "$W/new.log" 2>&1 || die "mcpp new failed" "$W/new.log"
P="$W/hello"
( cd "$P" && "$MCPP" run ) > "$W/run.log" 2>&1 || die "the project did not build and run" "$W/run.log"
grep -q 'Hello from hello' "$W/run.log" || fail "the program's output is missing"
# The default the first run chose (`gcc@16.2.0`), and the payload directory that holds it.
spec=$(cd "$P" && "$MCPP" self env 2>/dev/null | sed -n 's/^ *default toolchain *= *\([^ ]*\).*/\1/p' | head -1)
[[ "$spec" == *@* ]] || die "mcpp self env names no default toolchain" "$W/run.log"
payload_in() { ls -d "$1"/data/xpkgs/*-x-"${spec%@*}"/"${spec#*@}" 2>/dev/null | head -1; }
echo "the toolchain: $spec"
if [[ "$expect" == xlings ]]; then
  toolchain=$(payload_in "$XH")
  [[ -n "$toolchain" ]] || fail "the toolchain $spec is not a payload of the xlings home"
  if [[ -d "$MCPP_HOME/registry/data/xpkgs" ]] && [[ -n "$(ls "$MCPP_HOME/registry/data/xpkgs")" ]]; then
    fail "mcpp's registry holds payloads beside the reused store: $(ls "$MCPP_HOME/registry/data/xpkgs" | tr '\n' ' ')"
  fi
  [[ -n "$(ls "$XH/data/roots/mcpp" 2>/dev/null)" ]] || fail "the build left no root in $XH/data/roots/mcpp"
else
  [[ -n "$(payload_in "$MCPP_HOME/registry")" ]] || fail "the toolchain $spec is not a payload of mcpp's registry"
  ls "$XH/data/xpkgs" > "$W/store-after.txt" 2>/dev/null || true
  diff -u "$W/store-before.txt" "$W/store-after.txt" > /dev/null \
    || fail "the builtin registry wrote into the xlings home's store: $(diff "$W/store-before.txt" "$W/store-after.txt" | tr '\n' ' ')"
fi
after_ninja=$("$user_ninja" --version 2>/dev/null | tr -d '\r')
[[ "$after_ninja" == "$before_ninja" ]] || fail "the shell's ninja is $after_ninja after mcpp, $before_ninja before"

if [[ "$expect" != xlings || "$FAULTS" != true ]]; then
  [[ $FAILED -eq 0 ]] && echo "reuse lane: passed ($expect)"
  exit $FAILED
fi

# ── faults (V21) ──────────────────────────────────────────────────────────
rebuild() { rm -rf "$P/target"; ( cd "$P" && "$MCPP" run ) > "$W/$1.log" 2>&1; }

# A payload the build uses, deleted from the store: installed again, by the same path as the first.
payload="$toolchain"
rm -rf "$payload"
rebuild payload-gone || die "after its payload was deleted the project did not build" "$W/payload-gone.log"
[[ -d "$payload" ]] || fail "the deleted payload $payload was not installed again"
grep -q 'Hello from hello' "$W/payload-gone.log" || fail "payload gone: the program's output is missing"

# mcpp's scope state is not JSON: an install into the scope keeps it aside and rebuilds it.
ninja_pin=$(ls -d "$XH"/data/xpkgs/xim-x-ninja/*-mcpp.* 2>/dev/null | head -1)
state="$MCPP_HOME/scope/.xlings/.xlings.json"
[[ -f "$state" && -n "$ninja_pin" ]] || die "no scope state ($state) or pinned ninja under $XH"
printf '{ not json' > "$state"
rm -rf "$ninja_pin"
rebuild scope-state || die "with an unreadable scope state the project did not build" "$W/scope-state.log"
[[ -f "$state.unreadable" ]] || fail "the unreadable scope state was not kept beside itself"
grep -q 'xlings.json.unreadable' "$W/scope-state.log" || fail "the run did not say the scope's state was rebuilt"
grep -q '"xim:ninja@' "$state" 2>/dev/null || fail "the rebuilt scope state does not register the pinned ninja"

# The home's configuration damaged: what needs an install succeeds, or names the problem and the
# two ways out; nothing silently wrong.
cp "$XH/.xlings.json" "$W/home-config.json"
printf '{ broken' > "$XH/.xlings.json"
rm -rf "$ninja_pin"
if ! rebuild home-config; then
  for want in '[provider-home-problem]' 'mcpp self doctor' 'mcpp self init --provider builtin'; do
    grep -qF "$want" "$W/home-config.log" || fail "a damaged home configuration failed without '$want': $(tail -5 "$W/home-config.log")"
  done
fi
cp "$W/home-config.json" "$XH/.xlings.json"

# The xlings program gone: every run refuses, and the builtin registry is one command away.
mv "$XH/bin/xlings$EXE" "$W/xlings-program$EXE"
"$MCPP" self env > "$W/gone.log" 2>&1 && fail "with the xlings program gone, mcpp self env succeeded"
for want in '[provider-unavailable]' 'mcpp self init --provider builtin'; do
  grep -qF "$want" "$W/gone.log" || fail "with the xlings program gone, no '$want': $(cat "$W/gone.log")"
done
"$MCPP" self init --provider builtin > "$W/to-builtin.log" 2>&1 || die "mcpp self init --provider builtin failed" "$W/to-builtin.log"
[[ "$(config_value provider)" == builtin ]] || fail "the home records '$(config_value provider)' after --provider builtin"
rebuild builtin || die "the home switched to the builtin registry did not build" "$W/builtin.log"
grep -q 'Hello from hello' "$W/builtin.log" || fail "builtin: the program's output is missing"
mv "$W/xlings-program$EXE" "$XH/bin/xlings$EXE"

[[ $FAILED -eq 0 ]] && echo "reuse lane: passed (xlings $xv reused, every fault said and recovered)"
exit $FAILED
